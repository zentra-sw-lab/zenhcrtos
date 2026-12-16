# HSVC HdmiTx 服务使用指南

## 0. 文档编写经验要点回顾

- 开始前先梳理模块职责、依赖和资源生命周期，并明确是否使用 SAMGR 会话。
- 逐条列出消息 ID、结构体、通知主题及其数据含义，补充处理建议。
- C/C++ API 章节需要表格化列出方法及参数意义，并配套示例代码。
- 结合源码总结内部流程（线程、事件注册、属性交互等）和风险点，给出应对建议。
- 对异步机制（通知、回调、工作队列）及时提示业务层的使用方式。

## 1. 功能概述

`HSVC_HDMITX_SERVICE` 实现 HDMI 输出（Tx）控制，主要能力：

- 根据应用请求设置 TV 显示模式（Auto、480P、576P、720P、2K、4K）。
- 读取 EDID 自动选择最匹配的显示模式，并与显示服务协同切换。
- 支持双输出场景（HDMI + CVBS/VGA），自动管理 DAC 注册。
- 监听 HDMI 插拔及 EDID 就绪事件，并在就绪时重新设置 TV 系统。
- 将设置结果持久化到 `Property` 服务，保持系统和用户偏好一致。
- 发布 `TOPIC_HSVC_HDMITX_NOTIFY` 通知，告知其他模块 TV 模式已更新。

服务为全局单例，不维护 session，上层无需创建会话即可发送消息。

## 2. 运行前提

- 需要驱动层提供 `hudi_hdmi`、`hudi_display`、`hudi_sysnotify`、`hudi_gpio` 等接口。
- 设备树需正确配置 `de-engine` 的 `dual-output`、`vga-output`、`cvbs-output` 等属性，以便自动识别 DAC 类型。
- `Property` 服务应开启，支持 `HSVC_PROPERTY_MSG_*` 消息读取/保存显示参数。
- HDMI 芯片需在上电时可正确读取 EDID；若硬件未准备就绪，服务会尝试重试。

## 3. C 接口

头文件：`include/hsvc_hdmitx.h`

### 3.1 消息

| 消息 | 说明 |
| --- | --- |
| `HSVC_HDMITX_MSG_SET_TV_MODE` | 设置 TV 模式，`msg->data` 为 `HsvcHdmiTxTvMode` 枚举 |

服务未定义其他消息，所有控制通过上述命令完成。`msgValue` 不使用，无 session。

### 3.2 通知主题

主题：`TOPIC_HSVC_HDMITX_NOTIFY`

载荷：`HsvcHdmiTxNotifyTopic`

| 字段 | 说明 |
| --- | --- |
| `msgType` | 当前仅使用 `HSVC_HDMITX_MSG_SET_TV_MODE` |
| `value` | 传递显示类型（`disType`），供订阅方感知输出层变更 |

## 4. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_hdmitx.h>
#include <stdio.h>

static void HdmiTxNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    const HsvcHdmiTxNotifyTopic *notify = (const HsvcHdmiTxNotifyTopic *)request->data;
    printf("[HdmiTx notify] msgType=%d value=%u\n", notify->msgType, notify->value);
}

void HdmiTxClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_HDMITX_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_HDMITX_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = HdmiTxNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request req = {
        .msgId = HSVC_HDMITX_MSG_SET_TV_MODE,
        .data = (void *)HSVC_HDMITX_TVMODE_4K,
    };
    SAMGR_SendRequestSync(&id, &req, NULL);
}
```

## 5. C++ API（`HSVC::HdmiTxApi`）

头文件：`api/include/hsvc_hdmitx_api.hpp`  
实现：`api/hsvc_hdmitx_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `HdmiTxApi()` | 构造函数 | 获取服务 `Identity` |
| `int SetTvMode(HsvcHdmiTxTvMode tvMode)` | `0` 成功，负值失败 | 发送 `HSVC_HDMITX_MSG_SET_TV_MODE` 请求 |

### 5.1 使用示例

```c++
#include <hsvc_hdmitx_api.hpp>
#include <cstdio>

using namespace HSVC;

void HdmiTxCppDemo()
{
    HdmiTxApi hdmitx;
    if (hdmitx.SetTvMode(HSVC_HDMITX_TVMODE_2K) != 0) {
        printf("set tv mode failed\n");
    }
}
```

## 6. 内部实现要点

- **全局状态 `g_hdmiTxInfo`**：记录插拔状态、当前/历史 TV 模式、EDID 信息、显示类型、DAC 类型等。所有设置操作在互斥锁保护下进行。
- **事件注册**：`HdmiTxRegisterEvent()` 注册 HDMI 插拔和 EDID 就绪通知，插入/拔出只更新 `plugIn` 标志；EDID 就绪会重新调用 `HdmiTxSetTvSys()`。
- **EDID 读取**：`HdmiTxReadEdid()` 打开 `hudi_hdmi`，循环读取 EDID，支持超时处理。若失败则回退到上次保存的 TV 类型。
- **模式选择**：
  - `AUTO`：根据 EDID 的 `best_tvsys` 自动选择。
  - 手动模式：若显示器支持该模式则直接使用，否则回退到最佳模式。
- **显示配置**：`HdmiTxDoTvSys()` 调用 `hudi_display_tvsys_set()` 切换显示输出。启用双输出时，会自动注销/注册 DAC 并为 SD 输出设置合适的制式。
- **属性同步**：与 `Property` 服务交互读取/保存用户设定 (`HSVC_PROPERTY_MSG_GET/SET_DISPLAY_TV_MODE`) 以及系统实际模式 (`HSVC_PROPERTY_MSG_GET/SET_SYSTEM_TV_TYPE`)，并在必要时调用 `HSVC_PROPERTY_MSG_SAVE`。
- **异步线程**：初次读取属性后通过 `SetTvSysStart()` 创建线程异步执行模式设置，确保初始化过程不阻塞。
- **会话说明**：服务未实现 `OPEN_SESSION`，调用无需管理 session，所有客户端共享全局状态。

## 7. 常见问题与建议

- **EDID 读取失败**：可能是硬件未准备好或线缆问题，可检查 `HDMITX_ERR_OPEN/GET_EDID`。服务会使用上次保存的 TV 类型作为兜底。
- **模式不被显示器支持**：`HdmiTxMatchTvSys()` 会检查 EDID 支持列表；若不兼容将自动回退到最佳模式，并在日志中给出提示。
- **双输出冲突**：切换模式时会重新注册 DAC，若存在外部占用需先释放。确保 `de-engine` 设备树配置正确。
- **频繁设置**：`settingFlag` 防止并发设置，业务层仍应避免高频调用。
- **通知消费**：订阅 `TOPIC_HSVC_HDMITX_NOTIFY` 后及时同步 UI 或其他组件的状态，例如更新显示模式指示。
- **属性持久化**：模式变更后服务会自动保存到 `Property`，如需覆盖默认行为可在属性服务中实现自定义策略。

HdmiTx 服务通过统一接口管理 HDMI 输出，自动处理 EDID、显示输出、属性同步等细节。按照上述流程调用，可在不同硬件平台上稳定地配置输出分辨率并保持与系统设置一致。 


