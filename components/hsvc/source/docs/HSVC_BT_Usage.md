# HSVC BT 服务使用指南

## 0. 文档编写经验要点回顾

- 先界定模块职责与协作关系（例如与 Property、AudioMgr、Cast HID 等服务之间的交互）。
- 梳理 C 消息接口和结构体，说明每个调用的副作用及返回值。
- 对异步通知进行归类，明确哪些事件需要业务层处理。
- 准备最小可用的 C 示例，展示消息+通知组合的典型流程。
- 总结内部实现要点（数据结构、线程、共享资源），帮助使用者理解潜在限制。

## 1. 功能概述

`HSVC_BT_SERVICE` 封装蓝牙控制能力，基于 `hudi_bluetooth` 内核接口和 `Property` 服务，实现以下能力：

- **适配蓝牙 Radio**：开启/关闭射频、主从模式切换、频道配置、进入待机等。
- **设备管理**：扫描周边设备、维护保存设备列表、连接/断开/忽略设备，并将保存列表持久化到 `Property`。
- **音频控制**：设置蓝牙音量、选择音频输入通道、触发播放控制等。
- **GPIO/EXTIO 控制**：配置蓝牙外部 IO 功能和电平状态，定期通知输入状态。
- **SPP & HID 集成**：支持 SPP 数据通信、与 Cast HID 服务配合实现 HID 透传。
- **通知机制完善**：通过 `TOPIC_HSVC_BT_NOTIFY` 向上层反馈设备扫描、连接状态、输入事件等。

服务内部使用 `BtMgr` 全局上下文管理设备列表、属性 ID、Cast HID 状态等，并通过互斥锁保证并发安全。

## 2. 初始化与外部依赖

- 依赖 `hudi_bluetooth` 底层库及相关驱动。`Initialize()` 中会打开蓝牙句柄并读取默认信道等信息。
- 获取 `Property` 服务 `Identity` 并同步蓝牙开关、已保存设备列表。
- 若启用 Cast HID，需要同时与 `HSVC_CAST_HID` 服务协作（通过 `HsvcBtGetHidEvtCbResp` 返回事件回调）。
- 支持从设备树/FDT 获取背光引脚配置等（在 `__linux__` 环境下需要留意）。
- 服务设计为无会话模式，`HSVC_BT_MSG_OPEN_SESSION` 仅做兼容，不维护 session 状态。

## 3. C 接口概览

头文件：`include/hsvc_bt.h`

### 3.1 消息 ID

| 类别 | 消息 ID | 说明 |
| --- | --- | --- |
| 初始化 / 射频 | `OPEN_SESSION`、`OPEN_RADIO_FREQ`、`CLOSE_RADIO_FREQ`、`RF_ON`、`RF_OFF`、`SET_CONFIG` | 配置蓝牙名称/密码/角色、开启/关闭射频；`SET_CONFIG` 会触发设备重命名与激活通知 |
| 扫描管理 | `SEARCH_DEVICE`、`ABORT_SEARCH_DEVICE`、`GET_INQUIRY_DEVICE_LIST` | 异步扫描附近设备，支持中止；可获取当前扫描列表 |
| 连接管理 | `CONNECT_DEVICE`、`DISCONNECT_DEVICE`、`IGNORE_DEVICE` | 连接、断开或忽略指定设备（`HsvcBtDeviceReq` 包含 MAC+名称） |
| 保存列表 | `GET_SAVED_DEVICE_LIST` | 返回持久化保存的设备列表（最多 `CONFIG_HSVC_BT_MAX_SAVED_DEVICE` 个） |
| 模式控制 | `SET_SLAVE_MODE`、`SET_MASTER_MODE`、`GET_MODE`、`SET_SIGNAL_CHANNEL`/`GET_SIGNAL_CHANNEL` | 切换主/从模式、设置蓝牙信道位图 |
| 音频相关 | `SET_VOLUME`、`GET_VOLUME`、`SET_AUDIO_INPUT_CH`、`GET_AUDIO_INPUT_CH`、`SET_AUDIO_OUTPUT_CTRL` | 控制蓝牙音量、输入通道、AVRCP 控制等 |
| 本地信息 | `GET_LOCALNAME`、`SET_LOCALNAME`、`GET_INFO` | 读写蓝牙名称、设备信息 |
| EXTIO | `SET_EXTIO_FUNC`、`SET_EXTIO_OUTPUT`、`GET_EXTIO_INPUT_STATUS` | 配置外部引脚功能、输出/输入电平 |
| 待机 | `STANDBY_ENTER` | 进入蓝牙待机模式（会自动关闭射频） |
| Cast HID | `INIT_CAST_HID_SVC`、`DEINIT_CAST_HID_SVC`、`START_CAST_HID_SVC`、`STOP_CAST_HID_SVC`、`GET_HID_EVT_CB` | 与 Cast HID 服务协同，创建 HID Service 并获取事件回调 |
| SPP | `SPP_WRITE` | 向 SPP 链路写数据（`HsvcBtSppData`） |

所有消息均通过 `SAMGR_SendRequest(Sync)` 调用，返回值为 `hudi_bluetooth_*` 的错误码（0 成功，负数失败）。

### 3.2 结构体

- `HsvcBtConfigReq`：蓝牙配置（名称、密码、角色、波特率、SPP 接收回调）。
- `HsvcBtDeviceReq`：设备请求（连接、忽略等）。
- `HsvcBtGetDeviceListResp` / `HsvcBtDeviceItem`：保存/扫描列表返回结构。
- `HsvcBtExtioFuncReq` / `HsvcBtExtioItem`：EXTIO 功能与输出状态。
- `HsvcBtSppData`：SPP 发送数据。
- `HsvcBtGetInfoResp`：设备信息（名称、MAC）。
- `HsvcBtGetHidEvtCbResp`：HID 事件回调函数指针。

### 3.3 通知类型

蓝牙通知通过 `TOPIC_HSVC_BT_NOTIFY` 派发，载荷为 `HsvcBtNotifyTopic`：

| 通知类型 | 含义 / 数据 |
| --- | --- |
| `HSVC_BT_NOTIFY_CONNECT_RES` | 连接结果，`deviceItem` 包含设备信息 + 状态 |
| `HSVC_BT_NOTIFY_CONNECT_TIMEOUT`、`RECONNECTING`、`RECONNECTED` | 连接过程相关事件 |
| `HSVC_BT_NOTIFY_DISCONNECT_RES` | 断开结果，`deviceItem` |
| `HSVC_BT_NOTIFY_DEV_STATUS_CONNECTED` / `DISCONNECTED` / `ACTIVE` | 蓝牙模块状态变化（射频开启、设备连接/断开） |
| `HSVC_BT_NOTIFY_INQUIRING` / `INQUIRY_RES` / `INQUIRY_COMPLETE` | 扫描过程事件，`deviceItem` 记录发现的设备 |
| `HSVC_BT_NOTIFY_GPIO_INPUT_STATUS` | EXTIO 输入状态变化，`extioItem` 包含引脚和值 |
| `HSVC_BT_NOTIFY_INPUT_EVENT` | HID 输入事件，`inputEvent` 包含 type/code/value |
| `HSVC_BT_NOTIFY_SPP_CONNECTED` / `SPP_DISCONNECT` | SPP 链路状态 |
| `HSVC_BT_NOTIFY_HID_DEVICE_STATUS` | HID 设备连接状态，`hidDevSta` 包含状态和名称 |

业务层应在订阅该主题后，依据 `notifyType` 处理不同场景（UI 提示、开始配对、更新列表等）。

## 4. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_bt.h>
#include <stdio.h>

static void BtNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcBtNotifyTopic *notify = (const HsvcBtNotifyTopic *)req->data;
    if (!notify) {
        return;
    }
    if (notify->notifyType == HSVC_BT_NOTIFY_INQUIRY_RES) {
        printf("[BT notify] found device: %s\n", notify->deviceItem.name);
    } else if (notify->notifyType == HSVC_BT_NOTIFY_DEV_STATUS_CONNECTED) {
        printf("[BT notify] device connected: %s\n", notify->deviceItem.name);
    }
}

void BtDemo(void)
{
    Identity btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_BT_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = BtNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request setConfig = {
        .msgId = HSVC_BT_MSG_SET_CONFIG,
    };
    HsvcBtConfigReq cfg = {
        .role = HSVC_BT_ROLE_DUAL,
    };
    snprintf(cfg.name, sizeof(cfg.name), "HSVC_BT_DEMO");
    setConfig.data = &cfg;
    setConfig.len = sizeof(cfg);
    SAMGR_SendRequestSync(&btId, &setConfig, NULL);

    Request rfOn = { .msgId = HSVC_BT_MSG_OPEN_RADIO_FREQ };
    SAMGR_SendRequestSync(&btId, &rfOn, NULL);

    Request search = { .msgId = HSVC_BT_MSG_SEARCH_DEVICE };
    SAMGR_SendRequestSync(&btId, &search, NULL);
}
```

要点：
- 设置配置后建议开启射频再执行扫描或连接。
- `SEARCH_DEVICE` 异步执行，结果通过通知返回；必要时可使用 `GET_INQUIRY_DEVICE_LIST` 获取当前列表。
- `IGNORE_DEVICE` 会从保存列表中移除设备并更新到属性存储。

## 5. 其他常用能力

- **获取/忽略保存设备**：通过 `BTSaveDeviceListAdd/Remove` 与 Property 同步，调用者只需使用 `HSVC_BT_MSG_IGNORE_DEVICE` 或重新连接即可。
- **音频控制**：`SET_VOLUME` / `GET_VOLUME` / `SET_AUDIO_OUTPUT_CTRL` / `SET_AUDIO_INPUT_CH` 可与 `AudioMgr` 配合实现共同音量控制。
- **EXTIO 场景**：可用于绑定蓝牙背光、按键等外设。设置功能后定期收到 `GPIO_INPUT_STATUS` 通知。
- **SPP 数据**：`HSVC_BT_MSG_SPP_WRITE` 发送串口数据，`HsvcBtConfigReq.sppRxPacket` 可注册接收回调。
- **Cast HID**：启动 `INIT_CAST_HID_SVC` 后，可通过 `GET_HID_EVT_CB` 获取事件回调，结合 `HSVC_BT_NOTIFY_INPUT_EVENT` 处理外设输入。

## 6. C++ API（`HSVC::BtApi`）

头文件：`api/include/hsvc_bt_api.hpp`  
实现：`api/hsvc_bt_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession()` | `0` 成功 | 兼容接口，BT 服务仍为全局模式 |
| `int OpenRadioFreq()` / `CloseRadioFreq()` | `0` 成功 | 开启/关闭射频 |
| `int Search()` / `SearchAbort()` | `0` 成功 | 开始/中止扫描 |
| `int Connect(const char *name, const char *mac)` | `0` 成功 | 根据名称 + MAC 连接设备 |
| `int Disconnect()` / `Ignore(const char *name, const char *mac)` | `0` 成功 | 断开或忽略设备，并更新保存列表 |
| `int SetVolume(int volume)` / `int GetVolume()` | 蓝牙音量设置/获取 |
| `int SetAudioInputChannel(HsvcBtAudioChannel)` / `HsvcBtAudioChannel GetAudioInputChannel()` | 选择/查询音频输入通道 |
| `int GetLocalName(std::vector<char> &name)` / `SetLocalName(const char *name)` | 获取/设置本地名称 |
| `int SetSlaveMode()` / `int SetMasterMode()` | 切换主/从模式，同时管理信道位图 |
| `HsvcBtMode GetMode()` / `HsvcBtModuleStatus GetStatus()` | 返回当前模式 / 模块状态 |
| `int GetSavedDeviceList(std::vector<HsvcBtDeviceItem> &devices)` | 获取保存设备列表 |
| `int GetInquiryDeviceList(std::vector<HsvcBtDeviceItem> &devices)` | 获取扫描列表 |
| `int SetExtioFunc(int pinpad, HsvcBtExtioFunc func)` / `int SetExtioOutput(int pinpad, int value)` | 配置 EXTIO 功能与输出 |
| `int GetExtioInputStatus(int pinpad)` | 读取 EXTIO 输入电平 |
| `int SetAudioOutputCtrl(HsvcBtAudioCtrl ctrl)` | 发送 AVRCP 控制命令 |
| `int SetSignalChannel(const char *bitMap)` / `int GetSignalChannel(std::vector<char> &bitMap)` | 设置/获取蓝牙信道位图 |

### 6.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_bt_api.hpp>
#include <cstdio>

using namespace HSVC;

void BtCppDemo()
{
    BtApi bt;
    bt.OpenSession();
    bt.OpenRadioFreq();

    bt.Search();
    bt.Connect("DeviceName", "00:11:22:33:44:55");

    std::vector<HsvcBtDeviceItem> devices;
    if (bt.GetSavedDeviceList(devices) == 0) {
        for (auto &item : devices) {
            printf("saved device %s status=%d\n", item.name, item.status);
        }
    }

    bt.SetVolume(60);
    bt.CloseRadioFreq();
}
```

## 7. 内部实现要点

- **全局上下文 `BtMgr`**：维护蓝牙句柄、保存/扫描列表 (`hlist_head`)、配置项、互斥锁、Property/Cast HID 身份等。
- **设备列表管理**：使用链表存储扫描/保存设备，支持判重、尾部新增、自动裁剪至配置上限。
- **属性持久化**：每次修改保存列表或开关蓝牙时，向 Property 服务发送 `SET_BT_PARAM`、`SET_BT_ONOFF` 并执行 `SAVE`。
- **信道处理**：进入从模式时记录默认信道，恢复主模式后恢复原配置。
- **HID 与背光**：可读取设备树配置背光引脚，通过 EXTIO 控制蓝牙指示灯或背光。
- **错误返回**：大多数 `hudi_bluetooth_*` 调用返回负值表示失败，消息处理函数会将返回值写入响应，调用方需检查。

## 8. 常见问题与建议

- **射频未开启**：调用连接/扫描前必须 `OPEN_RADIO_FREQ`；否则会返回错误。
- **保存列表未更新**：仅当新增/删除保存设备时才写回 Property，注意忽略设备操作会触发保存。
- **通知缺失**：确认已订阅 `TOPIC_HSVC_BT_NOTIFY`，并在通知回调中根据 `notifyType` 进行区分。
- **SPP/HID 回调**：`HsvcBtConfigReq.sppRxPacket` 和 `GET_HID_EVT_CB` 返回的回调应线程安全，避免阻塞。
- **EXTIO 号映射**：`HsvcBtExtio` 对应具体引脚编号，使用前确保硬件平台支持并已配置。
- **模式切换**：在主/从模式动态切换时留意信道参数恢复，避免长时间使用全信道导致干扰。

通过以上接口与机制，BT 服务提供了设备扫描、连接、音频控制、GPIO/EXTIO 操作以及与 HID/SPP 协同的完整能力。集成时可根据业务场景组合消息与通知，实现蓝牙播放、外设控制或投屏等高级功能。 


