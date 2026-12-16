#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_fmgr_api.hpp"

namespace HSVC
{

FmgrApi::FmgrApi(unsigned int typeFilter, unsigned char isRecursiveScan, unsigned int stopCount, unsigned int flushThreshold)
    : mTypeFilter { typeFilter }
    , mIsRecursiveScan { isRecursiveScan }
    , mStopCount { stopCount }
    , mFlushThreshold { flushThreshold }
{
    mIdentity = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);
}

int FmgrApi::OpenSession(uint32 sessionId)
{
    mSessionId = sessionId;
    return SimpleRequest(HSVC_FMGR_MSG_OPEN_SESSION);
}

struct NewlistCallbackResult : CallbackResult
{
    unsigned int &dirCount;
    unsigned int &totalCount;
    NewlistCallbackResult(unsigned int &dirCount, unsigned int &totalCount, int ret = -1)
        : dirCount(dirCount)
        , totalCount(totalCount)
        , CallbackResult(ret) {}
};

static void NewlistCallback(const Request *request, const Response *response)
{
    auto r = static_cast<NewlistCallbackResult *>((void *)request->opaque);
    HsvcFmgrNewListResp *resp = (HsvcFmgrNewListResp *)response->data;
    if (!resp)
        return;
    r->ret = 0;
    r->totalCount = resp->totalCount;
    r->dirCount = resp->dirCount;
}

int FmgrApi::NewFileList(const char *path, unsigned int &dirCount, unsigned int &totalCount)
{
    HsvcFmgrNewListReq *req = (HsvcFmgrNewListReq *)::malloc(sizeof(*req));
    if (!req)
        return -ENOMEM;
    memset(req, 0, sizeof(*req));
    strcat(req->path, path);
    printf("[new filelist from %s]\r\n", req->path);
    req->isRecursiveScan = mIsRecursiveScan;
    req->typeFilter = mTypeFilter;
    req->stopCount = mStopCount;
    req->flushThreshold = mFlushThreshold;

    NewlistCallbackResult result(dirCount, totalCount);
    Handler handler = NewlistCallback;
    return SimpleRequest(HSVC_FMGR_MSG_NEW_LIST, handler, result, req, sizeof(*req));
}

int FmgrApi::NewMediaSnapshot(const char *path, unsigned int &dirCount, unsigned int &totalCount)
{
    if (!path || !path[0] || strlen(path) >= HSVC_FMGR_MAX_PATH_LEN) return -EINVAL;
    auto *req = static_cast<HsvcFmgrNewListReq *>(::calloc(1, sizeof(HsvcFmgrNewListReq)));
    if (!req) return -ENOMEM;
    strcpy(req->path, path);
    req->typeFilter = HSVC_FMGR_MEDIA_TYPES;
    req->isRecursiveScan = 1;
    req->stopCount = 0xFFFFFFFFu;
    req->flushThreshold = 0x7FFFFFFFu;
    NewlistCallbackResult result(dirCount, totalCount, -EIO);
    int ret = SimpleRequest(HSVC_FMGR_MSG_NEW_MEDIA_SNAPSHOT, NewlistCallback,
        result, req, sizeof(*req));
    if (ret == 0) SetParams(HSVC_FMGR_MEDIA_TYPES, 1, 0xFFFFFFFFu, 0x7FFFFFFFu);
    return ret;
}
int FmgrApi::CloneMediaSnapshot(int32_t sourceSessionId, unsigned int typeFilter,
    unsigned int &dirCount, unsigned int &totalCount)
{
    if (sourceSessionId <= 0 || sourceSessionId == (int32_t)mSessionId ||
        (typeFilter != HSVC_FMGR_FILE_TYPE_MUSIC && typeFilter != HSVC_FMGR_FILE_TYPE_VIDEO &&
         typeFilter != HSVC_FMGR_FILE_TYPE_PHOTO)) return -EINVAL;
    auto *req = static_cast<HsvcFmgrCloneMediaSnapshotReq *>(::malloc(sizeof(HsvcFmgrCloneMediaSnapshotReq)));
    if (!req) return -ENOMEM;
    req->sourceSessionId = sourceSessionId;
    req->typeFilter = typeFilter;
    NewlistCallbackResult result(dirCount, totalCount, -EIO);
    int ret = SimpleRequest(HSVC_FMGR_MSG_CLONE_MEDIA_SNAPSHOT, NewlistCallback,
        result, req, sizeof(*req));
    if (ret == 0) SetParams(typeFilter, 1, 0xFFFFFFFFu, 0);
    return ret;
}
void FmgrApi::SetParams(unsigned int typeFilter, unsigned char isRecursiveScan, unsigned int stopCount, unsigned int flushThreshold)
{
    mTypeFilter = typeFilter;
    mIsRecursiveScan = isRecursiveScan;
    mStopCount = stopCount;
    mFlushThreshold = flushThreshold;
}

void FmgrApi::GetParams(unsigned int &typeFilter, unsigned char &isRecursiveScan, unsigned int &stopCount, unsigned int &flushThreshold) const
{
    typeFilter = this->mTypeFilter;
    isRecursiveScan = this->mIsRecursiveScan;
    stopCount = this->mStopCount;
    flushThreshold = this->mFlushThreshold;
}

void FmgrApi::SetFlushThreshold(unsigned int flushThreshold)
{
    mFlushThreshold = flushThreshold;
}

void FmgrApi::DeleteList(void)
{
    SimpleRequest(HSVC_FMGR_MSG_DELETE_LIST);
}

struct GetItemsCallbackResult : CallbackResult
{
    std::vector<HsvcFmgrItem> &items;
    GetItemsCallbackResult(std::vector<HsvcFmgrItem> &items, int ret = -1)
        : items(items)
        , CallbackResult(ret) {}
};

int FmgrApi::GetItems(unsigned int startId, unsigned int num, std::vector<HsvcFmgrItem> &items)
{
    HsvcFmgrGetItemsReq *req = (HsvcFmgrGetItemsReq *)::malloc(sizeof(*req));
    if (!req)
        return -ENOMEM;
    req->startId = startId;
    req->num = num;

    GetItemsCallbackResult result(items);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetItemsCallbackResult *>((void *)request->opaque);
        HsvcFmgrGetItemsResp *resp = (HsvcFmgrGetItemsResp *)response->data;
        if (!resp) {
            r->ret = 0;
            return;
        }
        r->ret = resp->num;
        r->items.resize(resp->num);
        for (auto i = 0; i < resp->num; i++)
            r->items[i] = resp->items[i];
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_ITEMS, handler, result, req, sizeof(*req));
}
int FmgrApi::GetDirectoryPaths(unsigned int startId, unsigned int num, std::vector<std::string> &paths)
{
    paths.clear();
    if (!num || num > HSVC_FMGR_DIRECTORY_BATCH_MAX) return -EINVAL;
    auto *req = static_cast<HsvcFmgrGetItemsReq *>(::malloc(sizeof(HsvcFmgrGetItemsReq)));
    if (!req) return -ENOMEM;
    req->startId = startId;
    req->num = num;
    struct Result : CallbackResult {
        std::vector<std::string> &paths;
        Result(std::vector<std::string> &p) : CallbackResult(-EIO), paths(p) {}
    } result(paths);
    Handler handler = [](const Request *request, const Response *response) {
        auto *r = static_cast<Result *>((void *)request->opaque);
        auto *resp = static_cast<HsvcFmgrDirectoryPathsResp *>(response->data);
        if (!resp || response->len < sizeof(*resp) ||
            resp->num > HSVC_FMGR_DIRECTORY_BATCH_MAX ||
            response->len != sizeof(*resp) + resp->num * HSVC_FMGR_MAX_PATH_LEN) return;
        for (unsigned i = 0; i < resp->num; ++i) {
            if (!memchr(resp->paths[i], 0, HSVC_FMGR_MAX_PATH_LEN)) { r->paths.clear(); return; }
            r->paths.emplace_back(resp->paths[i]);
        }
        r->ret = (int)resp->num;
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_DIRECTORY_PATHS, handler, result, req, sizeof(*req));
}

struct GetItemFullPathCallbackResult : CallbackResult
{
    unsigned int &numSubtt;
    char *fullPath;
    GetItemFullPathCallbackResult(unsigned int &numSubtt, char *fullPath, int ret = -1)
        : numSubtt(numSubtt)
        , fullPath(fullPath)
        , CallbackResult(ret) {}
};

int FmgrApi::GetItemFullPath(unsigned int itemId, unsigned int &numSubtt, char *fullPath)
{
    GetItemFullPathCallbackResult result(numSubtt, fullPath);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetItemFullPathCallbackResult *>((void *)request->opaque);
        HsvcFmgrGetItemFullPathResp *resp = (HsvcFmgrGetItemFullPathResp *)response->data;
        if (resp == NULL)
            return;
        r->ret = 0;
        r->numSubtt = resp->numSubtt;
        r->fullPath[0] = '\0';
        strcat(r->fullPath, resp->path);
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_ITEM_FULL_PATH, handler, result, (void *)itemId);
}

struct GetSubttItemsCallbackResult : CallbackResult
{
    std::vector<HsvcFmgrItem> &items;
    GetSubttItemsCallbackResult(std::vector<HsvcFmgrItem> &items, int ret = -1)
        : items(items)
        , CallbackResult(ret) {}
};

int FmgrApi::GetSubttItems(unsigned int itemId, unsigned int startSubttId, unsigned int numSubtt, std::vector<HsvcFmgrItem> &items)
{
    HsvcFmgrGetSubttItemsReq *req = (HsvcFmgrGetSubttItemsReq *)::malloc(sizeof(*req));
    if (!req)
        return -ENOMEM;
    req->itemId = itemId;
    req->startSubttId = startSubttId;
    req->numSubtt = numSubtt;

    GetSubttItemsCallbackResult result(items);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetSubttItemsCallbackResult *>((void *)request->opaque);
        HsvcFmgrGetSubttItemsResp *resp = (HsvcFmgrGetSubttItemsResp *)response->data;
        HsvcFmgrGetSubttItemsReq *req = (HsvcFmgrGetSubttItemsReq *)request->data;
        if (resp == NULL) {
            r->ret = 0;
            return;
        }
        r->ret = resp->num;
        r->items.resize(resp->num);
        for (auto i = 0; i < resp->num; i++)
            r->items[i] = resp->items[i];
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_SUBTT_ITEMS, handler, result, req, sizeof(*req));
}

struct GetSubttItemFullPathCallbackResult : CallbackResult
{
    char *fullPath;
    GetSubttItemFullPathCallbackResult(char *fullPath, int ret = -1)
        : fullPath(fullPath)
        , CallbackResult(ret) {}
};

int FmgrApi::GetSubttItemFullPath(unsigned int itemId, unsigned int subttId, char *fullPath)
{
    HsvcFmgrGetSubttItemFullPathReq *req = (HsvcFmgrGetSubttItemFullPathReq *)::malloc(sizeof(*req));
    if (!req)
        return -ENOMEM;
    req->itemId = itemId;
    req->subttId = subttId;
    GetSubttItemFullPathCallbackResult result(fullPath);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetSubttItemFullPathCallbackResult *>((void *)request->opaque);
        HsvcFmgrGetSubttItemFullPathResp *resp = (HsvcFmgrGetSubttItemFullPathResp *)response->data;
        if (!resp)
            return;
        r->ret = 0;
        r->fullPath[0] = '\0';
        strcat(r->fullPath, resp->path);
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH, handler, result, req, sizeof(*req));
}

int FmgrApi::GetListInfo(unsigned int &dirCount, unsigned int &totalCount)
{
    NewlistCallbackResult result(dirCount, totalCount);
    Handler handler = NewlistCallback;
    return SimpleRequest(HSVC_FMGR_MSG_GET_LISTINFO, handler, result);
}

struct GetStorageCountCallbackResult : CallbackResult
{
    unsigned int &usbCount;
    unsigned int &sdCount;
    GetStorageCountCallbackResult(unsigned int &usbCount, unsigned int &sdCount, int ret = -1)
        : usbCount(usbCount)
        , sdCount(sdCount)
        , CallbackResult(ret) {}
};

int FmgrApi::GetStorageCount(unsigned int &usbCount, unsigned int &sdCount)
{
    GetStorageCountCallbackResult result(usbCount, sdCount);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetStorageCountCallbackResult *>((void *)request->opaque);
        HsvcFmgrStorageCountResp *resp = (HsvcFmgrStorageCountResp *)response->data;
        if (!resp)
            return;
        r->ret = 0;
        r->usbCount = resp->usbCount;
        r->sdCount = resp->sdCount;
    };
    return SimpleRequest(HSVC_FMGR_MSG_GET_STORAGE_COUNT, handler, result);
}

}
