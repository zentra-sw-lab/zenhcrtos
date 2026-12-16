# HSVC HttpdMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 写作前先梳理模块职责、依赖和生命周期；明确是否需要 SAMGR session。
- 汇总消息、结构体、通知主题，解释参数与返回值，并补充使用建议。
- C / C++ API 章节应列出完整方法表及示例，帮助快速上手。
- 结合源码描述内部实现（线程、同步、外部模块协作）与常见坑点。
- 遇到异步通知或回调要突出载荷格式和订阅方式，提醒业务层及时处理。

## 1. 功能概述

`HSVC_HTTPDMGR_SERVICE` 对接 `hccast_httpd` Web 管理页面，提供统一的后端桥接能力：

- 读取/更新系统属性（设备名、语言、AirCast/Mirror 模式、TV 分辨率等），并持久化到 Property 服务。
- 与 `NetMgr` 协同完成 Wi-Fi 扫描、连接、热点密码设置。
- 驱动 `Fota`、`NetUpg`、`SysMgr` 完成固件上传检测、在线升级、系统重启/恢复出厂。
- 控制 `Cast` 系列服务（AirCast、Mira、Dial、DLNA）在上传或升级时暂停/恢复播放。
- 映射 TV 模式到 `HdmiTx`，确保 Web 设置与实际输出一致。
- 通过 `TOPIC_HSVC_HTTPDMGR_NOTIFY` 发布进度、上传成功/失败、在线升级等通知。

服务使用 SAMGR session 管理资源，当会话关闭时会自动停止 HTTPD 服务并释放内部信号量。

## 2. 运行前提

- 平台需集成 `hccast_httpd`, `hccast_wifi_mgr`, `hccast_net` 以及相关 Cast/Fota/NetMgr 驱动。
- Property 服务必须启用并支持显示、网络、语言等属性存取；HostAP/Station 功能需由 NetMgr 提供。
- 若使用固件上传，需确保 Fota 服务可执行内存校验与启动；NetUpg 用于在线升级链接。
- `SysMgr` 负责重启/恢复出厂等系统操作；依赖其他 Cast 服务完成播放状态查询与控制。

## 3. 会话管理

- `HSVC_HTTPDMGR_MSG_OPEN_SESSION`：必须在调用其他操作前发送，`sessionId` 由 `SAMGR_CreateSession()` 创建。
- 服务注册了 `OnSessionCloseHttpdMgr`，关闭 session 会：
  - 释放 `netSem` 信号量，防止卡在 `sem_wait`。
  - 调用 `HttpdMgrStopService()` 停止 HTTPD。
  - `sem_destroy` 清理资源。
- `StartService` / `StopService` 依赖会话上下文，多客户端应协调避免并发启动。

## 4. C 接口

头文件：`include/hsvc_httpd_mgr.h`

### 4.1 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_HTTPDMGR_MSG_OPEN_SESSION` | 绑定会话并初始化内部同步资源 |
| `HSVC_HTTPDMGR_MSG_START_SVC` | 启动 `hccast_httpd` 服务、订阅 NetMgr 通知 |
| `HSVC_HTTPDMGR_MSG_STOP_SVC` | 停止服务并取消订阅 |

### 4.2 通知主题

主题：`TOPIC_HSVC_HTTPDMGR_NOTIFY`，载荷为 `HsvcHttpdMgrNotifyTopic`

| `notifyType` | 触发场景 | `value` 含义 |
| --- | --- | --- |
| `HSVC_HTTPDMGR_GET_UPLOAD_DATA_START` | Web 发起固件上传前，服务暂停 Cast 并开启热点 | 未使用 |
| `HSVC_HTTPDMGR_GET_UPLOAD_DATA_FAIL` | 上传或校验失败（含 Cast 恢复场景） | 未使用 |
| `HSVC_HTTPDMGR_NOTIFY_SHOW_PROGRESS` | Fota 上传或升级进度 | `value` 为百分比 |
| `HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_SUC` | 固件上传成功并触发 Fota 升级 | 未使用 |
| `HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_FAIL` | Fota 校验失败或启动失败 | 未使用 |
| `HSVC_HTTPDMGR_START_ONLINE_UPGRADE` | Web 触发在线升级流程 | 未使用 |

订阅以上通知可在 UI 中提示升级状态或阻止重复操作。

## 5. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_httpd_mgr.h>
#include <stdio.h>

static void HttpdNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcHttpdMgrNotifyTopic *notify = (const HsvcHttpdMgrNotifyTopic *)req->data;
    printf("[HttpdMgr notify] type=%d value=%d\n", notify->notifyType, notify->value);
}

void HttpdMgrClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_HTTPDMGR_SERVICE, NULL);
    int32_t sessionId = SAMGR_CreateSession("httpd_client");

    Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = HttpdNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request open = { .msgId = HSVC_HTTPDMGR_MSG_OPEN_SESSION, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &open, NULL);

    Request start = { .msgId = HSVC_HTTPDMGR_MSG_START_SVC, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &start, NULL);

    // ... HTTPD 服务运行中 ...

    Request stop = { .msgId = HSVC_HTTPDMGR_MSG_STOP_SVC, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &stop, NULL);

    SAMGR_CloseSession(sessionId);
}
```

## 6. C++ API（`HSVC::HttpdApi`）

头文件：`api/include/hsvc_httpd_mgr_api.hpp`  
实现：`api/hsvc_httpd_mgr_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `HttpdApi()` | 构造函数 | 获取服务 `Identity` |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 绑定会话并记录 `sessionId` |
| `int StartService()` | `0` 成功 | 启动 HTTPD 服务 |
| `int StopService()` | `0` 成功 | 停止 HTTPD 服务 |

### 6.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_httpd_mgr_api.hpp>
#include <cstdio>

using namespace HSVC;

void HttpdCppDemo()
{
    uint32_t sessionId = SAMGR_CreateSession("httpd_cpp");
    HttpdApi api;
    if (api.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    api.StartService();
    // Web 端可访问 httpd 页面

    api.StopService();
    SAMGR_CloseSession(sessionId);
}
```

## 7. 内部实现要点

- **实例缓存 `g_httpdInst`**：保存各服务 Identity、热点信息、Wi-Fi 扫描结果、Cast 播放状态、Fota 检查结果及 Property 缓存。
- **`HttpdMgrEventProcess`**：作为 `hccast_httpd_service_init()` 的回调，将 Web 事件映射为 SAMGR 消息：
  - **属性相关**：读取并保存产品 ID、固件版本、语言、AirCast/Mirror 模式、TV 分辨率、Wi-Fi 配置，必要时调用 `HSVC_PROPERTY_MSG_SAVE`。
  - **显示与升级**：TV 模式转换成 `HdmiTx` 枚举并调用 `HSVC_HDMITX_MSG_SET_TV_MODE`；处理 Fota 上传/NetUpg 在线升级。
  - **网络管理**：调用 `HSVC_NETMGR_MSG_SCAN/CONNECT/DEL_SAVE_AP` 等完成 Wi-Fi 操作，利用 `netSem` 同步连接结果。
  - **Cast 协同**：在上传或重置时暂停/恢复 AirCast、Mira、Dial、DLNA，并查询播放状态。
  - **系统操作**：重启、恢复出厂依赖 `SysMgr`/`Property`/`IPTVMgr`/`CastUM` 等模块。
- **同步机制**：使用信号量 `netSem` 等待 NetMgr 通知（连接、扫描完成），对应订阅 `TOPIC_HSVC_NETMGR_NOTIFY` 并在通知回调中 `sem_post`。
- **资源清理**：`StopService` 会取消 NetMgr 订阅并停止 HTTPD，session 关闭时自动调用。
- **通知发布**：在关键节点（上传开始/失败/成功、进度、在线升级）通过 `SAMGR_Publish` 推送到上层。

## 8. 常见问题与建议

- **必须调用 `OpenSession`**：否则无法初始化信号量和会话绑定；忘记关闭 session 会导致 HTTPD 持续运行。
- **Wi-Fi 操作阻塞**：`HCCAST_HTTPD_WIFI_AP_CONNECT/SCAN` 会等待 `netSem`，确保 NetMgr 通知已触发；如使用自定义 NetMgr，需要发布对应通知。
- **Fota 上传失败**：`HSVC_FOTA_MSG_MEM_CHECK` 返回非零时会发布 `UPLOAD_DATA_FAIL`，业务层应提示用户并检查固件包。
- **模式修改引发重启**：修改设备名或热点密码后服务会调用 `SysMgr` 重启，需提前告知终端用户。
- **多客户端冲突**：HTTPD 服务为单实例，多客户端应协调 `StartService/StopService` 调用，避免重复初始化。
- **通知订阅**：若需要自定义进度显示或覆盖升级流程，请订阅 `TOPIC_HSVC_HTTPDMGR_NOTIFY` 并及时响应。

HttpdMgr 通过统一的消息和通知，桥接 Web UI 与系统底层组件。按照上述流程管理 session、订阅通知，并正确处理网络/升级/属性操作，可安全地在产品中集成 Web 管理功能。 


