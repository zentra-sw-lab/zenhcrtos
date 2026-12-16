# HSVC IptvMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 明确模块职责、外部依赖（Property、NetMgr、Cast 等）以及资源生命周期管理方式。
- 梳理所有消息、结构体、通知主题及其语义，说明参数含义与返回值格式。
- 为 C 与 C++ API 提供方法列表和示例代码，帮助开发者快速集成。
- 结合源码总结内部实现：线程模型、缓存机制、属性存储、异常处理等关键逻辑。
- 如存在异步回调或通知，解释数据载荷与处理建议，提醒业务层正确订阅和清理。

## 1. 功能概述

`HSVC_IPTVMGR_SERVICE` 对接 `hccast_iptv` 应用（YouTube IPTV），封装了 IPTV 分类/搜索/播放/缩略图获取等能力，并在 SAMGR 中提供统一接口。主要功能包括：

- 获取分类列表、分类视频、搜索结果、翻页内容，并返回结构化数据。
- 获取指定索引的播放链接（含基础信息），并记录观看历史。
- 下载缩略图（支持不同清晰度），提供停止所有缩略图下载的能力。
- 读取/更新 IPTV 配置（地区、清晰度），并持久化到 Property 服务。
- 管理固件在线更新结果、演示模式（无证书）等状态。
- 通过 `TOPIC_HSVC_IPTVMGR_NOTIFY` 发布异步响应或升级通知。

服务使用 SAMGR session 管理客户端上下文，每个 session 维护独立的 IPTV 实例、分类分页状态和下载任务。当会话关闭时，会自动终止进行中的请求并回收资源。

## 2. 运行前提

- 系统需集成 `hccast_iptv`、`hccast_list`、`hccast_net`、`libcurl` 等相关库。
- Property 服务用于读取/保存 IPTV 配置（region/quality/历史记录）。
- 依赖显示服务 `hudi_display` 设置输出纵横比，需配置 `MULTI_DIS_IPTV` 层参数。
- 若使用版本更新功能，需要网络可达，并允许 `hccast_iptv_version_update` 与 NetMgr 协作。

## 3. 会话管理

- 调用 `HSVC_IPTVMGR_MSG_OPEN_SESSION` 前需使用 `SAMGR_CreateSession()` 创建会话，返回值用于后续所有请求 (`msg->msgValue`)。
- 打开 session 时：
  - 初始化消息处理线程与内部队列（首次打开时）。
  - 创建 IPTV 实例、加载 Property 配置、设置显示比例。
  - 绑定 `OnSessionCloseIptvMgr`，会话关闭时自动调用 `IptvMgrGetAbort`、`IptvMgrGetThumbAbort`，并释放实例与线程资源。
- 多个 session 可并行，内部通过链表维护上下文；当列表为空时销毁消息线程。

## 4. C 接口

头文件：`include/hsvc_iptv_mgr.h`

### 4.1 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_IPTVMGR_MSG_OPEN_SESSION` | 初始化会话、线程与 IPTV 实例 |
| `HSVC_IPTVMGR_MSG_GET_CATE_ITEMS` | 请求分类列表 |
| `HSVC_IPTVMGR_MSG_GET_SEARCH_AV_ITEMS` | 搜索视频，参数：`HsvcIptvMgrGetSearchAVItemsReq` |
| `HSVC_IPTVMGR_MSG_GET_CATE_AV_ITEMS` | 获取指定分类的视频列表，参数：`HsvcIptvMgrGetCateAVItemsReq` |
| `HSVC_IPTVMGR_MSG_GET_PAGE_AV_ITEMS` | 翻页获取视频列表，参数：`HsvcIptvMgrGetPageAVItemsReq` |
| `HSVC_IPTVMGR_MSG_GET_THUMB` | 下载缩略图，参数：`HsvcIptvMgrGetThumbReq` |
| `HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL` | 停止当前会话全部缩略图下载任务 |
| `HSVC_IPTVMGR_MSG_GET_AV_LINK` | 获取播放链接，参数：`HsvcIptvMgrGetAVLinkReq` |
| `HSVC_IPTVMGR_MSG_GET_ABORT` | 取消当前正在进行的 IPTV 请求 |
| `HSVC_IPTVMGR_MSG_GET_CONFIG` | 获取当前配置，响应：`HsvcIptvMgrGetConfigResp` |
| `HSVC_IPTVMGR_MSG_SET_REGION` | 设置区域（`HsvcIptvMgrSetRegionReq`）并保存到 Property |
| `HSVC_IPTVMGR_MSG_SET_QUALITY_TYPE` | 设置默认清晰度，并应用到 IPTV 配置 |
| `HSVC_IPTVMGR_MSG_IS_DEMO` | 查询是否处于 Demo 模式（证书无效） |
| `HSVC_IPTVMGR_MSG_FACTORY_RESET` | 恢复默认配置，清空历史数据 |
| `HSVC_IPTVMGR_MSG_VERSION_UPDATE_*` | 由内部事件触发，通知版本更新结果 |

### 4.2 结构体概览

- `HsvcIptvMgrGetCateItemsResp`：分类数量 + 分类数组。
- `HsvcIptvMgrGetCateAVItemsResp` / `HsvcIptvMgrGetSearchAVItemsResp` / `HsvcIptvMgrGetPageAVItemsResp`：包含总数、当前列表与条目信息（`HsvcIptvMgrAVItem`）。
- `HsvcIptvMgrGetAVLinkResp`：播放链接 URL 与视频基本信息。
- `HsvcIptvMgrGetThumbResp`：缩略图索引、数据长度和像素数据。
- `HsvcIptvMgrNotifyTopic`：通知结构，包含 `sessionId`、`notifyType` 以及对应数据联合。

> `HsvcIptvMgrThumbType` 支持 `DEFAULT/MEDIUM/HIGH/STANDARD/MAXRES` 等质量；`HsvcIptvMgrPageDirection` 控制翻页方向。

## 5. 通知机制

主题：`TOPIC_HSVC_IPTVMGR_NOTIFY`

| `notifyType` | 含义 | 携带数据 |
| --- | --- | --- |
| `HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS/ABORT/FAIL` | 分类列表请求结果 | `cateItems` |
| `HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_SUCCESS/ABORT/FAIL` | 搜索结果 | `searchAVItems` |
| `HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_*` | 分类视频列表 | `cateAVItems` |
| `HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_*` | 翻页结果或错误 | `pageAVItems` |
| `HSVC_IPTVMGR_NOTIFY_GET_THUMB_SUCCESS/ABORT/FAIL` | 缩略图下载结果 | `thumbnail`（`dataSize=0` 表示无数据） |
| `HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_SUCCESS/ABORT/FAIL` | 播放链接获取结果 | `avLink` |
| `HSVC_IPTVMGR_NOTIFY_INVALID_CERT` | IPTV 证书无效，系统进入 Demo 模式 | 无 |
| `HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_SUCCESS/FAILED` | 版本更新结果 | 无 |

通知中 `sessionId` 可用于区分来源；大多数数据通过 `SAMGR_PublishDirect` 发送，请在回调中及时复制并释放。

## 6. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_iptv_mgr.h>
#include <stdio.h>

static void IptvNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    const HsvcIptvMgrNotifyTopic *notify = (const HsvcIptvMgrNotifyTopic *)request->data;
    printf("[IPTV notify] session=%d type=%d\n", notify->sessionId, notify->notifyType);
    if (notify->notifyType == HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS) {
        printf("category count=%u\n", notify->cateItems.num);
    }
}

void IptvClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
    int32_t sessionId = SAMGR_CreateSession("iptv_client");

    Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = IptvNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request open = { .msgId = HSVC_IPTVMGR_MSG_OPEN_SESSION, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &open, NULL);

    Request cate = { .msgId = HSVC_IPTVMGR_MSG_GET_CATE_ITEMS, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &cate, NULL);  // 异步结果通过通知返回

    // ... 根据通知获取分类 ID 后再请求视频或播放链接 ...

    Request stopThumb = { .msgId = HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &stopThumb, NULL);

    SAMGR_CloseSession(sessionId);
}
```

注意：大部分请求为异步，`SendRequestSync` 仅返回是否成功投入消息队列，实际数据需在通知回调中处理。

## 7. C++ API（`HSVC::IptvMgrApi`）

头文件：`api/include/hsvc_iptv_mgr_api.hpp`
实现：`api/hsvc_iptv_mgr_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 初始化会话 |
| `int GetCateItems()` | `0` | 请求分类列表（异步通知） |
| `int GetSearchAVItems(const char *searchKey, unsigned int itemNum)` | `0` | 关键字搜索；`itemNum` 1-10 |
| `int GetCateAVItems(uint32_t cateId, unsigned int itemNum)` | `0` | 获取分类视频 |
| `int GetPageAVItems(HsvcIptvMgrPageDirection direction)` | `0` | 翻页（当前页/上一页/下一页） |
| `int GetThumb(unsigned int index, HsvcIptvMgrThumbType type)` | `0` | 下载缩略图 |
| `int GetThumbAbortAll()` | `0` | 停止缩略图下载 |
| `int GetAVLink(unsigned int index)` | `0` | 获取播放链接 |
| `int GetAbort()` | `0` | 取消当前 IPTV 请求 |
| `int GetConfig(HsvcIptvMgrGetConfigResp &config)` | `0` 成功 | 同步返回当前配置 |
| `int SetRegion(char *region)` | `0` | 更新区域并持久化 |
| `int SetQualityType(HsvcIptvMgrQualityType quality)` | `0` | 更新清晰度 |
| `int IsDemo()` | `0/1` | 返回 Demo 状态 |
| `int FactoryReset()` | `0` | 恢复默认配置 |

### 7.1 C++ 示例

```c++
#include <hsvc_iptv_mgr_api.hpp>
#include <samgr/samgr_lite.h>
#include <cstdio>

using namespace HSVC;

void IptvCppDemo()
{
    uint32_t sessionId = SAMGR_CreateSession("iptv_cpp");
    IptvMgrApi iptv;
    if (iptv.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    iptv.GetCateItems();
    iptv.GetSearchAVItems("news", 5);

    HsvcIptvMgrGetConfigResp config{};
    if (iptv.GetConfig(config) == 0) {
        printf("region=%s quality=%d\n", config.region, config.qualityType);
    }

    iptv.SetQualityType(HSVC_IPTVMGR_QUALITY_720P);
    iptv.GetThumb(0, HSVC_IPTVMGR_THUMB_HIGH);
    iptv.GetAbort();
    iptv.GetThumbAbortAll();

    SAMGR_CloseSession(sessionId);
}
```

## 8. 内部实现要点

- **消息线程与队列**：首次创建会话时初始化消息队列与工作线程（`IptvMgrMsgProc`），所有耗时操作（分类/搜索/获取链接）异步处理。
- **IPTV 实例**：每个 session 持有 `hccast_iptv_app` 实例，`IptvMgrSetConfig` 将 Property 配置同步到实例。
- **属性管理**：区域/清晰度/历史记录分别保存到 Property 名称 `iptv.region`、`iptv.quality_type`、`iptv.histroy_video`；更新后会调用 `HSVC_PROPERTY_MSG_SAVE`。
- **历史记录**：`IptvMgrSaveHistroyVideoId` 维护循环队列，最多 20 条。获取播放链接成功后会写入历史并保存。
- **缩略图下载**：每次下载创建 `HsvcIptvMgrDownloadInfo` 结构和独立线程，回调使用 libcurl 的写入/进度函数，并通过通知返回数据。`GetThumbAbortAll` 设置标志位以终止线程。
- **分页缓存**：`IptvMgrCateInfo` 保存当前页索引、每页数量等信息，翻页请求会判断是否需要重新拉取。
- **显示设置**：打开 session 时调用 `IptvMgrSetAspectMode` 设置为 16:9 Pillbox，以兼容 IPTV 界面。
- **版本更新流程**：通过 `IptvMgrEventProcess` 响应 `hccast_iptv` 事件，触发服务自更新或发布升级结果通知。
- **Demo 标志**：若接收到 `HCCAST_IPTV_EVT_INVALID_CERT`，服务进入 Demo 模式，`IsDemo()` 返回非零。

## 9. 常见问题与建议

- **必须调用 `OpenSession`**：否则内部线程和实例不会创建，后续请求会失败或返回空。
- **请求结果为异步**：`Get*` 类方法通常只返回是否成功入队，真实数据需订阅通知。请在回调中匹配 `sessionId`。
- **索引有效性**：`GetAVLink` 与 `GetThumb` 仅对当前分页的内容有效，调用前可使用上一轮通知中的条目数进行校验。
- **缩略图大小限制**：单图最大 24KB（`HSVC_IPTVMGR_THUNB_DATASIZE`），需要更大图像请自行调整实现。
- **网络异常**：底层接口会自动重试（最多 3 次），失败时通知类型为 `*_FAIL`，上层应提示用户或允许重试。
- **配置更新**：修改 Region 或 Quality 会立即保存到 Property 并影响所有会话；若需仅当前会话生效，需要自定义逻辑。
- **版本更新**：在更新过程中 `g_IptvInst.updated` 为 false，部分请求（例如分类）会被拒绝，等待收到成功/失败通知后重试。

通过正确使用 IptvMgr 服务，可在 SAMGR 架构下实现 IPTV 内容浏览、搜索、播放和配置管理。建议在业务层统一封装通知处理逻辑，以简化异步数据的消费与缓存。


