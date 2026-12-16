# HSVC NetMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 明确模块边界与核心能力：先说明服务在系统中的角色，并点出关键特性（如状态机、双层显示等）。
- 梳理 C 接口：列出消息、结构体、异步通知，让调用者理解请求/响应与事件流。
- 提供 C 与 C++ 双语言示例：演示典型流程以降低集成门槛。
- 强调资源与状态管理：说明自动清理机制、缓存策略和注意事项。
- 将异步通知映射到业务场景：帮助调用者根据通知类型采取相应处理。

## 1. 功能概述

`HSVC_NETMGR_SERVICE` 负责设备的 Wi-Fi / P2P / AP / AirP2P 等网络形态管理，内部通过 `Hsm` 状态机驱动网络流程，主要特性如下：

- **多模式状态机**：覆盖无设备、设备已检测、STA 连接、P2P/AP/AirP2P 等 16 种状态；根据事件驱动模式切换。
- **多服务协同**：与 AirCast、DLNA、Miracast、DIAL、iCar 等业务联动，根据服务请求自动切换网络形态。
- **自动策略**：支持自动连接、周期性 P2P enable、异常检测与恢复。
- **AP 管理**：可启动/停止 HostAP、更新已保存 AP 列表、返回 AP 信息。
- **P2P/AirP2P**：处理 P2P 连接流程、频道合并、AirP2P 异常检测、信道切换。
- **丰富通知**：通过 `TOPIC_HSVC_NETMGR_NOTIFY` 推送设备接入、Wi-Fi 连接、P2P 状态等消息，便于 UI/业务层同步。
- **无会话模式**：服务全局共享一个 `NetMgrContext`，消息调用无需传入 session。

## 2. 运行前提与配置

- 构建时需启用 `HSVC_NETMGR`。CMake 变量可调节：
  - `HSVC_NETMGR_MAX_SAVED_AP`：保存的 AP 数量上限。
  - `HSVC_NETMGR_AP_MODE` 及频段通道 (`HSVC_NETMGR_AP_24G_CH` / `AP_5G_CH`)。
  - `HSVC_NETMGR_RTL*` 等开关控制不同 Wi-Fi 芯片驱动宏。
  - `HSVC_NETMGR_AUTO_ACTIVE`：是否启用自动激活。
- 依赖底层组件：`hccast_wifi_mgr`、`hccast_net`、`libusb`、系统通知 (`hudi_sysnotify` / `sys-blocking-notify`)。
- 若启用 AirP2P/P2P，需要配置回调 (`HsvcNetMgrAirCb`) 供服务通知外部状态切换。

## 3. C 接口概览

头文件：`include/hsvc_net_mgr.h`

### 3.1 请求结构体

- `HsvcNetMgrWifiConnectReq`：连接参数（SSID、密码、强制更新密码、加密方式）。
- `HsvcNetMgrWifiDisConnectReq`：断开参数，支持携带 `autoConnect` 标记。
- `HsvcNetMgrWifiApList` / `HsvcNetMgrWifiApInfo`：扫描结果。
- `HsvcNetMgrNetInfo`：当前网络状态（STA/AP/P2P 信息、IP、信道、加密方式）。
- `HsvcNetMgrAirCb`：提供给 AirCast 服务的回调接口，用于在 AirP2P/P2P 模式启停时协同处理。
- `HsvcNetFuseP2pChReq`：通过位图禁用 2.4G P2P 信道（bit0 对应信道 0，依此类推至 14），用于规避干扰或合规限制。
- `HsvcNetMgrDebugReq`：调试开关，如状态机跟踪。

### 3.2 消息 ID

| 类别 | 消息 ID | 说明 |
| --- | --- | --- |
| 设备管理 | `HSVC_NETMGR_MSG_DETECT_DEVICE` / `ACTIVE_DEVICE` / `INACTIVE_DEVICE` | 触发设备检测、激活或退出 |
| Wi-Fi STA | `SCAN` / `SCAN_ABORT` / `CONNECT` / `CONNECT_ABORT` / `DISCONNECT` | 扫描、连接、断开 |
| HostAP | `HOSTAP_ENABLE` / `HOSTAP_DISABLE` | 启停热点 |
| 信息查询 | `GET_APLIST_INFO` / `GET_NET_INFO` / `DEL_SAVE_AP` | 获取 AP 列表、网络信息、删除保存 AP |
| P2P & 服务 | `P2P_ENABLE(_AUTO)` / `P2P_DISABLE` / `P2P_FUSE_CH` | 控制 P2P、合并信道 |
| 服务联动 | `AIR_START/STOP`、`DLNA_START/STOP`、`MIRA_START/STOP`、`DIAL_START/STOP`、`ICAR_*` | 各业务模块请求网络形态转换；AirCast 可借助 `HsvcNetMgrAirCb` 与 NetMgr 协同 |
| AirP2P | `AIRP2P_START/STOP/RESET`、`SWITCH_AIRP2P_SVC` | 启停、复位、切换 AirP2P |
| WPA & 调试 | `START_WPA`、`DEBUG` | 启动 WPA、开启状态机跟踪 |

服务将这些消息转换为 HSM 事件（例如 `NETMGR_EV_CONNECT`, `NETMGR_EV_AIRP2P_START_SVC` 等），进而驱动状态机。

### 3.3 通知类型

通知通过 `TOPIC_HSVC_NETMGR_NOTIFY` 发送，负载为 `HsvcNetMgrNotifyTopic`：

| 类别 | 通知类型 | 含义 / 携带字段 | 建议处理 |
| --- | --- | --- | --- |
| 设备状态 | `DEVICE_DETECTED` / `DEVICE_REMOVED` / `DEVICE_ACTIVATED` / `DEVICE_INACTIVATED` | `wifiModelName` 记录芯片型号 | 刷新设备信息，决定是否进入下一步流程 |
| Wi-Fi STA | `WIFI_CONNECTING` / `WIFI_CONNECT_SUCCESS` / `WIFI_CONNECT_TIMEOUT` / `WIFI_CONNECT_PWD_ERROR` / `WIFI_CONNECT_SSID_NOT_FOUND` / `WIFI_CONNECT_GET_IP_FAIL` / `WIFI_DISCONNECTED` | `ssid`、`ip` 等字段视情况填写 | 更新 UI，提示异常或成功 |
| Wi-Fi 扫描 | `WIFI_SCANNING` / `WIFI_SCAN_FINISH` | 无附加信息 | 显示/隐藏扫描进度 |
| 存储 AP | `WIFI_DEL_SAVE_AP` | `ssid` | 更新已保存网络列表 |
| HostAP | `HOSTAP_ENABLE` / `HOSTAP_DISABLE` / `HOSTAP_UPDATE_STA_NUM` | `value` 或 `ssid` | 显示热点状态、客户端数量 |
| P2P | `P2P_CONNECTING` / `P2P_CONNECT_FAILED` / `P2P_GOT_IP` / `P2P_DISCONNECTED` | `p2p.ip`、`p2p.ch` | 更新 P2P 状态；业务可据此决定后续投屏或数据通路 |
| AirP2P | `AIRP2P_ENTERED` / `AIRP2P_EXITED` / `AIRP2P_EXCEPTION` | `value` 表示状态码 | 告知外部服务（如 AirCast）网络模式已切换；NetMgr 不负责具体投屏处理 |
| 其他 | `WPAS_STARTED` | 无 | 协调 AirP2P 与 NetMgr 启动顺序；如 AirP2P 服务先发起 `NETMGR_EV_START_WPA`，NetMgr 完成后发布此通知 |

### 3.4 C 端典型流程

```c
#include <samgr/samgr_lite.h>
#include <hsvc_net_mgr.h>

static void NetMgrNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    const HsvcNetMgrNotifyTopic *notify = (const HsvcNetMgrNotifyTopic *)req->data;
    printf("[NETMGR notify] type=%d ssid=%s ip=%s\n",
           notify->notifyType, notify->ssid, notify->ip);
}

void NetMgrDemo(void)
{
    Identity netId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = NetMgrNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request req = { .msgId = HSVC_NETMGR_MSG_ACTIVE_DEVICE };
    SAMGR_SendRequestSync(&netId, &req, NULL);

    HsvcNetMgrWifiConnectReq connectReq = {
        .forceUpdatePwd = false,
    };
    snprintf(connectReq.ssid, sizeof(connectReq.ssid), "MyWiFi");
    snprintf(connectReq.pwd, sizeof(connectReq.pwd), "password");
    connectReq.encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_WPA2PSK;

    Request connect = {
        .msgId = HSVC_NETMGR_MSG_CONNECT,
        .data = &connectReq,
        .len = sizeof(connectReq),
    };
    SAMGR_SendRequestSync(&netId, &connect, NULL);

    Request info = { .msgId = HSVC_NETMGR_MSG_GET_NET_INFO };
    SAMGR_SendRequestSync(&netId, &info, NULL); // 响应在回调中返回
}
```

注意：
- 服务为全局单例，消息调用无需 session。
- `GET_APLIST_INFO` / `GET_NET_INFO` 等请求会直接通过 `SAMGR_SendResponse` 返回数据，需要提供响应回调处理。
- 连接/扫描等流程以通知为准，后续业务逻辑应监听相应通知类型。

## 4. C++ API（`HSVC::NetMgrApi`）

头文件：`api/include/hsvc_net_mgr_api.hpp`  
实现：`api/hsvc_net_mgr_api.cpp`

### 4.1 常用方法

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int Active()` / `Inactive()` | `0` 成功 | 激活/下线 Wi-Fi 设备，触发状态机进入或退出工作状态 |
| `int Scan()` / `ScanAbort()` | `0` 成功 | 启动或终止扫描 |
| `int Connect(const HsvcNetMgrWifiConnectReq &req)` | `0` 成功 | 异步连接指定 AP |
| `int ConnectAbort()` | `0` 成功 | 取消正在进行的连接 |
| `int Disconnect(const HsvcNetMgrWifiDisConnectReq &req)` / `Disconnect()` | `0` 成功 | 断开当前 AP，可选是否保留 AutoConnect |
| `int HostapEnable()` / `HostapDisable()` | `0` 成功 | 启动/关闭热点 |
| `int GetAPLIST(std::vector<HsvcNetMgrWifiApInfo> &apList)` | `0` 成功 | 获取扫描结果，回调填充 `apList` |
| `int GetNetInfo(HsvcNetMgrNetInfo &info)` | `0` 成功 | 获取当前网络状态 |
| `int DelSaveAP(const HsvcNetMgrWifiDelSaveApReq &req)` | `0` 成功 | 删除保存的 AP |
| `int P2pEnable()` / `P2pDisable()` | `0` 成功 | 开启/关闭 P2P |
| `int Debug(const HsvcNetMgrDebugReq &req)` | `0` 成功 | 控制状态机 trace |

> 其余消息（AirP2P、服务联动等）暂未在 C++ 封装中暴露，可通过 C 接口或自行扩展。

### 4.2 参数说明

- `HsvcNetMgrWifiConnectReq`：`ssid` 与 `pwd` 为必选；`forceUpdatePwd` 会强制覆盖已有保存；用户手动输入的 SSID 需指定 `encryptMode`。
- `HsvcNetMgrWifiDisConnectReq::autoConnect`：设为 `false` 表示断开后不再自动连接该 AP。
- `HsvcNetMgrWifiApInfo`：`quality` 为信号质量；`isSaved`、`isAutoConnect` 帮助 UI 标识收藏状态；`isConnecting`/`isConnected` 表示当前连接进度。
- `HsvcNetMgrNetInfo`：`state` 对应状态机；`sta`、`ap`、`p2p` 子结构根据模式填充。IP/网关等均为字符串。
- `HsvcNetMgrDebugReq::track`：`true` 开启状态机 Trace（打印状态跳转），`false` 关闭。

### 4.3 使用示例（C++）

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_net_mgr_api.hpp>
using namespace HSVC;

void NetMgrApiDemo()
{
    NetMgrApi net;

    if (net.Active() != 0) {
        printf("active device failed\n");
        return;
    }

    HsvcNetMgrWifiConnectReq req = {};
    snprintf(req.ssid, sizeof(req.ssid), "MyWiFi");
    snprintf(req.pwd, sizeof(req.pwd), "password");
    req.encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_WPA2PSK;

    net.Connect(req);

    std::vector<HsvcNetMgrWifiApInfo> apList;
    if (net.GetAPLIST(apList) == 0) {
        for (auto &ap : apList) {
            printf("ssid=%s quality=%d\n", ap.ssid, ap.quality);
        }
    }

    HsvcNetMgrNetInfo info = {};
    if (net.GetNetInfo(info) == 0) {
        printf("state=%d ip=%s\n", info.state, info.sta.ip);
    }
}
```

## 5. 状态机与资源管理

- **状态机 (`netStates`)**：负责处理所有 Wi-Fi/P2P/AP 模式切换。事件由消息、回调或系统通知触发。
- **周期任务**：内部使用 `operationOfPeriodic` 管理自动连接、P2P 自动启用、AirP2P 异常检查等任务。
- **服务位图 (`svcBitmap`)**：标识 Air、DLNA、Mira、DIAL、iCar 等服务是否占用网络，以便在服务结束时恢复原模式。
- **清理机制**：当热点或 P2P 无业务使用时，状态机会自动触发停用，避免资源占用。
- **无会话全局单例**：`g_netMgr` 在 `Initialize` 中初始化，`MessageHandle` 直接操控其成员；调用端无需管理 session 生命周期。

## 6. 常见问题与排查

- **连接失败**：关注 `WIFI_CONNECT_*` 通知，区分密码错误、SSID 未找到、DHCP 失败等原因；必要时调用 `ConnectAbort`。
- **P2P/AirP2P 互斥**：服务位图会自动保障互斥，若业务自行切换，需确保发送相应 `STOP/RESET` 消息。
- **热点与 STA 共存**：部分芯片支持 AP+STA (`WPAS_WORK_MODE_APSTA`)，但需确保 `svcBitmap` 中存在 HostAP 业务，否则状态机会自动关闭热点。
- **多业务争抢**：若多个服务同时请求网络模式，`svcBitmap` 决定优先级；业务停止时记得发送对应 `*_STOP_SVC` 消息。
- **调试状态机**：发送 `HSVC_NETMGR_MSG_DEBUG` 开启 trace，配合日志分析事件流与状态切换。
- **AirP2P 回调**：Linux 平台可通过 `HsvcNetMgrAirCb` 注册 `startAirp2pCb`/`stopAirp2pCb` 等，在 AirP2P 切换时执行自定义逻辑。

通过上述接口与通知机制，可以较为方便地管理 Wi-Fi / P2P 网络状态，并与多种投屏或联网业务协同工作。根据场景需要，调用端可组合消息与通知，实现自动连接、热点共享、P2P 投屏等复杂流程。 


