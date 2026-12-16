#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <samgr/samgr_lite.h>
#include <hsvc_fmgr.h>
#include <log_inner.h>
#include <hudi/hudi_sysnotify.h>
#include <hcuapi/sys-blocking-notify.h>

static pthread_mutex_t g_fmgrMtx = PTHREAD_MUTEX_INITIALIZER;
static HLIST_HEAD(g_fmgrList);
static short g_driveUmounting;
static unsigned int g_usbDeviceCount = 0;
static unsigned int g_sdDeviceCount = 0;

typedef struct FileItem FileItem;
typedef struct FmgrList FmgrList;

#define FMGR_RECURSIVE_MAX_DEPTH 128
#define FMGR_PARENT_CHAIN_MAX_DEPTH 256
typedef struct FmgrScanPathNode FmgrScanPathNode;
struct FmgrScanPathNode {
    dev_t device;
    ino_t inode;
    unsigned int depth;
    const FmgrScanPathNode *parent;
};
struct FileItem {
    struct hlist_head list;
    struct hlist_head subtts;
    unsigned short type;
    unsigned char isSubttScaned;
    unsigned char numSubtt;
    unsigned int hash;
    FileItem *parent;
    char name[0];
};

struct FmgrList {
    struct hlist_head list;
    int32_t sessionId;
    char dirPath[HSVC_FMGR_MAX_PATH_LEN];
    struct hlist_head folders;
    struct hlist_head items;
    struct hlist_head subtts;
    unsigned int typeFilter;
    unsigned char isRecursiveScan;
    unsigned int total;
    unsigned int dirCount;
    unsigned int stopCount;
    unsigned int flushThreshold;
    unsigned int pendingEntries;
    unsigned int pendingDirs;
    pthread_mutex_t lock;
    pthread_t scanThread;
    bool scanRunning;
    bool scanComplete;
    bool mediaSnapshot; /* Explicit full-device mode, isolated from NEW_LIST. */
    /* [全盘快照每类上限] scan worker 单线程读写；索引 0=video 1=music 2=photo */
    unsigned int snapshotTypeCounts[3];
    bool cancelScan;
    bool scanThreadValid;
};

typedef struct {
    FmgrList *fmgrList;
    HsvcFmgrNewListReq req;
} FmgrScanTask;

static void FmgrCancelScan(FmgrList *fmgrList);
static void FmgrFlushPendingIfNeeded(FmgrList *fmgrList, bool force);
static void FmgrFlushAllPending(FmgrList *fmgrList);
static void FmgrPublishScanNotify(FmgrList *fmgrList, HsvcFmgrNotifyType type, unsigned int deltaCount);
static void *FmgrScanWorker(void *arg);
static bool FmgrScanPathContains(const FmgrScanPathNode *pathNode, dev_t device, ino_t inode)
{
    if (inode == 0)
        return false;
    while (pathNode != NULL) {
        if (pathNode->device == device && pathNode->inode == inode)
            return true;
        pathNode = pathNode->parent;
    }
    return false;
}

static unsigned int BKDRHash(char *str, unsigned int hash)
{
    unsigned int seed = 131; // 31 131 1313 13131 131313 etc..
    while (*str)
        hash = hash * seed + (*str++);
    return (hash & 0x7FFFFFFF);
}

static int cmp(void *priv, struct hlist_head *a, struct hlist_head *b)
{
    FileItem *ela, *elb;
    char *pnm1, *pnm2;
    uint8_t c1, c2;
    unsigned short typeA, typeB;

    ela = hcontainer_of(a, FileItem, list);
    elb = hcontainer_of(b, FileItem, list);
    pnm1 = ela->name;
    pnm2 = elb->name;
    typeA = ela->type;
    typeB = elb->type;

    if (typeA == HSVC_FMGR_FILE_TYPE_DIR && typeB != HSVC_FMGR_FILE_TYPE_DIR)
        return -1;
    if (typeA != HSVC_FMGR_FILE_TYPE_DIR && typeB == HSVC_FMGR_FILE_TYPE_DIR)
        return 1;

    do {
        c1 = tolower(*pnm1++);
        c2 = tolower(*pnm2++);
    } while (c1 && c1 == c2);
    return (int)(c1 - c2);
}

static bool isExtMatched(const char *filename, const char *exts)
{
    const char *dot = strrchr(filename, '.');
    if (!dot || dot == filename) {
        return false;
    }

    dot++;
    int extLen = strlen(dot);
    const char *extStart = exts;

    while (*extStart != '\0') {
        const char *ext = extStart;
        int j = 0;
        int match = true;

        // 比较当前扩展名
        while (ext[j] != ' ' && ext[j] != '\0') {
            char c1 = tolower(dot[j]);
            char c2 = tolower(ext[j]);
            if (c1 != c2) {
                match = false;
                break;
            }
            j++;
        }

        // 检查是否完整匹配当前扩展名
        if (match && (ext[j] == ' ' || ext[j] == '\0') && j == extLen) {
            return true;
        }

        // 移动到下一个扩展名
        while (*extStart != ' ' && *extStart != '\0') {
            extStart++;
        }
        if (*extStart == ' ') {
            extStart++;
        }
    }

    return false;
}

#define HSVC_FMGR_FILE_TYPE_SUBTT        (1 << 0)
static inline unsigned int GetFileType(unsigned int typeFilter, const char *filename)
{
    if (typeFilter & HSVC_FMGR_FILE_TYPE_VIDEO) {
        if (isExtMatched(filename, CONFIG_HSVC_FMGR_VIDEO_EXT))
            return HSVC_FMGR_FILE_TYPE_VIDEO;
        if (isExtMatched(filename, CONFIG_HSVC_FMGR_SUBTT_EXT))
            return HSVC_FMGR_FILE_TYPE_SUBTT;
    }

    if (typeFilter & HSVC_FMGR_FILE_TYPE_MUSIC) {
        if (isExtMatched(filename, CONFIG_HSVC_FMGR_MUSIC_EXT))
            return HSVC_FMGR_FILE_TYPE_MUSIC;
        if (isExtMatched(filename, CONFIG_HSVC_FMGR_SUBTT_EXT))
            return HSVC_FMGR_FILE_TYPE_SUBTT;
    }

    if ((typeFilter & HSVC_FMGR_FILE_TYPE_PHOTO) && isExtMatched(filename, CONFIG_HSVC_FMGR_PHOTO_EXT))
        return HSVC_FMGR_FILE_TYPE_PHOTO;

    if ((typeFilter & HSVC_FMGR_FILE_TYPE_TXT) && isExtMatched(filename, CONFIG_HSVC_FMGR_TXT_EXT))
        return HSVC_FMGR_FILE_TYPE_TXT;

    if ((typeFilter & HSVC_FMGR_FILE_TYPE_EBOOK) && isExtMatched(filename, CONFIG_HSVC_FMGR_EBOOK_EXT))
        return HSVC_FMGR_FILE_TYPE_EBOOK;

    if (typeFilter & HSVC_FMGR_FILE_TYPE_OTHER)
        return HSVC_FMGR_FILE_TYPE_OTHER;

    return 0;
}


static FmgrList *GetFmgrList(int32_t sessionId)
{
    FmgrList *item, *next;
    FmgrList *fmgrList = NULL;

    pthread_mutex_lock(&g_fmgrMtx);
    hlist_for_each_entry_safe(item, next, &g_fmgrList, list) {
        if (item->sessionId == sessionId) {
            fmgrList = item;
            break;
        }
    }
    pthread_mutex_unlock(&g_fmgrMtx);

    return fmgrList;
}

static void FmgrDeleteListItems(FmgrList *fmgrList, bool deleteFmgrList)
{
    FileItem *item, *next;

    hlist_for_each_entry_safe(item, next, &fmgrList->items, list) {
        if (!hlist_empty(&item->subtts)) {
            FileItem *s, *n;
            hlist_for_each_entry_safe(s, n, &item->subtts, list) {
                hlist_del(&s->list);
                free(s);
            }
        }
        hlist_del(&item->list);
        free(item);
    }

    hlist_for_each_entry_safe(item, next, &fmgrList->folders, list) {
        hlist_del(&item->list);
        free(item);
    }

    hlist_for_each_entry_safe(item, next, &fmgrList->subtts, list) {
        hlist_del(&item->list);
        free(item);
    }
    fmgrList->total = 0;
    fmgrList->dirCount = 0;
    fmgrList->pendingEntries = 0;
    fmgrList->pendingDirs = 0;
    fmgrList->stopCount = 0;
    fmgrList->flushThreshold = 0;
    fmgrList->cancelScan = false;
    fmgrList->scanRunning = false;
    fmgrList->scanComplete = false;
    fmgrList->mediaSnapshot = false;
    fmgrList->scanThreadValid = false;
    fmgrList->scanThread = 0;

    if (deleteFmgrList) {
        hlist_del(&fmgrList->list);
        pthread_mutex_destroy(&fmgrList->lock);
        free(fmgrList);
    }
}

static void FmgrCancelScan(FmgrList *fmgrList)
{
    bool joinThread = false;
    pthread_t threadId;

    if (fmgrList == NULL)
        return;

    pthread_mutex_lock(&fmgrList->lock);
    if (fmgrList->scanThreadValid) {
        if (fmgrList->scanRunning)
            fmgrList->cancelScan = true;
        joinThread = true;
        threadId = fmgrList->scanThread;
    }
    pthread_mutex_unlock(&fmgrList->lock);

    if (joinThread) {
        pthread_join(threadId, NULL);
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->scanRunning = false;
        fmgrList->cancelScan = false;
        fmgrList->scanThreadValid = false;
        fmgrList->scanThread = 0;
        pthread_mutex_unlock(&fmgrList->lock);
    }
}

static void FmgrPublishScanNotify(FmgrList *fmgrList, HsvcFmgrNotifyType type, unsigned int deltaCount)
{
    Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
    HsvcFmgrNotifyTopic notify;

    memset(&notify, 0, sizeof(notify));
    notify.notifyType = type;
    notify.sessionId = fmgrList->sessionId;
    notify.totalCount = fmgrList->total;
    notify.dirCount = fmgrList->dirCount;
    notify.newCount = deltaCount;
    SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void FmgrFlushPendingIfNeeded(FmgrList *fmgrList, bool force)
{
    unsigned int pendingEntries;
    unsigned int pendingDirs;
    unsigned int delta = 0;

    if (fmgrList->flushThreshold == 0 && !force)
        return;

    pthread_mutex_lock(&fmgrList->lock);
    pendingEntries = fmgrList->pendingEntries;
    pendingDirs = fmgrList->pendingDirs;
    if (!force) {
        if (fmgrList->flushThreshold == 0 || pendingEntries < fmgrList->flushThreshold) {
            pthread_mutex_unlock(&fmgrList->lock);
            return;
        }
    }

    if (pendingEntries > 0) {
        hlist_sort(NULL, &fmgrList->items, cmp);
        if (fmgrList->isRecursiveScan && fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
            hlist_sort(NULL, &fmgrList->folders, cmp);
        fmgrList->total += pendingEntries;
        fmgrList->dirCount += pendingDirs;
        delta = pendingEntries;
        fmgrList->pendingEntries = 0;
        fmgrList->pendingDirs = 0;
    }

    if (force && delta == 0 && fmgrList->flushThreshold > 0) {
        /* ensure totals are up to date even if nothing pending */
        hlist_sort(NULL, &fmgrList->items, cmp);
        if (fmgrList->isRecursiveScan && fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
            hlist_sort(NULL, &fmgrList->folders, cmp);
    }

    pthread_mutex_unlock(&fmgrList->lock);

    /* The worker publishes the terminal event only after scanComplete is set. */
    if (!force)
        FmgrPublishScanNotify(fmgrList, HSVC_FMGR_NOTIFY_LIST_UPDATED, delta);
}

static void FmgrFlushAllPending(FmgrList *fmgrList)
{
    unsigned int pendingEntries;
    unsigned int pendingDirs;

    pthread_mutex_lock(&fmgrList->lock);
    pendingEntries = fmgrList->pendingEntries;
    pendingDirs = fmgrList->pendingDirs;
    if (pendingEntries > 0) {
        hlist_sort(NULL, &fmgrList->items, cmp);
        if (fmgrList->isRecursiveScan && fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
            hlist_sort(NULL, &fmgrList->folders, cmp);
        fmgrList->total += pendingEntries;
        fmgrList->dirCount += pendingDirs;
        fmgrList->pendingEntries = 0;
        fmgrList->pendingDirs = 0;
    }
    pthread_mutex_unlock(&fmgrList->lock);

    if (pendingEntries > 0)
        FmgrPublishScanNotify(fmgrList, HSVC_FMGR_NOTIFY_LIST_UPDATED, pendingEntries);
}

static void OnSessionCloseFmgr(int32_t sessionId, void *cookie)
{
    FmgrList *fmgrList;

    if (cookie)
        fmgrList = (FmgrList *)cookie;
    else
        fmgrList = GetFmgrList(sessionId);

    if (fmgrList == NULL)
        return;

    FmgrCancelScan(fmgrList);
    pthread_mutex_lock(&g_fmgrMtx);
    pthread_mutex_lock(&fmgrList->lock);
    FmgrDeleteListItems(fmgrList, false);
    hlist_del(&fmgrList->list);
    pthread_mutex_unlock(&fmgrList->lock);
    pthread_mutex_unlock(&g_fmgrMtx);
    pthread_mutex_destroy(&fmgrList->lock);
    free(fmgrList);
}

static const char *GetName(Service *service)
{
    (void)service;
    return HSVC_FMGR_SERVICE;
}

static int StorageNotification(unsigned long event_type, void *dev, void *user_data)
{
    Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
    HsvcFmgrNotifyTopic notify;

    if (!dev)
        return 0;

    memset(&notify, 0, sizeof(notify));

    switch (event_type) {
    case USB_MSC_NOTIFY_MOUNT:
        if (strstr(dev, "mmc")) {
            notify.notifyType = HSVC_FMGR_NOTIFY_SD_MOUNT;
            g_sdDeviceCount++;
        } else {
            notify.notifyType = HSVC_FMGR_NOTIFY_USB_MOUNT;
            g_usbDeviceCount++;
        }
        break;
    case USB_MSC_NOTIFY_UMOUNT:
        g_driveUmounting++;
        if (strstr(dev, "mmc")) {
            notify.notifyType = HSVC_FMGR_NOTIFY_SD_UNMOUNT;
            if (g_sdDeviceCount > 0)
                g_sdDeviceCount--;
        } else {
            notify.notifyType = HSVC_FMGR_NOTIFY_USB_UNMOUNT;
            if (g_usbDeviceCount > 0)
                g_usbDeviceCount--;
        }
        break;
    case USB_MSC_NOTIFY_MOUNT_FAIL:
        if (strstr(dev, "mmc"))
            notify.notifyType = HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL;
        else
            notify.notifyType = HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL;
        break;
    case USB_MSC_NOTIFY_UMOUNT_FAIL:
        if (strstr(dev, "mmc"))
            notify.notifyType = HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL;
        else
            notify.notifyType = HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL;
        break;
    case USB_MSC_NOTIFY_UMOUNT_SUCCESS:
        g_driveUmounting--;
        if (strstr(dev, "mmc"))
            notify.notifyType = HSVC_FMGR_NOTIFY_SD_UNMOUNT_SUCCESS;
        else
            notify.notifyType = HSVC_FMGR_NOTIFY_USB_UNMOUNT_SUCCESS;
        break;
    default:
        return 0;
    }

    strncpy(notify.mountPoint, dev, sizeof(notify.mountPoint));
    SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
    return 0;
}

static void FmgrStorageNotificationInit(void)
{
    hudi_sysnotify_event_register(USB_MSC_NOTIFY_MOUNT, StorageNotification, NULL);
    hudi_sysnotify_event_register(USB_MSC_NOTIFY_UMOUNT, StorageNotification, NULL);
    hudi_sysnotify_event_register(USB_MSC_NOTIFY_UMOUNT_SUCCESS, StorageNotification, NULL);
    hudi_sysnotify_event_register(USB_MSC_NOTIFY_MOUNT_FAIL, StorageNotification, NULL);
    hudi_sysnotify_event_register(USB_MSC_NOTIFY_UMOUNT_FAIL, StorageNotification, NULL);
}

static BOOL Initialize(Service *service, Identity identity)
{
    (void)service;
    (void)identity;
    Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
    SAMGR_AddTopic(&topic);
    FmgrStorageNotificationInit();
    return TRUE;
}

static int FmgrOpenSession(int32_t sessionId)
{
    if (sessionId == INVALID_SESSION_ID)
        return -EINVAL;
    if (GetFmgrList(sessionId))
        return 0;
    FmgrList *fmgrList = malloc(sizeof(FmgrList));
    if (fmgrList == NULL)
        return -ENOMEM;
    memset(fmgrList, 0, sizeof(FmgrList));
    INIT_HLIST_HEAD(&fmgrList->list);
    INIT_HLIST_HEAD(&fmgrList->folders);
    INIT_HLIST_HEAD(&fmgrList->items);
    INIT_HLIST_HEAD(&fmgrList->subtts);
    fmgrList->sessionId = sessionId;
    pthread_mutex_init(&fmgrList->lock, NULL);
    pthread_mutex_lock(&g_fmgrMtx);
    hlist_add_tail(&fmgrList->list, &g_fmgrList);
    pthread_mutex_unlock(&g_fmgrMtx);
    Binder binder = {
        .OnSessionClosed = OnSessionCloseFmgr,
        .cookie = fmgrList,
    };
    SAMGR_AddSessionBinder(sessionId, &binder, "FMGR");
    return 0;
}

/* [全盘快照每类上限] 仅 mediaSnapshot(联合全盘扫描)模式生效：三类媒体
 * 分别计数，单类达到 HSVC_FMGR_SNAPSHOT_PER_TYPE_MAX 后不再收录该类
 * 文件，其余类型继续；三类全满可提前结束遍历。普通 NEW_LIST 的
 * stopCount 语义不变。计数只由 scan worker 单线程读写，无需加锁。 */
static int FmgrSnapshotTypeIndex(unsigned int fileType)
{
    switch (fileType) {
    case HSVC_FMGR_FILE_TYPE_VIDEO: return 0;
    case HSVC_FMGR_FILE_TYPE_MUSIC: return 1;
    case HSVC_FMGR_FILE_TYPE_PHOTO: return 2;
    default: return -1;
    }
}
static bool FmgrSnapshotTypeFull(FmgrList *fmgrList, unsigned int fileType)
{
    int idx = FmgrSnapshotTypeIndex(fileType);
    if (idx < 0)
        return false;
    return fmgrList->snapshotTypeCounts[idx] >= HSVC_FMGR_SNAPSHOT_PER_TYPE_MAX;
}
static bool FmgrSnapshotAllTypesFull(FmgrList *fmgrList)
{
    return FmgrSnapshotTypeFull(fmgrList, HSVC_FMGR_FILE_TYPE_VIDEO) &&
           FmgrSnapshotTypeFull(fmgrList, HSVC_FMGR_FILE_TYPE_MUSIC) &&
           FmgrSnapshotTypeFull(fmgrList, HSVC_FMGR_FILE_TYPE_PHOTO);
}
static int FmgrScanDir(const char *path, FmgrList *fmgrList, FileItem *parent,
                       unsigned char isRecursiveScan, unsigned int stopCount,
                       const FmgrScanPathNode *parentPathNode)
{
    struct dirent *entry;
    DIR *dirp;
    int nameLen;
    unsigned int fileType;
    struct hlist_head folderList;
    struct hlist_head fileList;
    struct hlist_head subttList;
    bool incremental = (fmgrList->flushThreshold > 0);
    unsigned int batchVisible = 0;
    unsigned int batchDirsVisible = 0;
    int ret = 0;
    FileItem **dirArray = NULL;
    unsigned int dirArrayCount = 0;
    unsigned int dirArrayCapacity = 0;
    FmgrScanPathNode pathNode;
    if (isRecursiveScan) {
        struct stat pathStat = {0};
        if (stat(path, &pathStat) != 0)
            return -EFAULT;
        if (parentPathNode != NULL &&
            parentPathNode->depth >= FMGR_RECURSIVE_MAX_DEPTH)
            return 0;
        if (FmgrScanPathContains(parentPathNode, pathStat.st_dev, pathStat.st_ino))
            return 0;
        pathNode.device = pathStat.st_dev;
        pathNode.inode = pathStat.st_ino;
        pathNode.depth = parentPathNode ? parentPathNode->depth + 1 : 0;
        pathNode.parent = parentPathNode;
        parentPathNode = &pathNode;
    }

    if ((dirp = opendir(path)) == NULL)
        return -EFAULT;

    INIT_HLIST_HEAD(&folderList);
    INIT_HLIST_HEAD(&fileList);
    INIT_HLIST_HEAD(&subttList);

    while ((entry = readdir(dirp)) != NULL) {
        if (!strcmp(entry->d_name, "."))
            continue;
        if (!strcmp(entry->d_name, ".."))
            continue;

        if (incremental && fmgrList->cancelScan) {
            ret = -ECANCELED;
            break;
        }

        if (entry->d_type == DT_DIR && !(fmgrList->typeFilter & HSVC_FMGR_FILE_TYPE_DIR) && !isRecursiveScan)
            continue;

        if (entry->d_type == DT_DIR)
            fileType = HSVC_FMGR_FILE_TYPE_DIR;
        else
            fileType = GetFileType(fmgrList->typeFilter, entry->d_name);

        if (fileType == 0)
            continue;

        /* [全盘快照每类上限] 该类已满：跳过此文件(不建节点不计数)；
         * 三类全满则整个目录的剩余条目都不再处理 */
        if (fmgrList->mediaSnapshot) {
            if (FmgrSnapshotAllTypesFull(fmgrList))
                break;
            if (fileType != HSVC_FMGR_FILE_TYPE_DIR) {
                int typeIdx = FmgrSnapshotTypeIndex(fileType);
                if (typeIdx >= 0) {
                    if (FmgrSnapshotTypeFull(fmgrList, fileType))
                        continue;
                    if (++fmgrList->snapshotTypeCounts[typeIdx] ==
                        HSVC_FMGR_SNAPSHOT_PER_TYPE_MAX)
                        printf("[FMGR][SNAPSHOT] media type %u reached per-type cap %u\n",
                               fileType, (unsigned)HSVC_FMGR_SNAPSHOT_PER_TYPE_MAX);
                }
            }
        }

        if (fileType == HSVC_FMGR_FILE_TYPE_DIR && isRecursiveScan) {
            if (dirArrayCount == dirArrayCapacity) {
                unsigned int newCap = (dirArrayCapacity == 0) ? 32 : (dirArrayCapacity * 2);
                FileItem **tmp = (FileItem **)realloc(dirArray, newCap * sizeof(FileItem *));
                if (tmp == NULL) {
                    ret = -ENOMEM;
                    break;
                }
                dirArray = tmp;
                dirArrayCapacity = newCap;
            }
        }

        nameLen = strlen(entry->d_name);
        FileItem *fileItem = (FileItem *)malloc(sizeof(FileItem) + nameLen + 1);
        if (fileItem == NULL) {
            ret = -ENOMEM;
            break;
        }

        memset(fileItem, 0, sizeof(FileItem) + nameLen + 1);
        INIT_HLIST_HEAD(&fileItem->subtts);
        memcpy(fileItem->name, entry->d_name, nameLen);
        fileItem->type = fileType;
        fileItem->parent = parent;

        bool countsVisible = false;
        bool countsDir = false;

        if (fileType == HSVC_FMGR_FILE_TYPE_DIR) {
            hlist_add_tail(&fileItem->list, &folderList);
            if (!isRecursiveScan) {
                countsVisible = true;
                countsDir = true;
            } else if (fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR) {
                countsVisible = true;
                countsDir = true;
            }
            if (isRecursiveScan)
                dirArray[dirArrayCount++] = fileItem;
        } else if (fileType == HSVC_FMGR_FILE_TYPE_SUBTT) {
            hlist_add_tail(&fileItem->list, &subttList);
        } else {
            hlist_add_tail(&fileItem->list, &fileList);
            countsVisible = true;
        }

        if (incremental) {
            if (countsVisible) {
                if (stopCount > 0) {
                    unsigned int base;
                    pthread_mutex_lock(&fmgrList->lock);
                    base = fmgrList->total + fmgrList->pendingEntries + batchVisible;
                    pthread_mutex_unlock(&fmgrList->lock);
                    if (base >= stopCount) {
                        free(fileItem);
                        ret = -ENFILE;
                        break;
                    }
                }
                batchVisible++;
            }
            if (countsDir)
                batchDirsVisible++;

            if (fmgrList->flushThreshold > 0 && batchVisible >= fmgrList->flushThreshold) {
                pthread_mutex_lock(&fmgrList->lock);
                if (!isRecursiveScan) {
                    hlist_splice_tail(&folderList, &fmgrList->items);
                    hlist_splice_tail(&fileList, &fmgrList->items);
                } else {
                    hlist_splice_tail(&folderList, &fmgrList->folders);
                    hlist_splice_tail(&fileList, &fmgrList->items);
                }
                hlist_splice_tail(&subttList, &fmgrList->subtts);
                fmgrList->pendingEntries += batchVisible;
                fmgrList->pendingDirs += batchDirsVisible;
                pthread_mutex_unlock(&fmgrList->lock);

                INIT_HLIST_HEAD(&folderList);
                INIT_HLIST_HEAD(&fileList);
                INIT_HLIST_HEAD(&subttList);
                batchVisible = 0;
                batchDirsVisible = 0;

                FmgrFlushPendingIfNeeded(fmgrList, false);

                if (stopCount > 0) {
                    unsigned int visible;
                    pthread_mutex_lock(&fmgrList->lock);
                    visible = fmgrList->total + fmgrList->pendingEntries;
                    pthread_mutex_unlock(&fmgrList->lock);
                    if (visible >= stopCount) {
                        ret = -ENFILE;
                        break;
                    }
                }
            }
        } else {
            if (countsVisible)
                fmgrList->total++;
            if (countsDir)
                fmgrList->dirCount++;
            if (stopCount > 0 && fmgrList->total >= stopCount) {
                ret = -ENFILE;
                break;
            }
        }
    }

    closedir(dirp);

    if (!incremental) {
        hlist_sort(NULL, &folderList, cmp);
        hlist_sort(NULL, &fileList, cmp);
        pthread_mutex_lock(&fmgrList->lock);
        if (!isRecursiveScan) {
            hlist_splice_tail(&folderList, &fmgrList->items);
            hlist_splice_tail(&fileList, &fmgrList->items);
        } else {
            hlist_splice_tail(&folderList, &fmgrList->folders);
            hlist_splice_tail(&fileList, &fmgrList->items);
        }
        hlist_splice_tail(&subttList, &fmgrList->subtts);
        pthread_mutex_unlock(&fmgrList->lock);
    } else {
        pthread_mutex_lock(&fmgrList->lock);
        if (!isRecursiveScan) {
            hlist_splice_tail(&folderList, &fmgrList->items);
            hlist_splice_tail(&fileList, &fmgrList->items);
        } else {
            hlist_splice_tail(&folderList, &fmgrList->folders);
            hlist_splice_tail(&fileList, &fmgrList->items);
        }
        hlist_splice_tail(&subttList, &fmgrList->subtts);
        fmgrList->pendingEntries += batchVisible;
        fmgrList->pendingDirs += batchDirsVisible;
        pthread_mutex_unlock(&fmgrList->lock);

        if (ret != -ECANCELED)
            FmgrFlushPendingIfNeeded(fmgrList, false);

        if (ret == 0 && stopCount > 0) {
            unsigned int visible;
            pthread_mutex_lock(&fmgrList->lock);
            visible = fmgrList->total + fmgrList->pendingEntries;
            pthread_mutex_unlock(&fmgrList->lock);
            if (visible >= stopCount)
                ret = -ENFILE;
        }
    }

    if (isRecursiveScan && dirArray != NULL && ret >= 0) {
        unsigned int i;
        for (i = 0; i < dirArrayCount; i++) {
            if (incremental && fmgrList->cancelScan) {
                ret = -ECANCELED;
                break;
            }
            /* [全盘快照每类上限] 三类全满：停止递归遍历，ret 保持 0，
             * 快照仍视为完整完成(克隆校验依赖 scanComplete) */
            if (fmgrList->mediaSnapshot && FmgrSnapshotAllTypesFull(fmgrList))
                break;
            char *newPath;
            if (asprintf(&newPath, "%s/%s", path, dirArray[i]->name) == -1) {
                ret = -ENOMEM;
                break;
            }
            int rc = FmgrScanDir(newPath, fmgrList, dirArray[i], isRecursiveScan,
                                 stopCount, parentPathNode);
            free(newPath);
            if (rc < 0 && rc != -EFAULT) {
                ret = rc;
                break;
            }
        }
    }

    if (dirArray)
        free(dirArray);

    return ret;
}

typedef struct {
    FileItem *src;
    FileItem *dst;
} FmgrClonePair;

static FileItem *FmgrCloneFileItem(const FileItem *srcItem, FileItem *parentClone)
{
    size_t nameLen = strlen(srcItem->name);
    FileItem *clone = (FileItem *)malloc(sizeof(FileItem) + nameLen + 1);
    if (clone == NULL)
        return NULL;
    memcpy(clone, srcItem, sizeof(FileItem));
    clone->parent = parentClone;
    INIT_HLIST_HEAD(&clone->subtts);
    memcpy(clone->name, srcItem->name, nameLen + 1);
    return clone;
}

static FileItem *FmgrClonePairLookup(const FmgrClonePair *pairs, unsigned int count,
                                     const FileItem *src)
{
    unsigned int i;
    if (src == NULL)
        return NULL;
    for (i = 0; i < count; i++) {
        if (pairs[i].src == src)
            return pairs[i].dst;
    }
    return NULL;
}

/* [U盘起播耗时] 同根目录+同过滤参数的完整同步列表已在其他会话存在且扫描
 * 完成时，直接内存克隆该列表，跳过文件系统重扫：自动播放链路里 app 全列
 * 表会话与 Av 播放列表会话会先后对同一 U 盘根 NewList 两次，列表/视频页
 * 重进同理。仅同步请求（flushThreshold==0）且源同为同步扫描完成（同步路
 * 径带排序，克隆保序）才生效；增量扫描的渐进上报语义不受影响。
 * 持 g_fmgrMtx 排除并发会话删除/新建，持源锁排除并发重扫，持目的锁构建。
 * 父链只指向目录项：先克隆目录并建立映射，再按映射克隆文件/字幕。 */
static bool FmgrTryCloneList(FmgrList *dst)
{
    FmgrList *src = NULL;
    FmgrList *it, *next;
    FileItem *item, *nextItem;
    FmgrClonePair *pairs = NULL;
    unsigned int pairCount = 0;
    unsigned int pairCap = 0;
    bool cloned = false;
    unsigned int i;

    pthread_mutex_lock(&g_fmgrMtx);
    hlist_for_each_entry_safe(it, next, &g_fmgrList, list) {
        if (it == dst)
            continue;
        pthread_mutex_lock(&it->lock);
        if (!it->mediaSnapshot && !dst->mediaSnapshot &&
            !it->scanRunning && it->scanComplete &&
            it->typeFilter == dst->typeFilter &&
            it->isRecursiveScan == dst->isRecursiveScan &&
            it->stopCount == dst->stopCount &&
            strcmp(it->dirPath, dst->dirPath) == 0) {
            src = it;
            break;
        }
        pthread_mutex_unlock(&it->lock);
    }
    if (src == NULL) {
        pthread_mutex_unlock(&g_fmgrMtx);
        return false;
    }

    pthread_mutex_lock(&dst->lock);

    hlist_for_each_entry_safe(item, nextItem, &src->folders, list) {
        FileItem *clone = FmgrCloneFileItem(item, NULL);
        if (clone == NULL)
            goto fail;
        if (pairCount == pairCap) {
            unsigned int newCap = pairCap ? pairCap * 2 : 32;
            FmgrClonePair *tmp = (FmgrClonePair *)realloc(pairs, newCap * sizeof(*pairs));
            if (tmp == NULL) {
                free(clone);
                goto fail;
            }
            pairs = tmp;
            pairCap = newCap;
        }
        pairs[pairCount].src = item;
        pairs[pairCount].dst = clone;
        pairCount++;
        hlist_add_tail(&clone->list, &dst->folders);
    }
    for (i = 0; i < pairCount; i++)
        pairs[i].dst->parent = FmgrClonePairLookup(pairs, pairCount, pairs[i].src->parent);

    hlist_for_each_entry_safe(item, nextItem, &src->items, list) {
        FileItem *clone = FmgrCloneFileItem(item, FmgrClonePairLookup(pairs, pairCount, item->parent));
        if (clone == NULL)
            goto fail;
        hlist_add_tail(&clone->list, &dst->items);
        FileItem *s, *sn;
        hlist_for_each_entry_safe(s, sn, &item->subtts, list) {
            FileItem *subClone = FmgrCloneFileItem(s, clone);
            if (subClone == NULL)
                goto fail;
            hlist_add_tail(&subClone->list, &clone->subtts);
        }
    }

    hlist_for_each_entry_safe(item, nextItem, &src->subtts, list) {
        FileItem *clone = FmgrCloneFileItem(item, FmgrClonePairLookup(pairs, pairCount, item->parent));
        if (clone == NULL)
            goto fail;
        hlist_add_tail(&clone->list, &dst->subtts);
    }

    dst->scanComplete = true;
    dst->total = src->total;
    dst->dirCount = src->dirCount;
    dst->pendingEntries = 0;
    dst->pendingDirs = 0;
    cloned = true;
    goto out;

fail:
    {
        unsigned int savedStop = dst->stopCount;
        unsigned int savedFlush = dst->flushThreshold;
        FmgrDeleteListItems(dst, false);
        dst->stopCount = savedStop;
        dst->flushThreshold = savedFlush;
    }
out:
    pthread_mutex_unlock(&dst->lock);
    pthread_mutex_unlock(&src->lock);
    pthread_mutex_unlock(&g_fmgrMtx);
    free(pairs);
    return cloned;
}
/* A completed explicit snapshot is the only legal source. Never scan on a
 * miss: callers must handle failure without falling into ordinary NEW_LIST.
 * Build into a temporary list so allocation failure preserves the destination. */
static HsvcFmgrNewListResp *FmgrCloneMediaSnapshot(int32_t sessionId,
    const HsvcFmgrCloneMediaSnapshotReq *req)
{
    if (!req || sessionId == req->sourceSessionId ||
        (req->typeFilter != HSVC_FMGR_FILE_TYPE_MUSIC &&
         req->typeFilter != HSVC_FMGR_FILE_TYPE_VIDEO &&
         req->typeFilter != HSVC_FMGR_FILE_TYPE_PHOTO)) return NULL;
    FmgrList *src = NULL, *target = NULL, *it, *next;
    FmgrList temp = {0}, *dst = &temp;
    FileItem *item, *nextItem;
    FmgrClonePair *pairs = NULL;
    unsigned int pairCount = 0, pairCap = 0, i;
    HsvcFmgrNewListResp *resp = NULL;
    INIT_HLIST_HEAD(&dst->folders);
    INIT_HLIST_HEAD(&dst->items);
    INIT_HLIST_HEAD(&dst->subtts);
    pthread_mutex_lock(&g_fmgrMtx);
    hlist_for_each_entry_safe(it, next, &g_fmgrList, list) {
        if (it->sessionId == sessionId) target = it;
        if (it->sessionId == req->sourceSessionId) src = it;
    }
    if (!src || !target) goto unlock_global;
    pthread_mutex_lock(&src->lock);
    pthread_mutex_lock(&target->lock);
    if (!src->mediaSnapshot || !src->isRecursiveScan || !src->scanComplete ||
        src->scanRunning || src->cancelScan || target->scanRunning || target->scanThreadValid ||
        (src->typeFilter & req->typeFilter) != req->typeFilter) goto fail;
    hlist_for_each_entry_safe(item, nextItem, &src->folders, list) {
        FileItem *clone = FmgrCloneFileItem(item, NULL);
        if (clone == NULL)
            goto fail;
        if (pairCount == pairCap) {
            unsigned int newCap = pairCap ? pairCap * 2 : 32;
            FmgrClonePair *tmp = (FmgrClonePair *)realloc(pairs, newCap * sizeof(*pairs));
            if (tmp == NULL) {
                free(clone);
                goto fail;
            }
            pairs = tmp;
            pairCap = newCap;
        }
        pairs[pairCount].src = item;
        pairs[pairCount].dst = clone;
        pairCount++;
        hlist_add_tail(&clone->list, &dst->folders);
    }
    for (i = 0; i < pairCount; i++)
        pairs[i].dst->parent = FmgrClonePairLookup(pairs, pairCount, pairs[i].src->parent);

    hlist_for_each_entry_safe(item, nextItem, &src->items, list) {
        if (GetFileType(req->typeFilter, item->name) != req->typeFilter) continue;
        FileItem *clone = FmgrCloneFileItem(item, FmgrClonePairLookup(pairs, pairCount, item->parent));
        if (clone == NULL)
            goto fail;
        clone->type = req->typeFilter;
        hlist_add_tail(&clone->list, &dst->items);
        ++dst->total;
        FileItem *s, *sn;
        hlist_for_each_entry_safe(s, sn, &item->subtts, list) {
            FileItem *subClone = FmgrCloneFileItem(s,
                FmgrClonePairLookup(pairs, pairCount, s->parent));
            if (subClone == NULL)
                goto fail;
            hlist_add_tail(&subClone->list, &clone->subtts);
        }
    }

    hlist_for_each_entry_safe(item, nextItem, &src->subtts, list) {
        if (req->typeFilter == HSVC_FMGR_FILE_TYPE_PHOTO) continue;
        FileItem *clone = FmgrCloneFileItem(item, FmgrClonePairLookup(pairs, pairCount, item->parent));
        if (clone == NULL)
            goto fail;
        hlist_add_tail(&clone->list, &dst->subtts);
    }


    resp = malloc(sizeof(*resp));
    if (!resp) goto fail;
    FmgrDeleteListItems(target, false);
    hlist_splice_tail(&dst->folders, &target->folders);
    hlist_splice_tail(&dst->items, &target->items);
    hlist_splice_tail(&dst->subtts, &target->subtts);
    INIT_HLIST_HEAD(&dst->folders);
    INIT_HLIST_HEAD(&dst->items);
    INIT_HLIST_HEAD(&dst->subtts);
    target->total = dst->total;
    target->dirCount = src->dirCount;
    target->typeFilter = req->typeFilter;
    target->isRecursiveScan = 1;
    target->stopCount = 0xFFFFFFFFu;
    target->mediaSnapshot = target->scanComplete = true;
    strcpy(target->dirPath, src->dirPath);
    resp->totalCount = target->total;
    resp->dirCount = target->dirCount;
fail:
    FmgrDeleteListItems(dst, false);
    pthread_mutex_unlock(&target->lock);
    pthread_mutex_unlock(&src->lock);
unlock_global:
    pthread_mutex_unlock(&g_fmgrMtx);
    free(pairs);
    return resp;
}

static HsvcFmgrNewListResp *FmgrNewListWithMode(int32_t sessionId, HsvcFmgrNewListReq *req, bool mediaSnapshot)
{
    FmgrList *fmgrList = GetFmgrList(sessionId);
    unsigned int isRecursiveScan = 0;
    int timeout = 25;
    unsigned int stopCount;
    unsigned int flushThreshold;

    if (fmgrList == NULL || req == NULL || req->path[0] == '\0')
        return NULL;

    if (g_driveUmounting > 0 && !strcmp(req->path, "/media")) {
        while (g_driveUmounting > 0 && timeout-- > 0)
            usleep(100000);
    }

    HsvcFmgrNewListResp *resp = malloc(sizeof(*resp));
    if (resp == NULL)
        return NULL;

    stopCount = (req->stopCount > 0) ? req->stopCount : CONFIG_HSVC_FMGR_MAX_FILES;
    flushThreshold = req->flushThreshold;
    if (flushThreshold == 0 || flushThreshold == (unsigned int)(-1))
        flushThreshold = 0;

    FmgrCancelScan(fmgrList);

    pthread_mutex_lock(&fmgrList->lock);
    FmgrDeleteListItems(fmgrList, false);
    fmgrList->mediaSnapshot = mediaSnapshot;
    fmgrList->typeFilter = req->typeFilter;
    fmgrList->isRecursiveScan = isRecursiveScan = req->isRecursiveScan;
    fmgrList->stopCount = stopCount;
    fmgrList->flushThreshold = flushThreshold;
    fmgrList->pendingEntries = 0;
    fmgrList->pendingDirs = 0;
    fmgrList->total = 0;
    fmgrList->dirCount = 0;
    memset(fmgrList->snapshotTypeCounts, 0, sizeof(fmgrList->snapshotTypeCounts));
    fmgrList->cancelScan = false;
    strncpy(fmgrList->dirPath, req->path, HSVC_FMGR_MAX_PATH_LEN - 1);
    fmgrList->dirPath[HSVC_FMGR_MAX_PATH_LEN - 1] = '\0';
    pthread_mutex_unlock(&fmgrList->lock);

    if (flushThreshold == 0) {
        if (FmgrTryCloneList(fmgrList)) {
            pthread_mutex_lock(&fmgrList->lock);
            resp->totalCount = fmgrList->total;
            resp->dirCount = fmgrList->dirCount;
            pthread_mutex_unlock(&fmgrList->lock);
            return resp;
        }
        int ret = FmgrScanDir(req->path, fmgrList, NULL, isRecursiveScan, stopCount, NULL);
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->scanComplete = (ret == 0);
        if (isRecursiveScan) {
            hlist_sort(NULL, &fmgrList->items, cmp);
            if (fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
                hlist_sort(NULL, &fmgrList->folders, cmp);
        } else {
            hlist_sort(NULL, &fmgrList->items, cmp);
        }
        resp->totalCount = fmgrList->total;
        resp->dirCount = fmgrList->dirCount;
        pthread_mutex_unlock(&fmgrList->lock);
        return resp;
    }

    FmgrScanTask *task = malloc(sizeof(FmgrScanTask));
    if (task == NULL) {
        if (mediaSnapshot) { free(resp); return NULL; }
        /* fallback to同步扫描 */
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->flushThreshold = 0;
        pthread_mutex_unlock(&fmgrList->lock);
        int ret = FmgrScanDir(req->path, fmgrList, NULL, isRecursiveScan, stopCount, NULL);
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->scanComplete = (ret == 0);
        hlist_sort(NULL, &fmgrList->items, cmp);
        if (isRecursiveScan && fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
            hlist_sort(NULL, &fmgrList->folders, cmp);
        resp->totalCount = fmgrList->total;
        resp->dirCount = fmgrList->dirCount;
        pthread_mutex_unlock(&fmgrList->lock);
        FmgrPublishScanNotify(fmgrList, ret == 0 ? HSVC_FMGR_NOTIFY_SCAN_FINISHED :
            HSVC_FMGR_NOTIFY_SCAN_CANCELLED, 0);
        return resp;
    }

    task->fmgrList = fmgrList;
    task->req = *req;

    pthread_mutex_lock(&fmgrList->lock);
    fmgrList->scanRunning = true;
    fmgrList->scanThreadValid = true;
    pthread_mutex_unlock(&fmgrList->lock);

    if (pthread_create(&fmgrList->scanThread, NULL, FmgrScanWorker, task) != 0) {
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->scanRunning = false;
        fmgrList->scanThreadValid = false;
        fmgrList->flushThreshold = 0;
        pthread_mutex_unlock(&fmgrList->lock);
        free(task);
        if (mediaSnapshot) { free(resp); return NULL; }
        int ret = FmgrScanDir(req->path, fmgrList, NULL, isRecursiveScan, stopCount, NULL);
        pthread_mutex_lock(&fmgrList->lock);
        fmgrList->scanComplete = (ret == 0);
        hlist_sort(NULL, &fmgrList->items, cmp);
        if (isRecursiveScan && fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR)
            hlist_sort(NULL, &fmgrList->folders, cmp);
        resp->totalCount = fmgrList->total;
        resp->dirCount = fmgrList->dirCount;
        pthread_mutex_unlock(&fmgrList->lock);
        FmgrPublishScanNotify(fmgrList, ret == 0 ? HSVC_FMGR_NOTIFY_SCAN_FINISHED :
            HSVC_FMGR_NOTIFY_SCAN_CANCELLED, 0);
        return resp;
    }

    resp->totalCount = 0;
    resp->dirCount = 0;
    return resp;
}

static HsvcFmgrNewListResp *FmgrNewList(int32_t sessionId, HsvcFmgrNewListReq *req)
{
    return FmgrNewListWithMode(sessionId, req, false);
}

static HsvcFmgrNewListResp *FmgrNewMediaSnapshot(int32_t sessionId, HsvcFmgrNewListReq *req)
{
    if (!req || !memchr(req->path, 0, sizeof(req->path)) || !req->path[0]) return NULL;
    req->typeFilter = HSVC_FMGR_MEDIA_TYPES;
    req->isRecursiveScan = 1;
    req->stopCount = 0xFFFFFFFFu;
    req->flushThreshold = 0x7FFFFFFFu;
    printf("[FMGR][SNAPSHOT] scan once root=%s session=%ld\n", req->path, (long)sessionId);
    return FmgrNewListWithMode(sessionId, req, true);
}

static void *FmgrScanWorker(void *arg)
{
    FmgrScanTask *task = (FmgrScanTask *)arg;
    FmgrList *fmgrList = task->fmgrList;
    HsvcFmgrNewListReq req = task->req;
    bool cancelled = false;
    int ret;

    free(task);

    ret = FmgrScanDir(req.path, fmgrList, NULL, req.isRecursiveScan,
                      fmgrList->stopCount, NULL);
    if (ret == 0)
        FmgrFlushPendingIfNeeded(fmgrList, true);
    else
        FmgrFlushAllPending(fmgrList);

    pthread_mutex_lock(&fmgrList->lock);
    bool joinRequested = fmgrList->cancelScan;
    cancelled = joinRequested || (ret != 0);
    fmgrList->scanComplete = !cancelled;
    fmgrList->scanRunning = false;
    fmgrList->cancelScan = false;
    /* Keep scanThreadValid set until the terminal notification is sent. */
    pthread_mutex_unlock(&fmgrList->lock);
    /* CloseSession joins this worker before freeing the list. Publish after
     * unlocking so callbacks that inspect the list cannot self-deadlock. */
    FmgrPublishScanNotify(fmgrList, cancelled ? HSVC_FMGR_NOTIFY_SCAN_CANCELLED :
        HSVC_FMGR_NOTIFY_SCAN_FINISHED, 0);
    /* Explicit snapshots have an owner that always closes/joins the scan.
     * Keep the join handle even after completion: close may race this tail. */
    if (fmgrList->mediaSnapshot)
        return NULL;
    pthread_mutex_lock(&fmgrList->lock);
    fmgrList->scanThreadValid = false;
    fmgrList->scanThread = 0;
    pthread_mutex_unlock(&fmgrList->lock);
    if (!joinRequested)
        pthread_detach(pthread_self());

    return NULL;
}

static unsigned int GetHashWithParent(FileItem *item, unsigned int hash)
{
    if (item->parent)
        hash = GetHashWithParent(item->parent, hash);
    hash = BKDRHash("/", hash);
    hash = BKDRHash(item->name, hash);
    return hash;
}

static unsigned int GetHash(char *dirPath, FileItem *item)
{
    unsigned int hash = 0;
    hash = BKDRHash(dirPath, hash);
    hash = GetHashWithParent(item, hash);
    return hash;
}

static HsvcFmgrGetItemsResp *FmgrGetItems(int32_t sessionId, HsvcFmgrGetItemsReq *req)
{
    HsvcFmgrGetItemsResp *resp = NULL;
    unsigned int index = 0;
    unsigned int num = 0;
    unsigned int limit = 0;
    struct hlist_head *head;

    FmgrList *fmgrList = GetFmgrList(sessionId);
    if (fmgrList == NULL)
        return NULL;

    resp = malloc(sizeof(*resp) + req->num * sizeof(HsvcFmgrItem));
    if (resp == NULL)
        return NULL;

    resp->num = 0;

    pthread_mutex_lock(&fmgrList->lock);
    FileItem *item, *next;
    if (fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR && fmgrList->isRecursiveScan) {
        head = &fmgrList->folders;
        limit = fmgrList->dirCount;
    } else {
        head = &fmgrList->items;
        limit = fmgrList->total;
    }

    if (req->startId >= limit) {
        pthread_mutex_unlock(&fmgrList->lock);
        return resp;
    }

    hlist_for_each_entry_safe(item, next, head, list) {
        if (index >= limit)
            break;
        if (index >= req->startId) {
            if (num >= req->num)
                break;
            if (!item->hash)
                item->hash = GetHash(fmgrList->dirPath, item);
            resp->items[num].type = item->type;
            resp->items[num].name[0] = '\0';
            resp->items[num].hash = item->hash;
            strncat(resp->items[num].name, item->name, HSVC_FMGR_MAX_FILENAME_LEN - 1);
            num++;
        }
        index++;
    }

    resp->num = num;
    pthread_mutex_unlock(&fmgrList->lock);
    return resp;
}

static char *strnappend(char *dest, const char *src, size_t n)
{
    unsigned i, j;
    for (j = 0; j < n && dest[j] != '\0'; j++)
        ;
    for (i = 0; (j + i) < n && src[i] != '\0'; i++)
        dest[j + i] = src[i];
     dest[j + i] = '\0';
     return dest;
}

static bool IsFileNameMatched(const char *filename1, const char *filename2)
{
    const char *dot1 = strrchr(filename1, '.');
    const char *dot2 = strrchr(filename2, '.');
    size_t len1, len2;

    if (!dot1)
        len1 = strlen(filename1);
    else
        len1 = dot1 - filename1;

    if (!dot2)
        len2 = strlen(filename2);
    else
        len2 = dot2 - filename2;

    if (len1 != len2)
        return false;

    return strncmp(filename1, filename2, len1) == 0;
}

typedef enum { IDX_EXT, SUB_EXT, OTHER_EXT } FileExt;
static FileExt GetFileExtension(const char *filename)
{
    const char *idx_suffix = ".idx";
    const char *sub_suffix = ".sub";
    size_t filename_len = strlen(filename);
    size_t idx_suffix_len = 4; //strlen(idx_suffix);
    size_t sub_suffix_len = 4; //strlen(sub_suffix);

    if (filename_len < idx_suffix_len && filename_len < sub_suffix_len) {
        return OTHER_EXT;
    }

    if (strcmp(filename + filename_len - idx_suffix_len, idx_suffix) == 0) {
        return IDX_EXT;
    }

    if (strcmp(filename + filename_len - sub_suffix_len, sub_suffix) == 0) {
        return SUB_EXT;
    }

    return OTHER_EXT;
}

static void GetPathWithParentDepth(char *path, FileItem *item, unsigned int depth)
{
    if (item == NULL || depth >= FMGR_PARENT_CHAIN_MAX_DEPTH)
        return;
    if (item->parent)
        GetPathWithParentDepth(path, item->parent, depth + 1);
    strnappend(path, "/", HSVC_FMGR_MAX_PATH_LEN - 1);
    strnappend(path, item->name, HSVC_FMGR_MAX_PATH_LEN - 1);
}

static void GetPathWithParent(char *path, FileItem *item)
{
    GetPathWithParentDepth(path, item, 0);
}

static HsvcFmgrDirectoryPathsResp *FmgrGetDirectoryPaths(int32_t sessionId,
                                                       const HsvcFmgrGetItemsReq *req)
{
    FmgrList *list = GetFmgrList(sessionId);
    if (!list || !req || !req->num || req->num > HSVC_FMGR_DIRECTORY_BATCH_MAX)
        return NULL;
    HsvcFmgrDirectoryPathsResp *resp = calloc(1, sizeof(*resp) +
        req->num * HSVC_FMGR_MAX_PATH_LEN);
    if (!resp) return NULL;
    pthread_mutex_lock(&list->lock);
    if (list->scanRunning || !list->scanComplete || list->cancelScan) {
        pthread_mutex_unlock(&list->lock);
        free(resp);
        return NULL;
    }
    FileItem *item, *next;
    unsigned index = 0;
    hlist_for_each_entry_safe(item, next, &list->folders, list) {
        if (index++ < req->startId) continue;
        char *path = resp->paths[resp->num++];
        strnappend(path, list->dirPath, HSVC_FMGR_MAX_PATH_LEN - 1);
        GetPathWithParent(path, item);
        if (resp->num == req->num) break;
    }
    pthread_mutex_unlock(&list->lock);
    return resp;
}

static HsvcFmgrGetItemFullPathResp *FmgrGetFullPath(int32_t sessionId, unsigned int itemId)
{
    FmgrList *fmgrList = GetFmgrList(sessionId);
    if (fmgrList == NULL)
        return NULL;

    HsvcFmgrGetItemFullPathResp *resp = malloc(sizeof(*resp));
    if (resp == NULL)
        return NULL;

    resp->numSubtt = 0;
    resp->path[0] = '\0';

    pthread_mutex_lock(&fmgrList->lock);
    struct hlist_head *head;
    FileItem *item, *next;
    FileItem *s, *n;
    unsigned int index = 0;
    unsigned int limit = 0;
    if (fmgrList->typeFilter == HSVC_FMGR_FILE_TYPE_DIR && fmgrList->isRecursiveScan) {
        head = &fmgrList->folders;
        limit = fmgrList->dirCount;
    } else {
        head = &fmgrList->items;
        limit = fmgrList->total;
    }
    if (itemId >= limit) {
        pthread_mutex_unlock(&fmgrList->lock);
        return resp;
    }
    hlist_for_each_entry_safe(item, next, head, list) {
        if (index >= limit)
            break;
        if (index++ < itemId)
            continue;
        strnappend(resp->path, fmgrList->dirPath, HSVC_FMGR_MAX_PATH_LEN - 1);
        GetPathWithParent(resp->path, item);
        if (item->type != HSVC_FMGR_FILE_TYPE_MUSIC && item->type != HSVC_FMGR_FILE_TYPE_VIDEO)
            break;
        if (!item->isSubttScaned) {
            hlist_for_each_entry_safe (s, n, &fmgrList->subtts, list) {
                if (!IsFileNameMatched(s->name, item->name))
                    continue;
                hlist_del(&s->list);
                item->numSubtt++;
                hlist_add_tail(&s->list, &item->subtts);
            }
            FileItem *idx = NULL, *sub = NULL;
            hlist_for_each_entry_safe (s, n, &item->subtts, list) {
                FileExt ext = GetFileExtension(s->name);
                if (ext == IDX_EXT)
                    idx = s;
                else if (ext == SUB_EXT)
                    sub = s;
            }
            if (idx && sub) {
                hlist_del(&sub->list);
                item->numSubtt--;
                free(sub);
            }
            item->isSubttScaned = true;
        }
        resp->numSubtt = item->numSubtt;
        break;
    }
    pthread_mutex_unlock(&fmgrList->lock);

    return resp;
}

static HsvcFmgrGetSubttItemsResp *FmgrGetSubttItems(int32_t sessionId, HsvcFmgrGetSubttItemsReq *req)
{
    FmgrList *fmgrList = GetFmgrList(sessionId);
    if (fmgrList == NULL)
        return NULL;
    HsvcFmgrGetSubttItemsResp *resp = malloc(sizeof(*resp) + req->numSubtt * sizeof(HsvcFmgrItem));
    if (resp == NULL)
        return NULL;
    resp->num = 0;
    FileItem *item, *next;
    FileItem *s, *n;
    unsigned int index = 0;
    unsigned num = 0;
    unsigned int limit = fmgrList->total;
    pthread_mutex_lock(&fmgrList->lock);
    if (req->itemId >= limit) {
        pthread_mutex_unlock(&fmgrList->lock);
        return resp;
    }
    hlist_for_each_entry_safe(item, next, &fmgrList->items, list) {
        if (index >= limit)
            break;
        if (index++ < req->itemId)
            continue;
        hlist_for_each_entry_safe (s, n, &item->subtts, list) {
            resp->items[num].name[0] = '\0';
            strncat(resp->items[num].name, s->name, HSVC_FMGR_MAX_FILENAME_LEN - 1);
            num++;
        }
        break;
    }
    resp->num = num;
    pthread_mutex_unlock(&fmgrList->lock);
    return resp;
}

static HsvcFmgrGetSubttItemFullPathResp *FmgrGetSubttFullPath(int32_t sessionId, HsvcFmgrGetSubttItemFullPathReq *req)
{
    FmgrList *fmgrList = GetFmgrList(sessionId);
    if (fmgrList == NULL)
        return NULL;

    HsvcFmgrGetSubttItemFullPathResp *resp = malloc(sizeof(*resp));
    if (resp == NULL)
        return NULL;

    resp->path[0] = '\0';

    FileItem *item, *next;
    FileItem *s, *n;
    unsigned int index = 0;
    unsigned int subIndex = 0;
    unsigned int limit = fmgrList->total;
    pthread_mutex_lock(&fmgrList->lock);
    if (req->itemId >= limit) {
        pthread_mutex_unlock(&fmgrList->lock);
        free(resp);
        return NULL;
    }
    hlist_for_each_entry_safe(item, next, &fmgrList->items, list) {
        if (index >= limit)
            break;
        if (index++ < req->itemId)
            continue;
        subIndex = 0;
        hlist_for_each_entry_safe (s, n, &item->subtts, list) {
            if (subIndex++ < req->subttId)
                continue;
            strnappend(resp->path, fmgrList->dirPath, HSVC_FMGR_MAX_PATH_LEN - 1);
            GetPathWithParent(resp->path, s);
            pthread_mutex_unlock(&fmgrList->lock);
            return resp;
        }
        break;
    }
    pthread_mutex_unlock(&fmgrList->lock);

    free(resp);
    return NULL;
}

HsvcFmgrNewListResp *FmgrGetListInfo(int32_t sessionId)
{
    FmgrList *fmgrList = GetFmgrList(sessionId);
    if (fmgrList == NULL)
        return NULL;

    HsvcFmgrNewListResp *resp = malloc(sizeof(*resp));
    if (resp == NULL)
        return NULL;

    pthread_mutex_lock(&fmgrList->lock);
    resp->totalCount = fmgrList->total;
    resp->dirCount = fmgrList->dirCount;
    pthread_mutex_unlock(&fmgrList->lock);

    return resp;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
    int32_t sessionId = (int32_t)msg->msgValue;

    (void)service;
    switch (msg->msgId) {
    case HSVC_FMGR_MSG_OPEN_SESSION: {
        int ret = FmgrOpenSession(sessionId);
        Response response = { .data = (void *)ret, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_NEW_LIST: {
        HsvcFmgrNewListResp *resp = NULL;
        if (msg->data != NULL && msg->len != 0)
        resp = FmgrNewList(sessionId, (HsvcFmgrNewListReq *)msg->data);
        if (resp == NULL) {
            printf("WARNING: FMGR NEW_LIST rejected (path empty/no session), resp empty\n");
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_NEW_MEDIA_SNAPSHOT:
    case HSVC_FMGR_MSG_CLONE_MEDIA_SNAPSHOT: {
        HsvcFmgrNewListResp *resp = NULL;
        if (msg->msgId == HSVC_FMGR_MSG_NEW_MEDIA_SNAPSHOT && msg->data &&
            msg->len == sizeof(HsvcFmgrNewListReq))
            resp = FmgrNewMediaSnapshot(sessionId, msg->data);
        else if (msg->msgId == HSVC_FMGR_MSG_CLONE_MEDIA_SNAPSHOT && msg->data &&
            msg->len == sizeof(HsvcFmgrCloneMediaSnapshotReq))
            resp = FmgrCloneMediaSnapshot(sessionId, msg->data);
        Response response = { .data = resp, .len = resp ? sizeof(*resp) : 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_DELETE_LIST: {
        FmgrList *fmgrList = GetFmgrList(sessionId);
        if (fmgrList == NULL)
            break;
        FmgrCancelScan(fmgrList);
        pthread_mutex_lock(&fmgrList->lock);
        FmgrDeleteListItems(fmgrList, false);
        pthread_mutex_unlock(&fmgrList->lock);
        break;
    }

    case HSVC_FMGR_MSG_GET_ITEMS: {
        HsvcFmgrGetItemsResp *resp;
        resp = FmgrGetItems(sessionId, (HsvcFmgrGetItemsReq *)msg->data);
        if (resp == NULL) {
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) + resp->num * sizeof(HsvcFmgrItem) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_DIRECTORY_PATHS: {
        HsvcFmgrDirectoryPathsResp *resp = NULL;
        if (msg->data && msg->len == sizeof(HsvcFmgrGetItemsReq))
            resp = FmgrGetDirectoryPaths(sessionId, (HsvcFmgrGetItemsReq *)msg->data);
        Response response = { .data = resp,
            .len = resp ? sizeof(*resp) + resp->num * HSVC_FMGR_MAX_PATH_LEN : 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_ITEM_FULL_PATH: {
        HsvcFmgrGetItemFullPathResp *resp;
        resp = FmgrGetFullPath(sessionId, (unsigned int)msg->data);
        if (resp == NULL) {
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_SUBTT_ITEMS: {
        HsvcFmgrGetSubttItemsResp *resp;
        resp = FmgrGetSubttItems(sessionId, (HsvcFmgrGetSubttItemsReq *)msg->data);
        if (resp == NULL) {
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) + resp->num * sizeof(HsvcFmgrItem) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH: {
        HsvcFmgrGetSubttItemFullPathResp *resp;
        resp = FmgrGetSubttFullPath(sessionId, (HsvcFmgrGetSubttItemFullPathReq *)msg->data);
        if (resp == NULL) {
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_LISTINFO: {
        HsvcFmgrNewListResp *resp;
        resp = FmgrGetListInfo(sessionId);
        if (resp == NULL) {
            Response response = { .data = NULL, .len = 0 };
            SAMGR_SendResponse(msg, &response);
            break;
        }
        Response response = { .data = resp, .len = sizeof(*resp) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_FMGR_MSG_GET_STORAGE_COUNT: {
        HsvcFmgrStorageCountResp *resp = malloc(sizeof(*resp));
        if (resp == NULL)
            break;
        resp->usbCount = g_usbDeviceCount;
        resp->sdCount = g_sdDeviceCount;
        Response response = { .data = resp, .len = sizeof(*resp) };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    default: {
        Response response = { .data = (void *)-1, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }
    }

    return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
    TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
    (void)service;
    return config;
}

static Service g_fmgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
    SAMGR_GetInstance()->RegisterService(&g_fmgrService);
    hsvc_log(HSVC_LL_INFO, "Register FMGR Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static const char *FEATURE_GetName(Feature *feature)
{
    return HSVC_FMGR_SERVICE;
}

static void FEATURE_OnInitialize(Feature *feature, Service *parent, Identity identity)
{
    (void)feature;
    (void)parent;
    (void)identity;
}

static void FEATURE_OnStop(Feature *feature, Identity identity)
{
    (void)feature;
    (void)identity;
}

static BOOL FEATURE_OnMessage(Feature *feature, Request *request)
{
    return FALSE;
}

static Feature g_fmgrFeature = { FEATURE_GetName, FEATURE_OnInitialize, FEATURE_OnStop, FEATURE_OnMessage };

static void FInit(void)
{
    SAMGR_GetInstance()->RegisterFeature(HSVC_FMGR_SERVICE, &g_fmgrFeature);
}

SYSEX_FEATURE_INIT(FInit);
#endif

#if 0
#include <kernel/lib/console.h>
static int32_t g_sessionId;

typedef struct {
    bool active;
    int32_t sessionId;
    unsigned int nextId;
    unsigned int remaining;
    unsigned int batch;
} DumpItemsState;

static DumpItemsState g_dumpState;

static void DumpItemsScheduleNext(void);

static void DumpItemsResponse(const Request *request, const Response *response)
{
    (void)request;

    if (!g_dumpState.active)
        return;

    HsvcFmgrGetItemsResp *resp = (HsvcFmgrGetItemsResp *)response->data;
    if (resp == NULL) {
        printf("[DumpItems] response null, stop\n");
        g_dumpState.active = false;
        return;
    }

    unsigned int printed = resp->num;
    for (unsigned int i = 0; i < resp->num; i++) {
        printf("  %u : %s\n", g_dumpState.nextId + i, resp->items[i].name);
    }

    g_dumpState.nextId += printed;
    if (printed >= g_dumpState.remaining)
        g_dumpState.remaining = 0;
    else
        g_dumpState.remaining -= printed;

    if (g_dumpState.remaining == 0 || printed == 0) {
        g_dumpState.active = false;
        return;
    }

    DumpItemsScheduleNext();
}

static void DumpItemsScheduleNext(void)
{
    if (!g_dumpState.active)
        return;

    unsigned int reqNum = g_dumpState.remaining < g_dumpState.batch ? g_dumpState.remaining : g_dumpState.batch;
    if (reqNum == 0) {
        g_dumpState.active = false;
        return;
    }

    HsvcFmgrGetItemsReq *req = malloc(sizeof(*req));
    if (req == NULL) {
        printf("[DumpItems] alloc request failed\n");
        g_dumpState.active = false;
        return;
    }

    req->startId = g_dumpState.nextId;
    req->num = reqNum;

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_ITEMS,
        .len = sizeof(*req),
        .data = req,
        .msgValue = g_dumpState.sessionId
    };
    int result = SAMGR_SendRequest((const Identity *)&id, &request, DumpItemsResponse);
    if (result != EC_SUCCESS) {
        printf("[DumpItems] SendRequest err=%d\n", result);
        g_dumpState.active = false;
    }
}

static void DumpItems(int32_t sessionId, unsigned int startId, unsigned int count)
{
    if (count == 0)
        return;

    if (g_dumpState.active) {
        printf("[DumpItems] previous dump in progress, skip\n");
        return;
    }

    g_dumpState.active = true;
    g_dumpState.sessionId = sessionId;
    g_dumpState.nextId = startId;
    g_dumpState.remaining = count;
    g_dumpState.batch = 128;

    DumpItemsScheduleNext();
}

static void FmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
    HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
    (void)consumer;
    (void)topic;

    switch (notify->notifyType) {
    case HSVC_FMGR_NOTIFY_USB_MOUNT:
        printf("[Notify usb mount at %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
        printf("[Notify usb unmount from %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL:
        printf("[Notify usb mount fail at %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL:
        printf("[Notify usb unmount fail from %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_SD_MOUNT:
        printf("[Notify sd mount at %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
        printf("[Notify sd unmount from %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL:
        printf("[Notify sd mount fail at %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL:
        printf("[Notify sd unmount fail from %s]\r\n", notify->mountPoint);
        break;
    case HSVC_FMGR_NOTIFY_LIST_UPDATED:
        printf("[Notify list updated] session=%d delta=%u total=%u dirs=%u\r\n",
            notify->sessionId, notify->newCount, notify->totalCount, notify->dirCount);
        if (notify->totalCount > 0) {
            printf("[Notify list updated] dump 0..%u\n", notify->totalCount - 1);
            DumpItems(notify->sessionId, 0, notify->totalCount);
        }
        break;
    case HSVC_FMGR_NOTIFY_SCAN_FINISHED:
        printf("[Notify scan finished] session=%d total=%u dirs=%u\r\n",
            notify->sessionId, notify->totalCount, notify->dirCount);
        if (notify->totalCount > 0) {
            printf("[Notify scan finished] dump 0..%u\n", notify->totalCount - 1);
            DumpItems(notify->sessionId, 0, notify->totalCount);
        }
        break;
    case HSVC_FMGR_NOTIFY_SCAN_CANCELLED:
        printf("[Notify scan cancelled] session=%d\r\n", notify->sessionId);
        break;
    default:
        break;
    }
}

static int TestNotify(int argc, char *argv[])
{
    Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
    Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = FmgrNotifyCallback };
    SAMGR_SubscribeTopic(&topic, &c1);
    return 0;
}

static void OpenSessionRequestReceived(const Request *request, const Response *response)
{
    int ret = (int)response->data;
    if (ret < 0) {
        printf("[OpenSession Request Received] request process failed ret = %d\r\n", ret);
    } else {
        printf("[OpenSession Request Received] request process success\r\n");
    }
}

static int TestOpenSession(int argc, char *argv[])
{
    g_sessionId = SAMGR_CreateSession("browser");
    Request request = {
        .msgId = HSVC_FMGR_MSG_OPEN_SESSION,
        .len = 0,
        .data = NULL,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, OpenSessionRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[OpenSession SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static int TestCloseSession(int argc, char *argv[])
{
    SAMGR_CloseSession(g_sessionId);
    return 0;
}

static void NewListRequestReceived(const Request *request, const Response *response)
{
    HsvcFmgrNewListResp *resp = (HsvcFmgrNewListResp *)response->data;
    if (resp == NULL) {
        printf("[NewList Request Received] total count is %d\r\n", 0);
    } else {
        printf("[NewList Request Received] total count is %d\r\n", resp->totalCount);
    }
}

static int TestNewList(int argc, char *argv[])
{
    HsvcFmgrNewListReq *req = malloc(sizeof(*req));
    memset(req, 0, sizeof(*req));
    req->typeFilter = HSVC_FMGR_FILE_TYPE_ALL;
    snprintf(req->path, sizeof(req->path), "%s", argv[1]);
    if (argc >= 3)
        req->isRecursiveScan = atoi(argv[2]);
    if (argc >= 4)
        req->stopCount = atoi(argv[3]);
    if (argc >= 5)
        req->flushThreshold = atoi(argv[4]);

    Request request = {
        .msgId = HSVC_FMGR_MSG_NEW_LIST,
        .len = sizeof(*req),
        .data = req,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, NewListRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[NewList SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static void GetItemsRequestReceived(const Request *request, const Response *response)
{
    HsvcFmgrGetItemsResp *resp = (HsvcFmgrGetItemsResp *)response->data;
    HsvcFmgrGetItemsReq *req = (HsvcFmgrGetItemsReq *)request->data;
    if (resp == NULL) {
        printf("[GetItems Request Received] failed\r\n");
        return;
    }
    printf("[GetItems Request Received] got %d items\r\n", resp->num);
    for (unsigned i = 0; i < resp->num; i++) {
        printf("(%d) %s (%s)\r\n", req->startId + i, resp->items[i].name, resp->items[i].type == HSVC_FMGR_FILE_TYPE_DIR ? "dir" : "file");
    }
}

static int TestGetItems(int argc, char *argv[])
{
    HsvcFmgrGetItemsReq *req = malloc(sizeof(*req));

    req->startId = atoi(argv[1]);
    req->num = atoi(argv[2]);

    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_ITEMS,
        .len = sizeof(*req),
        .data = req,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, GetItemsRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[GetItems SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static void GetSubttsRequestReceived(const Request *request, const Response *response)
{
    HsvcFmgrGetSubttItemsResp *resp = (HsvcFmgrGetSubttItemsResp *)response->data;
    if (resp == NULL) {
        printf("[GetSubttItems Request Received] failed\r\n");
        return;
    }
    printf("[GetSubttItems Request Received] success:\r\n");
    for (unsigned i = 0; i < resp->num; i++)
        printf("%s\r\n", resp->items[i].name);
}

static int TestGetSubtts(int argc, char *argv[])
{
    HsvcFmgrGetSubttItemsReq *req = malloc(sizeof(*req));
    req->itemId = atoi(argv[1]);
    req->startSubttId = atoi(argv[2]);
    req->numSubtt = atoi(argv[3]);

    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH,
        .len = sizeof(*req),
        .data = (void *)req,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, GetSubttsRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[GetItems SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static void GetItempathRequestReceived(const Request *request, const Response *response)
{
    HsvcFmgrGetItemFullPathResp *resp = (HsvcFmgrGetItemFullPathResp *)response->data;
    if (resp == NULL) {
        printf("[GetItemPath Request Received] failed\r\n");
        return;
    }
    printf("[GetItemPath Request Received] get %d subtts, fullpath: %s\r\n", resp->numSubtt, resp->path);
}

static int TestGetItempath(int argc, char *argv[])
{
    int itemId = atoi(argv[1]);

    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_ITEM_FULL_PATH,
        .len = 0,
        .data = (void *)itemId,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, GetItempathRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[GetItems SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static void GetSubttpathRequestReceived(const Request *request, const Response *response)
{
    HsvcFmgrGetSubttItemFullPathResp *resp = (HsvcFmgrGetSubttItemFullPathResp *)response->data;
    if (resp == NULL) {
        printf("[GetSubttPath Request Received] failed\r\n");
        return;
    }
    printf("[GetSubttPath Request Received] fullpath: %s\r\n", resp->path);
}

static int TestGetSubttpath(int argc, char *argv[])
{
    HsvcFmgrGetSubttItemFullPathReq *req = malloc(sizeof(*req));
    req->itemId = atoi(argv[1]);
    req->subttId = atoi(argv[2]);

    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH,
        .len = sizeof(*req),
        .data = (void *)req,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, GetSubttpathRequestReceived);
    if (result != EC_SUCCESS) {
        printf("[GetItems SendRequest errCode = %d]\r\n", result);
    }

    return 0;
}

static void GetListInfoReceived(const Request *request, const Response *response)
{
    HsvcFmgrNewListResp *resp = (HsvcFmgrNewListResp *)response->data;
    if (resp == NULL) {
        printf("[GetListInfo Request Received] failed\r\n");
        return;
    }
    printf("[GetListInfo Request Received] total=%u dirs=%u\r\n", resp->totalCount, resp->dirCount);
}

static int TestListInfo(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    Request request = {
        .msgId = HSVC_FMGR_MSG_GET_LISTINFO,
        .len = 0,
        .data = NULL,
        .msgValue = g_sessionId
    };

    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
    int result = SAMGR_SendRequest((const Identity*)&id, &request, GetListInfoReceived);
    if (result != EC_SUCCESS) {
        printf("[GetListInfo SendRequest errCode = %d]\r\n", result);
    }
    return 0;
}

CONSOLE_CMD(fmgr, NULL, NULL, CONSOLE_CMD_MODE_SELF, "fmgr entry")
CONSOLE_CMD(notify, "fmgr", TestNotify, CONSOLE_CMD_MODE_SELF, "setup notify listening")
CONSOLE_CMD(opensession, "fmgr", TestOpenSession, CONSOLE_CMD_MODE_SELF, "open session test")
CONSOLE_CMD(closesession, "fmgr", TestCloseSession, CONSOLE_CMD_MODE_SELF, "close session test")
CONSOLE_CMD(newlist, "fmgr", TestNewList, CONSOLE_CMD_MODE_SELF, "new filelist test (path [recursive] [stopCount] [flushThreshold])")
CONSOLE_CMD(getitems, "fmgr", TestGetItems, CONSOLE_CMD_MODE_SELF, "get items test")
CONSOLE_CMD(getsubtts, "fmgr", TestGetSubtts, CONSOLE_CMD_MODE_SELF, "get subtitle items test")
CONSOLE_CMD(getitempath, "fmgr", TestGetItempath, CONSOLE_CMD_MODE_SELF, "get item fullpath test")
CONSOLE_CMD(getsubttpath, "fmgr", TestGetSubttpath, CONSOLE_CMD_MODE_SELF, "get subtitle fullpath test")
CONSOLE_CMD(listinfo, "fmgr", TestListInfo, CONSOLE_CMD_MODE_SELF, "get current list info")
#endif
