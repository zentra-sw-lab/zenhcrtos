# HSVC HdmiRx 服务使用指南

## 0. 文档编写经验要点回顾

- 抓取模块职责、依赖关系与资源生命周期，特别是会话（session）是否隔离上下文。
- 明确消息 ID、数据结构与通知主题，给出参数含义与典型响应。
- C / C++ API 均需提供方法表和示例，强调参数准备以及成功/失败返回值。
- 结合源码总结内部流程（事件注册、硬件资源、线程/回调）和注意事项。
- 识别异步机制（通知、回调、工作队列）并提示业务层正确订阅与解耦。

## 1. 功能概述

`HSVC_HDMIRX_SERVICE` 封装 HDMI 输入链路，提供：

- HDMI 信号检测、启动/停止、端口切换及状态查询。
- 音频路径配置（HDMI → HDMI TX / I2S / SPDIF 等多种模式）。
- 屏幕翻转、缩放、多屏分屏（PBP）等显示协同能力。
- HDCP 密钥加载、存储及烧写。
- 可选的 CEC 控制（音量、方向键、待机等），受 `CONFIG_HSVC_HDMIRX_CEC` 影响。
- 异步通知插拔事件到 `TOPIC_HSVC_HDMIRX_NOTIFY`。

服务在启动时与 `DisplayMgr`、`Property`、`SysMgr` 等模块协作完成显示配置与系统管理。通过 SAMGR session 维护客户端上下文，关闭会话会自动触发 `HdmiRxLeave()`。

## 2. 运行前提

- 需集成 `hudi_hdmirx`、`hudi_display`、`hudi_sysnotify`、`hudi_gpio` 等底层驱动库。
- 设备树配置需指明 HDMI RX、音频、CEC、外部开关芯片（如 MS9601）等硬件信息。
- 若使用 MS9601 或 GPIO 切换器，应在初始化参数中提供 `hdmiSwitchPort` 及 `hdmiSwitchGpio`。
- HDCP 功能要求存在 `individual` 分区或可访问的密钥文件。
- 订阅显示服务通知 `TOPIC_HSVC_DISPLAY_NOTIFY`，以响应翻转/缩放变更。

## 3. 会话管理

- `HSVC_HDMIRX_MSG_OPEN_SESSION` 必须在调用其他操作前发送，session ID 由 `SAMGR_CreateSession()` 创建。
- 框架通过 `SAMGR_AddSessionBinder` 绑定 `OnSessionCloseHdmiRx`，在客户端关闭 session 时自动停止 HDMI RX。
- 服务内部使用全局句柄（`g_hdmiRxHdl`）维护硬件资源，session 主要用于生命周期管理与多客户端隔离。

## 4. C 接口

头文件：`include/hsvc_hdmirx.h`

### 4.1 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_HDMIRX_MSG_OPEN_SESSION` | 绑定会话，支持自动清理 |
| `HSVC_HDMIRX_MSG_START` | 启动 HDMI RX，参数：`HsvcHdmiRxInitArgs` |
| `HSVC_HDMIRX_MSG_STOP` | 暂停（或停止） HDMI RX，保持资源 |
| `HSVC_HDMIRX_MSG_EXIT` | 完全退出并释放资源 |
| `HSVC_HDMIRX_MSG_GET_HDCP_STATUS`* | 查询 HDCP 状态（在当前源码中未实现） |
| `HSVC_HDMIRX_MSG_SET_HDCP_KEY`* | 设置 HDCP 密钥（当前通过内部流程处理） |
| `HSVC_HDMIRX_MSG_GET_STATUS` | 获取 `HsvcHdmiRxStatus`（端口、插拔、CEC 支持等） |
| `HSVC_HDMIRX_CEC_MSG_*` | CEC 相关控制：音量/方向/Enter/Exit/Standby 等 |

\* 头文件声明但暂未在 `MessageHandle` 中实现，后续可扩展。

### 4.2 关键结构体

- `HsvcHdmiRxInitArgs`
  - `audioPath`：`HsvcHdmiRxAudioDataPath`，控制音频输出路径，`HSVC_HDMIRX_AUDIO_DEFAULT` 表示自动依据设备树选择。
  - `hdmiSwitchPort`：0/1；外部切换器目标端口。
  - `hdmiSwitchGpio`：通过 `HSVC_SET_HDMIRX_GPIO` 宏打包的 GPIO 编号与极性，仅当 `switchType` 为 GPIO 时生效。
- `HsvcHdmiRxStatus`
  - `hdmiRxPort`：当前端口索引。
  - `plugIn`：插入状态。
  - `cecSupport`：设备是否支持 CEC。
  - `playStatus`：`HSVC_HDMIRX_STATUS_*`（STOP/START/PLAY/PAUSE）。
  - `switchType`：`NONE`/`GPIO`/`MS9601`。
- `HsvcHdmiRxNotifyTopic`
  - `notifyType`：`HSVC_HDMIRX_NOTIFY_STATUS_PLUGIN` 或 `HSVC_HDMIRX_NOTIFY_STATUS_PLUGOUT`。
  - `value`：保留字段。

## 5. 通知机制

主题：`TOPIC_HSVC_HDMIRX_NOTIFY`

| 通知类型 | 含义 | 建议处理 |
| --- | --- | --- |
| `HSVC_HDMIRX_NOTIFY_STATUS_PLUGIN` | 检测到 HDMI 插入 | 查询 `GetStatus()` 或直接启动播放流程 |
| `HSVC_HDMIRX_NOTIFY_STATUS_PLUGOUT` | 检测到 HDMI 拔出 | 暂停或退出 HDMI RX，更新 UI 提示 |

通知由 `hudi_sysnotify` 事件回调转换而来，业务层应及时响应避免黑屏或资源未释放。

## 6. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_hdmirx.h>
#include <stdio.h>

static void HdmiRxNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    const HsvcHdmiRxNotifyTopic *notify = (const HsvcHdmiRxNotifyTopic *)request->data;
    printf("[HDMI RX notify] type=%d\n", notify->notifyType);
}

void HdmiRxClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_HDMIRX_SERVICE, NULL);
    int32_t sessionId = SAMGR_CreateSession("hdmirx_client");

    Topic topic = TOPIC_HSVC_HDMIRX_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = HdmiRxNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request open = { .msgId = HSVC_HDMIRX_MSG_OPEN_SESSION, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &open, NULL);

    HsvcHdmiRxInitArgs args = {
        .audioPath = HSVC_HDMIRX_AUDIO_DEFAULT,
        .hdmiSwitchPort = 0,
        .hdmiSwitchGpio = HSVC_SET_HDMIRX_GPIO(0, 1),
    };
    Request start = { .msgId = HSVC_HDMIRX_MSG_START, .msgValue = sessionId, .data = &args, .len = sizeof(args) };
    SAMGR_SendRequestSync(&id, &start, NULL);

    // ...

    Request stop = { .msgId = HSVC_HDMIRX_MSG_STOP, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &stop, NULL);

    SAMGR_CloseSession(sessionId);
}
```

## 7. C++ API（`HSVC::HdmiRxApi`）

头文件：`api/include/hsvc_hdmirx_api.hpp`  
实现：`api/hsvc_hdmirx_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 注册会话，自动管理关闭 |
| `int Start(HsvcHdmiRxInitArgs &args)` | `0` 或负错误码 | 启动 HDMI RX，复制参数发送 |
| `int Stop()` | 同上 | 暂停或停止播放 |
| `int Exit()` | 同上 | 完全释放资源 |
| `int GetStatus(HsvcHdmiRxStatus &status)` | `0` 成功 | 异步回调获取状态 |
| `bool CecIsActive()` | `true/false` | 查询 CEC 是否激活（需开启 CEC 支持） |
| `int CecKeyVolUp/Down/Mute/Up/Down/Left/Right/Enter/Exit` | `0` 成功 | 发送 CEC 按键模拟 |
| `int CecStandby()` | 同上 | 进入待机 |

### 7.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_hdmirx_api.hpp>
#include <cstdio>

using namespace HSVC;

void HdmiRxCppDemo()
{
    uint32_t sessionId = SAMGR_CreateSession("hdmirx_cpp");
    HdmiRxApi api;
    if (api.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    HsvcHdmiRxInitArgs args{};
    args.audioPath = HSVC_HDMIRX_AUDIO_DEFAULT;
    args.hdmiSwitchPort = 0;
    args.hdmiSwitchGpio = HSVC_SET_HDMIRX_GPIO(0, 1);
    api.Start(args);

    HsvcHdmiRxStatus status{};
    if (api.GetStatus(status) == 0) {
        printf("HDMI port=%d plug=%d playStatus=%d\n",
               status.hdmiRxPort, status.plugIn, status.playStatus);
    }

    api.Stop();
    SAMGR_CloseSession(sessionId);
}
```

## 8. 内部实现要点

- **事件注册**：`HdmiRxRegisterEvent()` 监听 `hudi_sysnotify` 的连接、断开和错误事件；停止时记得注销。
- **显示协同**：通过 `DisplayMgr` 主题订阅翻转/缩放变更，并调用 `hudi_hdmirx_display_rect_set` 等接口即时调整。
- **音频策略**：`HdmiRxAudioStart()` 根据初始化参数或设备树自动选择路径；音频映射表实现 `HsvcHdmiRxAudioDataPath` → `hudi` 枚举的转换。
- **HDCP 管理**：若 flash 中无有效密钥，会尝试从 `/media` 搜索 `hdmirxkey` 文件并写入 `individual` 分区，成功后触发重启。
- **多屏显示**：`HsvcMultiDisSetting` 读取预设 PBP/多屏配置，调用 `hudi_hdmirx_multi_screen_set` 应用。
- **会话结束清理**：`OnSessionCloseHdmiRx` 自动调用 `HdmiRxLeave()`，对使用者透明。
- **CEC 支持**：编译宏控制，接口调用前需确认 `CecIsActive()`，否则返回值为 0/负值。

## 9. 常见问题与建议

- **重复启动**：在 `isUpgrade` 场景，若 HDMI 已在播放状态再次 `Start` 将复用现有句柄，建议先调用 `Stop/Exit`。
- **HDCP 密钥缺失**：若写入失败请检查 `individual` 分区权限或密钥文件大小；写入成功后服务会调用 `SysReboot()`。
- **GPIO / 开关切换**：确保 `hdmiSwitchGpio` 设置正确；GPIO 极性由 `HSVC_SET_HDMIRX_GPIO(no, active)` 打包。
- **CEC 调用失败**：确认设备树已开启 `pinmux-cec`，并在 `GetStatus()` 中检查 `cecSupport`。
- **通知处理**：插拔事件在系统通知线程中触发，应快速响应并避免阻塞；需要复杂逻辑可另开任务。
- **多客户端**：虽然支持多个 session，但硬件资源共享，建议设计全局管理层统一协调。

HdmiRx 服务通过统一的消息与通知封装 HDMI 输入链路，搭配 DisplayMgr 等模块可快速构建外部源显示、画中画、分屏等高级场景。正确处理会话、事件注册与音视输出路径，可确保在复杂硬件拓扑下仍保持稳定表现。 


