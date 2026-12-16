# HSVC FOTA 服务使用指南

## 0. 文档编写经验要点回顾

- 说明模块职责及与外部组件（Property、存储、网络）的协同。
- 梳理消息、通知、结构体及其副作用；强调会话（session）使用方式。
- 提供 C 和 C++ 调用示例，展示典型升级流程。
- 总结内部实现要点（全局参数、线程、错误码转换等）与常见问题。
- 模块在升级过程中通常涉及下载/解压/校验，应引导业务层妥善处理错误和进度。

## 1. 功能概述

`HSVC_FOTA_SERVICE` 提供固件升级（FOTA）管理能力，支持：

- **在线升级**：通过 URL 下载升级包，校验并触发升级。
- **内存升级**：直接使用内存中缓存的升级包（例如 OTA 推送）。
- **升级校验**：在正式升级前进行 Header/Payload 校验。
- **存储扫描**：自动扫描挂载的存储介质（`/media/*`）寻找升级文件。
- **进度通知**：通过 `TOPIC_HSVC_FOTA_NOTIFY` 发布下载、升级进度。

内部依赖 `hcfota` 库完成下载、校验、解压和烧写流程，利用线程异步执行升级任务。

**会话管理**：服务通过 `HSVC_FOTA_MSG_OPEN_SESSION` 保留兼容接口，但没有实际会话上下文，所有操作基于全局状态。

## 2. 运行前提

- 构建时启用 `HSVC_FOTA` 并包含 `hcfota` 库。
- 升级包默认名称为 `HCFOTA.bin`（可通过 `BR2_EXTERNAL_HCFOTA_FILENAME` 配置），还会尝试 `spinorflash.bin` 等备选名称。
- 升级前需确保网络连接正常（若使用 URL 升级）或存储介质已挂载。
- 升级过程中需避免重复触发（内部有 `isUpgrade` 标志防止并发升级）。

## 3. C 接口

头文件：`include/hsvc_fota.h`

### 3.1 消息

| 消息 | 说明 |
| --- | --- |
| `HSVC_FOTA_MSG_OPEN_SESSION` | 兼容接口，无实际会话管理 |
| `HSVC_FOTA_MSG_URL_CHECK` | 校验 URL 升级包（`HsvcFotaUrlArgs`） |
| `HSVC_FOTA_MSG_MEM_CHECK` | 校验内存升级包（`HsvcFotaMemArgs`） |
| `HSVC_FOTA_MSG_URL_START` | 启动 URL 升级 |
| `HSVC_FOTA_MSG_MEM_START` | 启动内存升级 |
| `HSVC_FOTA_MSG_GET_DISK_COUNT` | 返回 `/media/*` 下的存储个数 |
| `HSVC_FOTA_MSG_URL_PATH_NAME_GET` | 自动查找升级包并返回完整路径 |

所有请求返回值均为 `hcfota` 的错误码转换结果（0 成功，负值表示失败或正在升级）。

### 3.2 结构体

- `HsvcFotaUrlArgs`：包含自定义数据 `userData`、URL 长度与路径。
- `HsvcFotaMemArgs`：内存升级包的缓冲区指针、长度和 `userData`。
- `HsvcFotaNotifyTopic`：通知载荷，包含 `notifyType`（下载/升级进度）、`usrData`、`value`（进度或状态）。

## 4. 通知机制

主题：`TOPIC_HSVC_FOTA_NOTIFY`

| 通知类型 | 说明 |
| --- | --- |
| `HSVC_FOTA_NOTIFY_DOWNLOAD_PROGRESS` | 下载进度（`value` 为百分比），`usrData` 为调用方传入的标识 |
| `HSVC_FOTA_NOTIFY_UPGRADE_PROGRESS` | 升级进度（`value` 为百分比） |

业务层可订阅该主题，在 UI 上显示进度或日志记录。

## 5. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_fota.h>
#include <stdio.h>

static void FotaNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcFotaNotifyTopic *notify = (const HsvcFotaNotifyTopic *)req->data;
    printf("[FOTA notify] type=%d progress=%u user=%u\n",
           notify->notifyType, notify->value, notify->usrData);
}

void FotaDemo(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_FOTA_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_FOTA_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = FotaNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    // URL 升级示例
    const char *url = "http://example.com/FOTA.bin";
    size_t len = sizeof(HsvcFotaUrlArgs) + strlen(url) + 1;
    HsvcFotaUrlArgs *args = (HsvcFotaUrlArgs *)malloc(len);
    memset(args, 0, len);
    args->userData = 123;
    args->urlLength = strlen(url) + 1;
    strncpy(args->urlPath, url, args->urlLength);

    Request check = { .msgId = HSVC_FOTA_MSG_URL_CHECK, .data = args, .len = (uint16_t)len };
    SAMGR_SendRequestSync(&id, &check, NULL);

    Request start = { .msgId = HSVC_FOTA_MSG_URL_START, .data = args, .len = (uint16_t)len };
    SAMGR_SendRequestSync(&id, &start, NULL);
}
```

注意：升级启动后内部会创建线程执行，调用方需关注通知以判断升级是否完毕。

## 6. C++ API（`HSVC::FotaApi`）

头文件：`api/include/hsvc_fota_api.hpp`  
实现：`api/hsvc_fota_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 兼容接口，记录 `sessionId` |
| `int UpgradeCheck(const char *urlPath, uint32_t userData)` | `0` 或错误码 | 校验 URL 升级包 |
| `int UpgradeCheck(const char *buffer, uint32_t bufLength, uint32_t userData)` | 同上 | 校验内存升级包 |
| `int UpgradeStart(const char *urlPath, uint32_t userData)` | `0` 或错误码 | 启动 URL 升级 |
| `int UpgradeStart(const char *buffer, uint32_t bufLength, uint32_t userData)` | 同上 | 启动内存升级 |
| `int UpgradeGetDiskCount()` | 目录数量 | 获取可用存储数量 |
| `int UpgradeUrlPathNameGet(char *fullPath)` | `0` 成功 | 自动搜索升级包路径并写入 `fullPath` |

### 6.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_fota_api.hpp>
#include <cstdio>

using namespace HSVC;

void FotaCppDemo()
{
    FotaApi fota;
    fota.OpenSession(0);

    if (fota.UpgradeCheck("http://example.com/FOTA.bin", 1) == 0) {
        fota.UpgradeStart("http://example.com/FOTA.bin", 1);
    }

    char path[128] = {0};
    if (fota.UpgradeUrlPathNameGet(path) == 0) {
        printf("found local upgrade file: %s\n", path);
    }
}
```

## 7. 内部实现要点

- **全局参数 `g_FotaArgs`**：保存当前升级相关信息（URL、缓冲区、用户数据、是否正在升级）。
- **错误码转换**：将 `hcfota` 返回的错误码转换为 `HSVC_FOTA_ERR_*` 常量。
- **异步升级**：`FotaUpgradeStart` 创建独立线程，执行下载或内存升级；升级完成后自动清除 `isUpgrade` 标志。
- **存储扫描**：`UpgradeSearchFile` 遍历 `/media` 下的目录，寻找升级包文件。
- **通知发布**：回调 `FotaProcCallback` 中调用 `SAMGR_Publish` 推送进度通知。
- **会话兼容**：虽然消息结构包含 `sessionId`，但当前实现未维护实际会话上下文。

## 8. 常见问题与建议

- **升级进行中**：再次触发升级会返回 `HSVC_FOTA_ERR_UPGRADING`，需等待当前升级完成。
- **校验失败**：`HSVC_FOTA_ERR_HEADER_CRC`、`HSVC_FOTA_ERR_PAYLOAD_CRC` 等代表升级包损坏，需重新下载。
- **下载失败**：`HSVC_FOTA_ERR_DOWNLOAD`；请检查网络或 URL 是否可访问。
- **无升级包**：`UpgradeUrlPathNameGet` 返回 NULL，确认存储介质中是否存在升级包。
- **内存升级**：传入的缓冲区必须在升级完成前保持可用，避免释放或覆盖。
- **进度展示**：根据通知类型区分下载进度与升级进度，合理向用户展示。

Fota 服务提供统一的 OTA 升级入口，可轻松集成到设备设置或维护工具中。正确处理会话（即使当前未使用）、进度通知、错误码及资源生命周期，能确保升级流程可靠运行。 


