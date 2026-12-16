# HSVC File Manager (FMGR) 使用指南

本文档介绍 `HSVC` 文件管理服务（FileMgr）的使用方式，包括 C 接口与 C++ API 的调用流程以及典型示例，帮助在客户端获取媒体文件列表、路径与字幕等信息，并介绍增量扫描能力和通知机制的处理策略。

## 1. 功能概述

`FileMgr/fmgr.c` 实现了一个基于 SAMGR 的后台服务 `HSVC_FMGR_SERVICE`，依托会话（session）保存扫描结果并支持多客户端并发。主要能力包括：

- 扫描指定目录，按文件类型（视频/音乐/照片/文本/电子书/字幕/目录/其他）过滤并排序；
- 支持递归遍历、结果条数上限控制（`stopCount`）、增量刷新阈值控制（`flushThreshold`）；
- 提供分页获取目录条目、计算哈希、生成全路径；
- 自动关联字幕文件（`*.idx`/`*.sub` 等）；
- 发布 USB/SD 设备挂载通知及扫描进度通知（`TOPIC_HSVC_FMGR_NOTIFY`）。

## 2. 运行前提

- 需在构建配置中启用 `HSVC_FMGR`；
- 若需要字幕识别，请在配置中定义 `CONFIG_HSVC_FMGR_SUBTT_EXT`；
- 服务依赖 `SAMGR` 运行环境以及 `hudi`/`sys-blocking-notify` 提供的存储事件。

## 3. C 接口

头文件：`include/hsvc_fmgr.h`

### 3.1 数据结构

- `HsvcFmgrNewListReq`：请求扫描，包含 `typeFilter`、`stopCount`、`flushThreshold`、`isRecursiveScan` 和根目录 `path`。`flushThreshold` 为 0 表示禁用增量通知，>0 则按批量阈值推送 `LIST_UPDATED`。
- `HsvcFmgrNewListResp`：返回当前列表统计值 `totalCount`、`dirCount`。
- `HsvcFmgrItem`：单个文件/目录条目，含 `type`、`hash`、`name`。
- `HsvcFmgrGetItemsReq/Resp`：分页获取条目。
- `HsvcFmgrGetItemFullPathResp`：返回条目完整路径及字幕数量。
- `HsvcFmgrGetSubttItemsReq/Resp`：获取字幕条目列表。
- `HsvcFmgrGetSubttItemFullPathReq/Resp`：获取字幕完整路径。

### 3.2 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_FMGR_MSG_OPEN_SESSION` | 打开会话，内部创建上下文 |
| `HSVC_FMGR_MSG_NEW_LIST` | 扫描目录并构建列表（支持异步增量通知） |
| `HSVC_FMGR_MSG_DELETE_LIST` | 清理当前列表缓存 |
| `HSVC_FMGR_MSG_GET_ITEMS` | 分页获取条目 |
| `HSVC_FMGR_MSG_GET_ITEM_FULL_PATH` | 获取条目完整路径及字幕数量 |
| `HSVC_FMGR_MSG_GET_SUBTT_ITEMS` | 获取字幕条目 |
| `HSVC_FMGR_MSG_GET_SUBTT_ITEM_FULL_PATH` | 获取字幕完整路径 |
| `HSVC_FMGR_MSG_GET_LISTINFO` | 查询列表统计信息 |

### 3.3 C 端调用流程示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_fmgr.h>

static void NewListCallback(const Request *request, const Response *response)
{
    const HsvcFmgrNewListResp *resp = (const HsvcFmgrNewListResp *)response->data;
    if (resp != NULL) {
        printf("total=%u dirs=%u\n", resp->totalCount, resp->dirCount);
    }
}

int main(void)
{
    int32_t sessionId = SAMGR_CreateSession("fmgr_client");
    Identity id = SAMGR_GetIdentity(HSVC_FMGR_SERVICE, NULL);

    Request openReq = {
        .msgId = HSVC_FMGR_MSG_OPEN_SESSION,
        .msgValue = sessionId,
    };
    SAMGR_SendRequestSync(&id, &openReq, NULL);

    HsvcFmgrNewListReq req = {
        .typeFilter = HSVC_FMGR_FILE_TYPE_VIDEO | HSVC_FMGR_FILE_TYPE_DIR,
        .stopCount = 0,            // 0 表示使用 CONFIG_HSVC_FMGR_MAX_FILES
        .flushThreshold = 128,     // 每发现 128 个可见条目刷新一次；置 0 可关闭增量通知
        .isRecursiveScan = 0,
    };
    snprintf(req.path, sizeof(req.path), "/media/usb0");

    Request listReq = {
        .msgId = HSVC_FMGR_MSG_NEW_LIST,
        .msgValue = sessionId,
        .data = &req,
        .len = sizeof(req),
    };
    SAMGR_SendRequestSync(&id, &listReq, NewListCallback);

    SAMGR_CloseSession(sessionId);
    return 0;
}
```

对于分页获取、路径查询和字幕相关接口，可构造对应的 `Request` 并在回调中解析 `response->data`。

## 4. C++ API（`HSVC::FmgrApi`）

头文件：`api/include/hsvc_fmgr_api.hpp`  
实现：`api/hsvc_fmgr_api.cpp`

### 4.1 常用方法

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 使用已有会话 ID 注册服务端上下文 |
| `void SetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold)` | 无返回 | 调整扫描参数及增量刷新阈值 |
| `void SetFlushThreshold(unsigned int flushThreshold)` | 无返回 | 单独更新增量刷新阈值 |
| `int NewFileList(const char *path, unsigned int &dirCount, unsigned int &totalCount)` | `0` 成功 | 扫描目录，尊重当前参数配置；若设置了 `flushThreshold` 将异步推送增量通知 |
| `void DeleteList()` | 无返回 | 清空当前列表缓存 |
| `int GetItems(unsigned int startId, unsigned int num, std::vector<HsvcFmgrItem> &items)` | 获取数量 | 分页拉取条目 |
| `int GetItemFullPath(unsigned int itemId, unsigned int &numSubtt, char *fullPath)` | `0` 成功 | 获取条目完整路径与字幕数 |
| `int GetSubttItems(unsigned int itemId, unsigned int startSubttId, unsigned int numSubtt, std::vector<HsvcFmgrItem> &items)` | 获取数量 | 获取字幕条目列表 |
| `int GetSubttItemFullPath(unsigned int itemId, unsigned int subttId, char *fullPath)` | `0` 成功 | 获取字幕全路径 |
| `int GetListInfo(unsigned int &dirCount, unsigned int &totalCount)` | `0` 成功 | 查询当前列表统计 |

### 4.2 参数说明

- 构造函数 / `SetParams(typeFilter, isRecursiveScan, stopCount, flushThreshold)`  
  - `typeFilter`：`HSVC_FMGR_FILE_TYPE_*` 的按位组合，决定需要纳入列表的文件类型。  
  - `isRecursiveScan`：是否递归遍历子目录；`0` 仅扫描当前目录，`1` 会递归并在内部对结果排序。  
  - `stopCount`：扫描到该数量即停止；设为 `0` 时沿用编译期 `CONFIG_HSVC_FMGR_MAX_FILES` 上限。  
  - `flushThreshold`：增量刷新阈值。`0` 表示同步扫描（完成后一次性返回）；大于 0 则在扫描过程中每累积到该阈值的可见条目时触发 `LIST_UPDATED` 通知并刷新排序结果。
- `OpenSession(uint32 sessionId)`：使用 `SAMGR_CreateSession()` 创建的会话 ID；同一 session 多次调用会复用已有上下文。
- `NewFileList(const char *path, unsigned int &dirCount, unsigned int &totalCount)`：  
  - `path` 为要扫描的根目录；需确保路径以 `/` 开头并已挂载。  
  - `dirCount` / `totalCount` 为输出参数，调用成功后分别返回目录数量和条目总数。
  - 每次调用都会清空之前的扫描结果并重新构建缓存。
- `DeleteList()`：清除当前 session 内的缓存，通常在重新扫描前调用。
- `GetItems(unsigned int startId, unsigned int num, std::vector<HsvcFmgrItem> &items)`：  
  - `startId` 为 0 基索引，对应 `NewFileList` 生成的排序列表。  
  - `num` 指定最多获取的条目数；返回值为实际获取数量。  
  - `items` 作为输出容器，函数内部会 `resize` 到返回数量。
- `GetItemFullPath(unsigned int itemId, unsigned int &numSubtt, char *fullPath)`：  
  - `itemId` 为 0 基索引。  
  - `numSubtt` 输出字幕数量。  
  - `fullPath` 需指向至少 `HSVC_FMGR_MAX_PATH_LEN` 字节的缓冲区，结果以 C 字符串形式写入。
- `GetSubttItems(unsigned int itemId, unsigned int startSubttId, unsigned int numSubtt, std::vector<HsvcFmgrItem> &items)`：  
  - `itemId` 定位主文件；`startSubttId` 指定字幕起始索引；`numSubtt` 为请求的字幕个数上限。  
  - `items` 为输出容器，返回值为实际字幕数量。
- `GetSubttItemFullPath(unsigned int itemId, unsigned int subttId, char *fullPath)`：  
  - `subttId` 为字幕 0 基索引。  
  - `fullPath` 缓冲区大小要求同上，返回字幕文件完整路径。
- `GetListInfo(unsigned int &dirCount, unsigned int &totalCount)`：在无需重新扫描的情况下查询当前列表统计信息。

### 4.3 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_fmgr_api.hpp>

using namespace HSVC;

void DemoFmgr()
{
    uint32_t sessionId = SAMGR_CreateSession("fmgr_client");
    FmgrApi fmgr(HSVC_FMGR_FILE_TYPE_ALL, 0, 0, 200); // flushThreshold=200

    if (fmgr.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    unsigned int dirCount = 0;
    unsigned int totalCount = 0;
    if (fmgr.NewFileList("/media/usb0", dirCount, totalCount) == 0) {
        printf("total=%u dir=%u\n", totalCount, dirCount); // 异步模式下首次调用可能为 0
    }

    std::vector<HsvcFmgrItem> items;
    int got = fmgr.GetItems(0, 10, items);
    for (int i = 0; i < got; i++) {
        printf("item[%d]: name=%s type=0x%x hash=%u\n",
            i, items[i].name, items[i].type, items[i].hash);
    }

    unsigned int subttCount = 0;
    char fullPath[HSVC_FMGR_MAX_PATH_LEN] = {0};
    if (fmgr.GetItemFullPath(0, subttCount, fullPath) == 0) {
        printf("full path=%s subtt=%u\n", fullPath, subttCount);
    }

    fmgr.DeleteList();
    SAMGR_CloseSession(sessionId);
}
```

### 4.4 调整参数

- `FmgrApi` 构造函数或 `SetParams()` 可设置：
  - `typeFilter`：支持多种文件类型组合，例如只扫描视频和字幕；
  - `isRecursiveScan`：`1` 表示递归遍历所有子目录；
  - `stopCount`：扫描结果上限，0 表示使用编译期配置 `CONFIG_HSVC_FMGR_MAX_FILES`；
  - `flushThreshold`：增量刷新阈值，常用于配合 UI 实现“边扫描边显示”。同时也可以通过 `SetFlushThreshold()` 在不改变其他参数的情况下单独调节。

## 5. 通知机制

服务在初始化时注册 `StorageNotification` 回调，处理 `USB_MSC_NOTIFY_*` 事件并通过 `SAMGR_Publish` 推送 `HsvcFmgrNotifyTopic`。在启用增量扫描时，服务还会对同一主题发布 `LIST_UPDATED`、`SCAN_FINISHED`、`SCAN_CANCELLED` 三类通知。客户端可订阅 `TOPIC_HSVC_FMGR_NOTIFY` 获取设备状态与扫描进度，通知数据结构中：

- `notifyType`：见下表；
- `mountPoint`：事件对应的挂载点路径（如 `/media/usb0`）；
- `sessionId`：触发扫描的会话 ID，便于区分不同客户端；
- `newCount`：本次增量新增的可见条目数量（仅对 `LIST_UPDATED` 有意义）；
- `totalCount/dirCount`：当前列表的全量条目与目录数量统计。

| 通知类型 | 触发条件 | 建议处理 |
| --- | --- | --- |
| `HSVC_FMGR_NOTIFY_USB_MOUNT` | USB 设备成功挂载 | 调用 `NewFileList()` 扫描新设备 |
| `HSVC_FMGR_NOTIFY_USB_UNMOUNT` | USB 设备开始卸载流程 | 停止使用对应挂载点，等待后续结果 |
| `HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL` | USB 设备挂载失败 | 提示用户检查设备或重新插拔 |
| `HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL` | USB 设备卸载失败 | 记录日志，必要时提醒用户稍后重试 |
| `HSVC_FMGR_NOTIFY_USB_UNMOUNT_SUCCESS` | USB 设备卸载完成 | 清理本地缓存、更新 UI |
| `HSVC_FMGR_NOTIFY_SD_MOUNT` | SD 卡成功挂载 | 同 USB，触发目录刷新 |
| `HSVC_FMGR_NOTIFY_SD_UNMOUNT` | SD 卡进入卸载流程 | 停止访问卡内文件 |
| `HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL` | SD 卡挂载失败 | 提示用户检查卡状态 |
| `HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL` | SD 卡卸载失败 | 记录异常，视情况提示用户 |
| `HSVC_FMGR_NOTIFY_SD_UNMOUNT_SUCCESS` | SD 卡卸载完成 | 清理相关缓存或播放列表 |
| `HSVC_FMGR_NOTIFY_LIST_UPDATED` | 启用增量扫描时，累计新增条目达到 `flushThreshold` 或目录扫描结束 | 读取 `newCount`、`totalCount` 并调用 `GetItems()` 拉取最新区段；UI 可逐步刷新 |
| `HSVC_FMGR_NOTIFY_SCAN_FINISHED` | 扫描线程完成（包括最后一次 flush） | 执行扫尾逻辑或提示“扫描完成”，通常配合 `GetListInfo()` 更新统计 |
| `HSVC_FMGR_NOTIFY_SCAN_CANCELLED` | 调用 `DeleteList()`/`NewFileList()` 或发生取消动作导致扫描中止 | 停止后续请求，并视需要清空 UI |

示例（订阅回调）：

```c
static void FmgrNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    const HsvcFmgrNotifyTopic *notify = (const HsvcFmgrNotifyTopic *)req->data;
    printf("FMGR notify %d at %s\n", notify->notifyType, notify->mountPoint);
}

void SubscribeFmgrNotify(void)
{
    Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
    Consumer c = { .identity = INVALID_IDENTITY, .Notify = FmgrNotify };
    SAMGR_SubscribeTopic(&topic, &c);
}
```

## 6. 调试建议

- 启用编译选项 `CONFIG_LIB_CONSOLE` 后，可参考 `fmgr.c` 中的 `CONSOLE_CMD` 测试命令（`newlist/getitems/getitempath` 等）；
- 检查日志级别 `HSVC_LOG_LEVEL`，必要时调用 `hsvc_log_level_set()` 提升调试输出；
- 若出现目录为空或阻塞，可检查 `g_driveUmounting` 与设备挂载状态。

## 7. 资源管理与常见问题

- `NewFileList()` 自动清空上一轮扫描缓存，无需额外调用 `DeleteList()`；
- 调用 `SAMGR_CloseSession()` 或 session 中断时，服务端会主动释放该会话的所有 `FmgrList` 数据和条目；

- **重复扫描或列表混乱**：确保为不同客户端创建独立 session，或在重用 session 前调用 `DeleteList()`；增量模式下，注意 `LIST_UPDATED` 可能多次到达，应在 UI 侧做去重或索引合并；
- **字幕缺失**：确认字幕文件扩展名在 `CONFIG_HSVC_FMGR_SUBTT_EXT` 范围内，且与视频同名；
- **路径超长**：`HSVC_FMGR_MAX_PATH_LEN` 为 1019 字节，超出时应在调用前限制目录深度或命名长度。


