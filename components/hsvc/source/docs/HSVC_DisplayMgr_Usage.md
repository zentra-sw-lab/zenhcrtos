# HSVC DisplayMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 明确模块职责与依赖，尤其是与 Property、AV、Cast、CvbsRx 等服务的协同。
- 梳理消息、通知、关键结构体以及调用后的副作用。
- 提供 C 示例展示典型调用流程；说明是否需要 SAMGR 会话。
- 总结内部实现要点（全局属性、翻转/缩放、PQ 配置、音量控制）及常见问题。
- 明确责任边界：DisplayMgr 负责底层显示与图像处理配置，上层负责 UI 与业务逻辑。

## 1. 功能与依赖概述

`HSVC_DISPLAY_MGR_SERVICE` 封装显示管线控制能力，主要职责：

- 控制显示输出开关、OSD 显示、屏幕翻转、缩放、PQ（亮度/对比度/色彩/锐度）参数。
- 维护系统显示属性缓存（`DisProperty`），同步 Property 服务的设置（例如预设模式、工厂参数、背光值等）。
- 为 AV、Cast、CvbsRx 等服务提供显示辅助能力：获取翻转、缩放配置，通知其它服务同步更新。
- 控制多屏渲染（主屏 / 辅助屏）、画面位置移动（zoom move）、投影仪模式等。
- 发布 `TOPIC_HSVC_DISPLAY_NOTIFY` 通知（翻转、缩放更新等），供其他模块监听。

**依赖组件**：`hudi_display`、`hudi_screen`、`hudi_pq`、`hudi_io`、`Property`、`BT`、`AV` 等。

**会话管理**：DisplayMgr 没有真正的会话上下文，`HSVC_DISPLAYMGR_MSG_OPEN_SESSION` 仅保留兼容接口，所有调用直接作用于全局显示属性。

## 2. 运行前提

- 构建时启用 `HSVC_DISPLAYMGR`；确保底层驱动 `/dev/fb0`、`hudi_display`、`hudi_screen` 等可用。
- 若使用 PQ、背光、投影模式等高级功能，需在 Property 中配置相应键值。
- 与 Cast / CvbsRx / AV 等协同场景下，请确认这些服务已正确获取 DisplayMgr 的显示配置。

## 3. C 接口

头文件：`include/hsvc_display_mgr.h`

### 3.1 常用消息

| 消息 | 说明 |
| --- | --- |
| `HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF` | 控制指定显示层开/关；内部根据 `disSetting` 决定是否对多个层同时操作 |
| `HSVC_DISPLAYMGR_MSG_SET_OSD_ONOFF` | 控制 OSD 显示 |
| `HSVC_DISPLAYMGR_MSG_SET_CONTRAST/BRIGHTNESS/COLOR/SHARPNESS/HUE` | 设置 PQ 参数并持久化 |
| `HSVC_DISPLAYMGR_MSG_SET_COLOR_TEMP` | 设置色温（工厂参数），调用 `SetDisplayPQ` |
| `HSVC_DISPLAYMGR_MSG_SET_FLIP_MODE` | 设置屏幕翻转模式，发布 `HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM` 通知 |
| `HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM` | 获取翻转参数（根据 HD/UHD 返回不同值） |
| `HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM` | 获取系统缩放区域 |
| `HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM` | 设置系统缩放（含 OSD 区域） |
| `HSVC_DISPLAYMGR_MSG_SET_SCREEN_COLOR` | 切换整屏纯色（调试/测试） |
| `HSVC_DISPLAYMGR_MSG_SET_FULL_COLOR_ONOFF` | 控制是否进入全屏纯色模式 |
| `HSVC_DISPLAYMGR_MSG_SET_DIS_MIRROR` | 设置投影仪/镜面模式 |
| `HSVC_DISPLAYMGR_MSG_SET_PQ_ENABLE` / `SET_PQ_FACTORY_PARAM` | 控制工厂 PQ 功能开关与参数 |
| `HSVC_DISPLAYMGR_MSG_GET_DIS_SETTING` / `SET_DIS_SETTING` | 读取/设置多屏显示配置（PBP 等） |
| `HSVC_DISPLAYMGR_MSG_SET_DIS_ASPECT` / `SET_DIS_ZOOM_MOVE` | 设置画面比例、移动窗口 |
| `HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT` | 控制背光亮度（并同步 Property） |
| `HSVC_DISPLAYMGR_MSG_SET_BLUETOOTH_MUTE` | 与 BT 服务协同控制 |
| `HSVC_DISPLAYMGR_MSG_SET_VIDEO_WINDOW` | 设置视频窗口位置/大小 |
| `HSVC_DISPLAYMGR_MSG_GET_SCREEN_RESOLUTION` | 获取当前分辨率 |
| `HSVC_DISPLAYMGR_MSG_SET_FACTORY_DEFAULT` | 恢复出厂参数 |
| `HSVC_DISPLAYMGR_MSG_SET_ACTIVE_MODE` | 设置活跃显示模式（投影仪/TV） |
| ... | 其他高级功能如颜色增强、动态对比度、全屏测试色等 |

所有消息直接作用于全局配置，不需要 sessionId。

### 3.2 结构体

- `HsvcDisplayMgrFlipParam`：翻转模式、镜像状态等。
- `HsvcZoomInfo` / `dis_zoom_t`：缩放区域，包含源区域与目标区域。
- `HsvcMultiDisSetting`：多屏（PBP）输出设置（模式、屏幕、输出层）。
- `HsvcDisplayMgrNotifyTopic`：通知载荷，包含翻转、缩放参数。
- `HsvcDisplayMgrSetFullColorReq`、`HsvcDisplayMgrSetBacklightReq` 等。

## 4. 通知机制

主题：`TOPIC_HSVC_DISPLAY_NOTIFY`

| 通知类型 | 含义 |
| --- | --- |
| `HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM` | 翻转参数更新，包含 HD/UHD 两份 `flipParam` |
| `HSVC_DISPLAYMGR_NOTIFY_SET_SYSTEM_ZOOM` | 系统缩放（含源/目标区域）发生变化 |
| `HSVC_DISPLAYMGR_NOTIFY_SET_PQ` / `SET_BACKLIGHT` 等 | PQ、背光等参数变化时通知 |

其他模块（AV、Cast、CvbsRx 等）订阅该主题，以同步调整自身显示配置。

## 5. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_display_mgr.h>
#include <stdio.h>

static void DisplayNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcDisplayMgrNotifyTopic *notify = (const HsvcDisplayMgrNotifyTopic *)req->data;
    printf("[Display notify] type=%d\n", notify->msgType);
}

void DisplayDemo(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_DISPLAY_MGR_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = DisplayNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    // 打开主屏
    Request onReq = { .msgId = HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF, .data = (void *)1 };
    SAMGR_SendRequestSync(&id, &onReq, NULL);

    // 设置翻转模式
    Request flipReq = { .msgId = HSVC_DISPLAYMGR_MSG_SET_FLIP_MODE, .data = (void *)HSVC_DISPLAY_FLIP_MODE_H_MIRROR };
    SAMGR_SendRequestSync(&id, &flipReq, NULL);
}
```

> 无需 `SAMGR_CreateSession`；所有操作直接作用于全局显示状态。

## 6. C++ API（`HSVC::DisMgrApi`）

头文件：`api/include/hsvc_display_mgr_api.hpp`  
实现：`api/hsvc_display_mgr_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 兼容接口，记录 `sessionId`（服务仍为全局模式） |
| `int SetDisplayOnoff(bool on)` / `SetOSDOnoff(bool on)` | `0` 成功 | 控制显示层 / OSD 开关 |
| `int SetContrast/Brightness/Color/Sharpness/Hue(uint32)` | `0` 成功 | 设置 PQ 参数并写入缓存 |
| `int SetColorTemp(void *tempData, uint32 length)` | `0` 成功 | 设置色温（需传入结构体数据） |
| `int SetFlipMode(uint8 flipMode)` | `0` 成功 | 设置翻转模式并发布通知 |
| `int GetFlipParam(HsvcDisplayMgrFlipParam &flipParam, HsvcDisType disType)` | `0` 成功 | 读取翻转参数（HD/UHD） |
| `int SetSystemZoom(float zoomFactor)` / `GetSystemZoom(HsvcZoomInfo &zoomInfo)` | `0` 成功 | 设置/获取系统缩放 |
| `int SetAspectMode(HsvcAspectMode mode)` | `0` 成功 | 设置显示比例 |
| `int ResetSystemScale()` / `ResetPlayerZoom()` | `0` 成功 | 恢复默认缩放参数 |
| `int SetPlayerZoom(float)` / `SetPlayerAspect(uint32)` / `GetPlayerAspect()` | 控制播放器缩放与比例 |
| `int SetPlayerArea(HsvcDisAreaParam &, HsvcPropertyDisArea &)` | `0` 成功 | 设置视频窗口并返回转换后的区域 |
| `int SetDisplayArea(HsvcZoomInfo &zoomInfo)` | `0` 成功 | 更新系统显示区域 |
| `int SetKeystone(HsvcKeystoneDir)` / `ResetKeystone()` | `0` 成功 | 梯形校正 |
| `int SetBackLight(uint32)` / `SetBackLightOnOff(bool)` | `0` 成功 | 控制背光亮度/开关 |
| `int PlayerZoomMove(HsvcDisZoomMoveDirect)` | `0` 成功 | 移动播放器缩放窗口 |
| `void SetScreenFullColor(int color)` | 无返回 | 设置全屏颜色（调试） |
| `int GetFbScale(HsvcFbScaleParam &fbScale)` | `0` 成功 | 获取 FB 缩放参数 |

### 6.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_display_mgr_api.hpp>
#include <cstdio>

using namespace HSVC;

void DisplayCppDemo()
{
    DisMgrApi disp;
    disp.OpenSession(0); // 兼容接口，DisplayMgr 仍为全局模式

    disp.SetDisplayOnoff(true);
    disp.SetContrast(50);

    HsvcDisplayMgrFlipParam flipParam = {};
    if (disp.GetFlipParam(flipParam) == 0) {
        printf("flip mode=%d rotate=%d mirror=%d\n",
               flipParam.flipMode, flipParam.rotateMode, flipParam.mirrorMode);
    }

    disp.SetFlipMode(HSVC_DISPLAY_FLIP_MODE_H_MIRROR);
    disp.SetSystemZoom(1.0f);
}
```

## 7. 内部实现要点

- **全局属性 `g_disProp`**：存储亮度、对比度、翻转、缩放、PBP、背光等所有显示参数；初始化流程从 Property 读取当前设置。
- **翻转/缩放**：调用 `ConvertSystemFlipMode`、`SetDisplayScale` 等辅助函数，必要时通知 AV/Cast 等模块更新。
- **PQ 控制**：使用 `hudi_pq`、`hudi_display_enhance_set` 设置动态对比度、色彩等；对于双输出模式同时配置 HD/UHD。
- **多屏输出**：通过 `HsvcMultiDisSetting` 操作 PBP 模式、屏幕选择、输出层；Cast/CvbsRx 等模块会读取该参数决定显示层。
- **音量/背光**：与 `Property`、`BT` 协同，同步系统音量、背光值，确保不同模块一致。
- **Zoom 移动**：通过 `ZoomMove` 结构保存当前位置/范围，支持上下左右移动画面窗口。
- **全屏纯色测试**：硬件寄存器操作 `HwFullScreenColorOpen/Close`，适用于出厂测试。
- **线程安全**：部分操作使用 mutex 保护；大部分函数一次性完成硬件调用，对并发要求不高。

## 8. 常见问题与排查

- **翻转/缩放无效**：确认订阅 `HSVC_DISPLAYMGR_NOTIFY_SET_*` 的模块同步更新；检查当前输出层和 PBP 配置是否冲突。
- **画面黑屏**：`SET_DISPLAY_ONOFF` 可能关闭了所有层；检查多屏模式是否关闭主屏。
- **PQ 设置无效**：确保底层 `hudi_pq` / `hudi_display` 接口可用，且对 UHD/HD 同时配置。
- **背光控制失败**：确认硬件支持背光调节；并确保 Property / IO 配置正确。
- **Zoom 移动越界**：`ZoomMove` 会限制移动范围；如仍异常请检查源图像尺寸或缩放比例。
- **Cast / AV 同步**：CastAir、CvbsRx、AV 等模块依赖 DisplayMgr 的翻转/缩放，若出现不同步需检查通知链是否正确发送/接收。

DisplayMgr 服务提供了丰富的显示管理能力并与系统多个模块协同。在使用时，请先明确当前显示模式（单屏/多屏、投影仪/TV）与层设置，再组合使用各消息完成期望的显示效果。 


