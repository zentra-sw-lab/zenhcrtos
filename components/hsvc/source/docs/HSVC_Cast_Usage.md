# HSVC Cast 服务使用指南

## 0. 文档编写经验要点回顾

- 总览架构 → 再拆分子模块，明确各服务（Air/DLNA/DIAL/Mira/UM/iCar/HID/Scene）的职责与协同关系。
- 为每个服务列出 C 消息、通知、关键结构体；说明与其它 HSVC 服务（Property、NetMgr、AV、Display、BT 等）的依赖。
- 提供可直接运行的 C 示例，演示典型的启动/停止流程，以及如何监听通知。
- 总结内部实现要点（全局实例、线程/信号量、场景切换、属性缓存等），帮助使用者理解潜在副作用。
- 明确各模块的责任边界：Cast 服务负责网络与渲染控制，实际业务（UI、投屏内容处理）需在上层完成。

## 1. 架构概览

Cast 模块由多个独立的 SAMGR 服务组成，分别覆盖 AirCast、DLNA、DIAL、Miracast、USBMirror（UM）、iCar、HID 透传等功能，同时通过 `CastScene` 管理多场景切换，避免服务冲突。核心依赖关系如下：

- **Property 服务**：读取/保存投屏模式、分辨率、PIN 等配置。
- **NetMgr 服务**：根据需求切换 STA / P2P / AP / AirP2P 等网络模式。
- **DisplayMgr / AV 服务**：同步画面翻转、缩放、视频播放。
- **BT 服务**：部分 Air / iCar 交互中用于音量同步或蓝牙透传。
- **Cast HID 服务**：为各投屏方案提供输入事件通道（遥控、触摸、键鼠等）。

每个子服务都通过 `TOPIC_HSVC_CAST_*_NOTIFY` 发布状态或错误事件，上层业务需订阅对应主题以感知连接/播放状态。

## 2. 会话管理概览

- `CastScene`：无会话概念，所有控制基于全局上下文。
- `CastAir` / `CastDlna` / `CastDial` / `CastMira` / `CastUM` / `CastIcar` / `CastHid`：均依赖 SAMGR session 保存实例状态；`OPEN_SESSION` 时会初始化或复用对应上下文，`SAMGR_CloseSession()` 触发资源回收。
- 业务层在调用子服务前应创建并维护 `sessionId`，确保多客户端互不干扰；若仅需要全局控制（如 Scene 切换），可直接发送消息给无 session 的 `CastScene`。

## 3. C++ API

Cast 模块为每个主要子服务都提供了对应的 C++ 封装，统一继承自 `BaseApi`，主要位于 `api/include` 目录下。调用前请根据需要创建 session（除 `CastScene` 外的服务均依赖 session）。

| 服务 | C++ 类 | 主要方法 |
| --- | --- | --- |
| AirCast | `HSVC::CastAirApi` | `OpenSession(sessionId)`、`StartAirService()`、`StopAirService()`、`StartAirp2pService()`、`StopAirp2pService()`、`Stop()`、`Pause()`、`Resume()`、`Seek()`、`GetPosition()`、`GetDuration()`、`TrigerStartPlay()`、`TrigerStopPlay()`、`IsDemo()` 等 |
| DLNA | `HSVC::CastDlnaApi` | `OpenSession()`、`StartService()`、`StopService()`、`Stop()`、`Pause()`、`Resume()`、`Seek()`、`GetPosition()`、`GetDuration()`、`TrigerStartPlay()`、`TrigerStopPlay()` |
| DIAL | `HSVC::CastDialApi` | 同 DLNA，另提供 `IsDemo()` |
| Miracast | `HSVC::CastMiraApi` | `OpenSession()`、`StartService()`、`WaitStartService()`、`StopService()`、`Stop()`、`TrigerStartPlay()`、`TrigerStopPlay()` |
| USB Mirror (UM) | `HSVC::CastUmApi` | `StartIumService()`、`StopIumService()`、`StartAumService()`、`StopAumService()`、`Stop()`、`SetAumArgs()`、`TrigerStartPlay()`、`TrigerStopPlay()`、`IsDemo()`、`IsHidDemo()`、`IsHidmDemo()`、`FactoryReset()`、`ApkUpgStart()`、`ApkUpgStop()` |
| iCar | `HSVC::CastIcarApi` | `StartBtService()`、`StopBtService()`、`StartUmService()`、`StopUmService()`、`BackToHomeMenu()`、`BackToIcar()`、`TrigerStartPlay()`、`TrigerStopPlay()`、`IsWiredDemo()`、`IsWirelessDemo()` |
| HID | `HSVC::CastHidApi` | `StartService()`、`StopService()`、`FeedEvent()`、`FeedFuncKey()` |

### 3.1 使用示例（AirCast）

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_cast_air_api.hpp>
#include <cstdio>

using namespace HSVC;

void CastAirCppDemo()
{
    uint32_t sessionId = SAMGR_CreateSession("air_client");
    CastAirApi air;
    if (air.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    air.StartAirService();
    // 播放过程中可查询进度
    unsigned int pos = air.GetPosition();
    printf("air play position=%u\n", pos);

    air.StopAirService();
    SAMGR_CloseSession(sessionId);
}
```

其他服务的 C++ 封装使用方式类似：先 `OpenSession()`，再调用相应的 `Start/Stop` 或控制函数，并在结束时调用 `SAMGR_CloseSession()` 释放会话。

## 4. CastScene（场景调度）

头文件：`include/hsvc_cast_scene.h`

- **使命**：协调 `CastAir` / `CastDlna` / `CastDial` 场景，避免同时占用资源。  
- **消息**：
  - `HSVC_CAST_SCENE_REGISTER_SVC`：注册场景（携带 `HsvcCastSceneRegisterReq`）。
  - `HSVC_CAST_SCENE_SWITCH_TO_*`：通知切换至 Air/DLNA/DIAL。
  - `HSVC_CAST_SCENE_STATE_*_PLAY_STOPPED`：播放结束反馈。
- **通知**：`HSVC_CAST_SCENE_SWITCHING / SWITCH_DONE / SWITCH_FAIL`，带上当前 `sceneType`。

典型流程：AirCast 请求启动 → 发送 `SWITCH_TO_AIR` → Scene 调用 NetMgr/AV 配置 → 通知 SWITCH_DONE → Air 服务继续播放。

## 5. CastAir（AirCast / AirP2P）

头文件：`include/hsvc_cast_air.h`

- **特性**：
  - 支持有线/无线 AirCast、AirP2P 模式，管理 PIN 码、旋转、缩放、M3U 播放。
  - 与 NetMgr 协同：需要 P2P 时启动 `HSVC_NETMGR_MSG_AIRP2P_START_SVC`；播放结束后恢复网络。
  - 与 AV / DisplayMgr 协同：分配 AV session，控制首帧显示、分辨率、镜像旋转。
  - 与 Cast HID 协同：同步投屏画面尺寸供 HID 输入映射。

- **消息**（常用）：
  - `START_SVC` / `STOP_SVC`：开启/关闭 Air 服务。
  - `START_P2P_SVC` / `STOP_P2P_SVC` / `STOP_PLAYING`。
  - `PAUSE_MEDIA` / `RESUME_MEDIA` / `SEEK_MEDIA` / `GET_MEDIA_*`。
  - `TRIGGER_START_PLAY` / `TRIGGER_STOP_PLAY`：Scene 回调触发。
  - `IS_DEMO` / `IS_P2P_DEMO` / `GET_PLAY_STATUS` 等测试口。

- **通知**：
  - 证书/网络异常：`INVALID_CERT`、`P2P_INVALID_CERT`、`NETWORK_ABNORMAL`。
  - 媒体状态：`MEDIA_PREPARE_*`、`MEDIA_STATE_*`（PLAYING/PAUSED/BUFFERING/READY/EOS/READ_TIMEOUT/UNSUPPORT_FORMAT等）。
  - 音乐与投屏准备：`MIRROR_PREPARE_*`、`MUSIC_*`。

- **示例**：

```c
#include <samgr/samgr_lite.h>
#include <hsvc_cast_air.h>
#include <stdio.h>

static void CastAirNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcCastAirNotifyTopic *notify = (const HsvcCastAirNotifyTopic *)req->data;
    printf("[CastAir notify] type=%d info=%s\n",
           notify->notifyType, notify->extraInfo);
}

void CastAirDemo(void)
{
    Identity airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = CastAirNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request start = { .msgId = HSVC_CAST_AIR_MSG_START_SVC };
    SAMGR_SendRequestSync(&airId, &start, NULL);

    // 若需要 AirP2P
    Request p2p = { .msgId = HSVC_CAST_AIR_MSG_START_P2P_SVC, .data = (void *)true };
    SAMGR_SendRequestSync(&airId, &p2p, NULL);
}
```

## 6. CastDlna

头文件：`include/hsvc_cast_dlna.h`

- **消息**：`START_SVC` / `STOP_SVC` / `PAUSE_MEDIA` / `RESUME_MEDIA` / `SEEK_MEDIA` / `GET_MEDIA_*` / `TRIGGER_START_PLAY` 等。
- **通知**：主要围绕媒体播放状态（`MEDIA_PREPARE_*`、`MEDIA_STATE_*`），以及是否支持的格式。
- **依赖**：同样需要 AV/DisplayMgr/Property 控制播放；网络部分依赖 NetMgr (STA/AP)。
- **示例**：与 CastAir 类似，只是服务名为 `HSVC_CAST_DLNA_SERVICE`。

## 7. CastDial

头文件：`include/hsvc_cast_dial.h`

- **特性**：处理基于 Google DIAL 协议的投屏，与在线设备（`HsvcCastDialDeviceInfo`）交互。
- **通知**：除了媒体状态，还包含 `CONNECTING/CONNECTED/CONNECT_FAILED/DISCONNECTED`、播放列表增删等，便于 UI 显示设备列表与投屏状态。
- **示例**：在 DIAL 设备发现后调用 `START_SVC`；根据通知更新用户界面。

## 8. CastMira（Miracast / Wi-Fi Display）

头文件：`include/hsvc_cast_mira.h`

- **消息**：`START_SVC`、`WAIT_START_SVC`（阻塞等待 WFD 就绪）、`STOP_SVC`、`RESET_SVC`、`TRIGGER_*` 等。
- **通知**：`MIRA_CONNECT` / `DISCONNECT` / `START` / `STOP` / `NO_DATA` 等。
- **内部要点**：
  - 使用 UIBC（`cast_mira_uibc.c`）处理 HID 反控。
  - 与 NetMgr 协同 P2P；与 Cast HID 协同输入事件。
  - 通过 semaphores 控制镜像播放（start/stop 信号量与 AV session）。

## 9. CastUM（USB Mirror：iPhone & Android 有线）

头文件：`include/hsvc_cast_um.h`

- **消息**：
  - `START_IUM_SVC` / `STOP_IUM_SVC`：iPhone USB Mirror（有线）。
  - `START_AUM_SVC` / `STOP_AUM_SVC`：Android USB Mirror（有线）。
  - `SET_AUM_ARGS`：设置固件版本、产品 ID、APK 下载/配置 URL。
  - `FACTORY_RESET`、`APK_UPGRADE_START/STOP`。
- **通知**：
  - 各类证书/权限错误（`IUM_INVALID_CERT` 等）。
  - 连接/准备状态、无数据 / 版权保护提示。
  - OTA 升级进度：`AUM_UPG_DOWNLOAD_PROGRESS`、`UPLOAD_DATA_*`，`saveBuff`/`saveFile` 提供升级包存储信息。
- **建议**：在升级场景下，根据 `saveType` 决定下载到文件或内存，下载完成后写回存储或执行安装。

## 10. CastIcar（CarPlay / CarLife 投屏）

头文件：`include/hsvc_cast_icar.h`

- **消息**：开启/关闭 BT 服务、UM 服务、重置、返回主页等；并支持有线/无线 demo 模式。
- **通知**：镜像启动/停止、认证结果、USB 设备插拔、来电、主机所有权判定等。
- **实现要点**：
  - 与 BT/AirP2P 协作，按模式操作蓝牙和网络。
  - 与 Cast HID 协同，处理车载控制输入。

## 11. CastHid（输入透传）

头文件：`include/hsvc_cast_hid.h`

- **消息**：
  - `START_SERVICE` / `STOP_SERVICE`：根据 `HsvcCastHidStartServiceReq` 指定服务类型（Air、Mira、UM、iCar 等）与传输通道（USB/BLE/UIBC）。
  - `FEED_EVENT`：发送输入事件（`HsvcCastHidFeedInputEventReq`）。
  - `SET_VIDEO_INFO`：更新投屏画面大小、旋转、全屏状态，供 HID 坐标映射。
  - `FEED_FUNC_KEY`：发送标准 Consumer 控制键（音量/播放等）。
  - `IS_DEMO`：查询演示模式。
- **注意**：`evtCallback` 将在蓝牙或投屏线程中调用，应保证线程安全。

## 12. 示例：切换至 AirCast 并同步 HID

```c
Identity airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
Identity hidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);

HsvcCastHidStartServiceReq hidReq = {
    .svc = HSVC_CAST_HID_SERVICE_AIR,
    .channel = HSVC_CAST_HID_CHANNEL_BLE,
    .evtCallback = MyHidEventHandler,
};
Request hidStart = { .msgId = HSVC_CAST_HID_MSG_START_SERVICE, .data = &hidReq, .len = sizeof(hidReq) };
SAMGR_SendRequestSync(&hidId, &hidStart, NULL);

Request startAir = { .msgId = HSVC_CAST_AIR_MSG_START_SVC };
SAMGR_SendRequestSync(&airId, &startAir, NULL);
```

收到 `HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PLAYING` 后，可调用 `HSVC_CAST_HID_MSG_SET_VIDEO_INFO` 同步分辨率，确保触摸坐标正确。

## 13. 内部实现要点总结

- **全局实例**：Air/Mira/UM 等服务均采用单例结构保存状态（属性、副服务 `Identity`、信号量、线程 ID 等）。
- **属性同步**：大量参数与 `Property` 服务绑定，改变属性后 Cast 服务会即时生效。
- **网络协同**：所有需要 P2P/AirP2P 的服务都会与 NetMgr 配合，启动前先切换网络，结束后恢复。
- **AV/Display 交互**：播放视频时统一通过 AV 服务创建/销毁 session，使用 DisplayMgr 设置缩放、翻转；首帧/播放状态通过通知反馈。
- **HID 协同**：CastHid 作为统一输入入口，Air/Mira/UM/iCar 等根据具体场景选择通道及事件回调。
- **线程与同步**：多处使用信号量（如 `startPlaySem`、`stopPlaySem`）、互斥锁（设备列表、实例状态）确保线程安全。

## 14. 常见问题与排查

- **服务冲突**：确保在启动某个投屏服务前，通过 CastScene 或业务逻辑停止其他服务，避免资源争用。
- **网络模式切换失败**：关注 NetMgr 通知（如 `AIRP2P_*`、`P2P_*`），若返回异常，需要重试或提示用户检查网络。
- **媒体播放异常**：`MEDIA_STATE_UNSUPPORT_FORMAT`、`READ_TIMEOUT` 等通知应映射到 UI，必要时回退到兼容模式。
- **HID 输入无响应**：确认 `SET_VIDEO_INFO` 参数与当前画面一致，同时检查 HID 通道是否正确（USB/BLE/UIBC）。
- **UM OTA 升级**：根据 `saveType` 选择保存方式；下载完成后务必释放 `saveBuff` 或关闭文件句柄。
- **iCar 授权失败**：关注 `AUTH_FAIL`/`IDENT_FAIL` 通知，引导用户重新认证或检查 USB 连接。

通过以上文档，可快速了解 Cast 模块的整体架构及各子服务的使用方式。根据实际业务需求组合消息与通知，便能完成 AirCast、DLNA、DIAL、Miracast、USBMirror、iCar 等多种投屏/协同场景。


