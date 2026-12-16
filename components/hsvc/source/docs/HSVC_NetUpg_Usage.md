# HSVC NetUpg 服务使用指南

## 0. 文档编写经验要点回顾

- 先明确模块职责、上下游依赖（Property、Fota、HttpdMgr 等）与资源生命周期，再整理会话模式。
- 梳理所有消息、结构体、通知主题，说明参数、返回值及副作用，必要时给出使用建议或限制。
- C / C++ API 部分列出方法与参数含义，并提供示例代码帮助快速落地。
- 结合源码总结关键实现细节（线程模型、内存管理、错误处理、持久化流程），提示潜在风险。
- 若存在异步通知或回调，详细描述载荷结构和订阅方式，引导上层在回调中释放/复制资源。

## 1. 功能概述

`HSVC_NETUPG_SERVICE` 提供网络升级和固件下载能力，主要流程：

- 解析升级配置（JSONP），校验产品 ID/版本号，获得固件下载 URL。
- 通过 libcurl 下载固件，可保存到内存或文件，并实时上报进度。
- 支持阻塞/非阻塞下载模式（当前服务侧默认非阻塞线程下载）。
- 通过 `TOPIC_HSVC_NETUPG_NOTIFY` 发布升级进度、错误和完成通知。
- 向其他模块（例如 HttpdMgr、Fota）提供统一的固件 URL、下载结果。

服务为全局单例，不依赖 SAMGR 会话；所有请求直接作用于全局下载句柄 `g_upgHdl`，同时仅支持一个并发下载任务。

## 2. 运行前提

- 系统需集成 `libcurl`、`cJSON`、`Property` 服务（提供产品 ID 与版本号）。
- 默认升级配置 URL 来源于 `CONFIG_HSVC_HTTP_UPGRADE_URL`，需保证网络可达。
- 下载到文件时需要可写路径（默认 `/tmp/upgarde.bin`），到内存时需保证内存充足。
- 若运行于 RTOS，内存不足时会回退到 `mmz_malloc` 申请大块缓冲。

## 3. C 接口

头文件：`include/hsvc_net_upg.h`

### 3.1 消息 ID

| 消息 | 说明 | 参数 (`msg->data`) | 响应 (`Response.data`) |
| --- | --- | --- | --- |
| `HSVC_NETUPG_MSG_UPGRADE_START` | 启动升级流程（配置下载 + 固件下载） | `HsvcNetUpgArgs *` | `0` 成功，负值失败 |
| `HSVC_NETUPG_MSG_UPGRADE_STOP` | 停止当前下载并释放资源 | `NULL` | `0` 成功 |
| `HSVC_NETUPG_MSG_DOWNLOAD_START`* | 预留，当前未使用 | - | - |
| `HSVC_NETUPG_MSG_DOWNLOAD_STOP`* | 预留 | - | - |
| `HSVC_NETUPG_MSG_GET_UPGRADE_URL` | 获取配置 URL（基于产品 ID 拼接） | `NULL` | 指向 URL 字符串（需调用方释放） |

\* `DOWNLOAD_START/STOP` 在当前实现未处理；升级逻辑统一使用 `UPGRADE_START/STOP`。

### 3.2 关键结构体

- `HsvcNetUpgArgs`
  - `reqType`：`HSVC_NETUPG_URL_REQ_TYPE_CONFIG`（下载配置后再拉固件）或 `HSVC_NETUPG_URL_REQ_TYPE_RAW`（直接下载固件）。
  - `userData`：回调或通知中透传给调用者。
  - `saveType`：`MEM` 将固件加载到内存；`FILE` 保存到文件。
  - `fileLen` / `filePath[]`：当 `saveType=FILE` 时指定目标文件名。
- `HsvcNetUpgNotifyTopic`
  - `notifyType`：见通知机制章节。
  - `userData`：透传自 `HsvcNetUpgArgs.userData`。
  - `value`：常用于进度（百分比）或数据长度。
  - `saveBuff`：当下载到内存时返回 `data` / `size`。
  - `saveFile`：当下载到文件时返回文件路径。

## 4. 通知机制

主题：`TOPIC_HSVC_NETUPG_NOTIFY`

| 通知 | 含义 | 备注 |
| --- | --- | --- |
| `HSVC_NETUPG_NOTIFY_UPG_PROGRESS` | 下载进度（0-100%），`value` 为百分比 | 仅 RAW 下载阶段产生 |
| `HSVC_NETUPG_NOTIFY_UPG_NETWORK_ERR` | 网络异常（超时、下载失败等） | 触发后会释放内部资源 |
| `HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR` | 配置文件格式错误或无法解析 | 当配置模式失败时触发 |
| `HSVC_NETUPG_NOTIFY_UPG_VERSION_IS_OLD` | 服务端版本不高于本地版本 | 需提示用户无需升级 |
| `HSVC_NETUPG_NOTIFY_UPG_PRODUCT_ID_MISMATCH` | 配置中的产品 ID 与本地不匹配 | |
| `HSVC_NETUPG_NOTIFY_UPG_SERVER_FAIL` | HTTP 服务器返回错误状态码 | |
| `HSVC_NETUPG_NOTIFY_UPG_USER_STOP_DOWNLOAD` | 用户调用 STOP 中断下载 | |
| `HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH` | 下载完成 | `value`=数据长度；若 `saveType=MEM`，`saveBuff` 指向数据；若 `saveType=FILE`，`saveFile` 为文件路径 |

收到 `DOWNLOAD_FINISH` 后，业务层应尽快复制数据或处理文件，并在适当时调用 `UPGRADE_STOP` 以释放内部缓冲。

## 5. 会话与资源管理

- 服务不支持多会话并发，`g_upgHdl` 仅保存当前任务。
- 启动新下载前应确保上一次任务已停止并释放。
- 停止下载会等待线程退出（`sem_exit`），并在 `UpgClose` 中释放内存或删除临时文件。

## 6. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_net_upg.h>
#include <stdio.h>

static void NetUpgNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    const HsvcNetUpgNotifyTopic *notify = (const HsvcNetUpgNotifyTopic *)request->data;
    printf("[NetUpg notify] type=%d value=%u\n", notify->notifyType, notify->value);
    if (notify->notifyType == HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH) {
        if (notify->saveBuff.data) {
            printf("firmware size=%u\n", notify->saveBuff.size);
            // TODO: 校验并写入存储
        } else if (notify->length > 0) {
            printf("firmware saved to %s\n", notify->saveFile);
        }
    }
}

void NetUpgClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_NETUPG_SERVICE, NULL);
    Topic topic = TOPIC_HSVC_NETUPG_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = NetUpgNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    int fileLen = strlen("/tmp/netupg.bin");
    int argsLen = sizeof(HsvcNetUpgArgs) + fileLen + 1;
    HsvcNetUpgArgs *args = (HsvcNetUpgArgs *)malloc(argsLen);
    memset(args, 0, argsLen);
    args->reqType = HSVC_NETUPG_URL_REQ_TYPE_CONFIG;  // 先拉配置，再下固件
    args->saveType = HSVC_NETUPG_SAVE_TYPE_FILE;
    args->userData = (void *)0x1234;
    args->fileLen = fileLen;
    strncpy(args->filePath, "/tmp/netupg.bin", fileLen);

    Request start = { .msgId = HSVC_NETUPG_MSG_UPGRADE_START, .data = args, .len = argsLen };
    SAMGR_SendRequestSync(&id, &start, NULL);

    // ... 等待通知 ...

    Request stop = { .msgId = HSVC_NETUPG_MSG_UPGRADE_STOP };
    SAMGR_SendRequestSync(&id, &stop, NULL);
}
```

## 7. C++ API（`HSVC::NetUpgApi`）

头文件：`api/include/hsvc_netupg_api.hpp`  
实现：`api/hsvc_netupg_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `NetUpgApi()` | 构造函数 | 获取服务 `Identity` |
| `int NetUpgStart(HsvcNetUpgUrlReqType reqType, void *userData, const char *filePath)` | `0` 成功 | 快速启动：配置模式需传 `filePath`；如为空则默认保存到内存 |
| `int NetUpgStart(HsvcNetUpgArgs &args)` | （未实现） | 头文件声明但当前实现未提供 |
| `int NetUpgStop()` | `0` 成功 | 终止下载 |

### 7.1 C++ 示例

```c++
#include <hsvc_netupg_api.hpp>
#include <cstdio>

using namespace HSVC;

void NetUpgCppDemo()
{
    NetUpgApi upg;
    if (upg.NetUpgStart(HSVC_NETUPG_URL_REQ_TYPE_CONFIG,
                        (void*)0x8888,
                        "/tmp/netupg.bin") != 0) {
        printf("start upgrade failed\n");
        return;
    }

    // 监听 TOPIC_HSVC_NETUPG_NOTIFY 获取进度/结果 ...

    upg.NetUpgStop();
}
```

> 注意：`NetUpgStart(HsvcNetUpgArgs &args)` 在当前源码中未实现，使用时建议调用已实现的 `NetUpgStart(reqType, userData, filePath)`。

## 8. 内部实现要点

- **下载句柄 `HsvcNetUpgHdl`**：记录下载状态、回调、保存方式、目标路径、缓冲区等。仅维护一个全局实例。
- **配置解析**：`UpgGetFirmwareUrl` 使用 `CONFIG_HSVC_HTTP_UPGRADE_URL` 拼出 JSONP 配置地址，解析 `product` / `version` / `url`，仅在产品 ID 匹配且版本更高时继续下载。
- **libcurl 配置**：禁用证书校验（对内网测试环境友好），启用重定向、自动重试（最多 3 次），并设置超时（连接 30s、整体 300s）。
- **内存管理**：内存下载时先调用 `UpgAlloc`，可能回退到 `mmz_malloc`；停止或错误会调用 `ReleaseDownloadData` 释放。下载完成后不会自动释放数据，需由业务层（例如 Fota）处理后再调用 `UPGRADE_STOP`。
- **进度回调**：写回调在 RAW 下载阶段计算百分比，避免重复上报；中断时返回 0 以终止下载。
- **文件模式**：保存成功后返回目标路径，若未指定路径则默认 `/tmp/upgarde.bin`。
- **属性依赖**：配置模式会调用 Property 获取本地产品 ID (`HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID`) 与固件版本 (`HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER`) 进行校验。
- **通知结构**：在下载完成时动态分配通知结构（含文件名），发布后立即释放；订阅者应在回调中复制所需信息。

## 9. 常见问题与建议

- **单任务限制**：服务仅支持单任务下载，重复调用 `UPGRADE_START` 会覆盖 `g_upgHdl`。启动新任务前务必 `UPGRADE_STOP`。
- **内存模式释放**：`HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH` 返回的缓存归服务所有，使用完毕后应调用 `UPGRADE_STOP` 以释放底层缓冲。
- **配置格式**：配置文件需为 JSONP 格式，包含 `url`、`version`、`product`、`force_upgrade`；缺少任一字段将触发 `CONFIG_ERR`。
- **错误处理**：网络超时、HTTP 错误、用户停止都会发布对应通知，业务层应根据 `notifyType` 做重试或提示。
- **兼容性**：服务关闭 SSL 验证以适配测试环境，如需正式部署请开启并导入证书。
- **C++ API 限制**：仅实现 `NetUpgStart(reqType, userData, filePath)` 版本，若需要构造复杂参数，可直接发送 C 接口消息。
- **链路协作**：常与 HttpdMgr/Fota 联动；下载完成后可直接调用 Fota 的内存升级接口或传递文件路径。

通过 NetUpg 服务，可在 SAMGR 框架内统一实现网络升级和固件下载。正确订阅通知、管理资源并处理错误，有助于构建可靠的 OTA/在线升级流程。 


