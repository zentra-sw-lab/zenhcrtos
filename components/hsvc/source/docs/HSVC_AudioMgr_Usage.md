# HSVC AudioMgr 服务使用指南

## 0. 文档编写经验要点回顾

- 先概述模块职责与核心能力，明确其与其他服务（如 Property、BT）的交互。
- 梳理 C 接口：列出消息、结构体、回调，以及如何与属性服务协同。
- 提供 C / C++ 调用示例，强调参数含义与返回值约定。
- 说明内部状态与自动机制（例如启动时拉取属性、通知订阅），帮助调用方理解副作用。
- 针对异步通知或联动机制，明确责任边界，避免混淆模块职责。

## 1. 功能概述

`HSVC_AUDIOMGR_SERVICE` 负责音频输出参数的统一管理，依托 `Property` 服务存取配置，并通过 `hudi_snd` 等底层接口实时调整硬件。主要特性：

- **属性同步**：启动时一次性读取音量、输出设备、EQ、左右平衡等属性，并注册 `TOPIC_HSVC_PROPERTY_NOTIFY` 以跟随属性更新。
- **多设备输出映射**：支持 I2S / SPDIF 等输出，自动将抽象的属性标志映射到硬件通道位图。
- **硬件操作封装**：统一调用 `hudi_snd_*` 控制音量、静音、左右平衡、EQ、双音调等功能，同时同步蓝牙音量（若 BT 服务存在）。
- **消息接口简单**：当前公开的 C 消息主要用于设置音量、静音、EQ 等；复杂配置依赖属性服务触发。
- **无会话模式**：服务内部无 session 概念，所有请求直接作用于全局音频属性。

## 2. 与属性服务的协同

- 初始化阶段通过多次 `SAMGR_SendRequest` 读取属性值，最终调用 `SetPropertyToDevice()` 写回硬件。
- 订阅 `TOPIC_HSVC_PROPERTY_NOTIFY`，当属性服务更新音频相关参数时自动执行相应的 `Set*` 函数。
- AudioMgr 自身不保存到持久化存储，属性值的持久化由 `Property` 服务负责。

## 3. C 接口概览

头文件：`include/hsvc_audio_mgr.h`

### 3.1 消息 ID

| 消息 | 说明 |
| --- | --- |
| `HSVC_AUDIOMGR_MSG_SET_DIGITAL_OUTPUT_FORMAT` | 设置数字输出格式（PCM / RAW 等），同步属性 `HSVC_PROPERTY_MSG_SET_AUDIO_DIGITAL_OUTPUT_FORMAT` |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_VOLUME` | 设置音量值（0-100），会调用 `hudi_snd_volume_set` 并同步 BT 音量 |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE` | 设置静音（1 静音 / 0 取消），内部先设置音量再调用 `hudi_snd_mute_set` |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_DUPLICATE_MODE` | 配置输出镜像模式（多路输出的同步控制） |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_LR_BALANCE_ONOFF` / `PARAM` | 打开/关闭左右声道平衡与设置平衡参数 |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_EQ_ONOFF` / `MODE` / `PARAM` | EQ 总开关、模式切换、参数设置 |
| `HSVC_AUDIOMGR_MSG_SET_OUTPUT_TWO_TONE_ONOFF` / `PARAM` | 双音调控制（低音/高音等） |

> 头文件列出了 `HSVC_AUDIOMGR_MSG_SET_OUTPUT_DRC_PARAM`，但当前实现暂未覆盖，调用需谨慎或自行扩展。

### 3.2 结构体

AudioMgr 服务本身未定义新的请求结构体，主要复用属性服务的类型：

- `HsvcPropertyEqParam` / `HsvcPropertyEqBandInfo`：EQ 参数集合。
- `HsvcPropertyTwoToneParam`：双音调参数。

调用消息时需传递对应结构体指针（如 `HSVC_AUDIOMGR_MSG_SET_OUTPUT_EQ_PARAM` 需要 `HsvcPropertyEqParam *`）。

### 3.3 通知机制

AudioMgr 本身不对外发布通知，配置变更依靠属性服务的通知机制。若业务需要监听音频参数变化，应订阅 `TOPIC_HSVC_PROPERTY_NOTIFY`。

## 4. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_audio_mgr.h>

void AudioSetVolume(unsigned int vol)
{
    Identity id = SAMGR_GetIdentity(HSVC_AUDIOMGR_SERVICE, NULL);
    Request req = {
        .msgId = HSVC_AUDIOMGR_MSG_SET_OUTPUT_VOLUME,
        .data = (void *)vol,
        .len = 0,
    };
    SAMGR_SendRequestSync(&id, &req, NULL);
}

void AudioMute(bool mute)
{
    Identity id = SAMGR_GetIdentity(HSVC_AUDIOMGR_SERVICE, NULL);
    Request req = {
        .msgId = HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE,
        .data = (void *)mute,
        .len = 0,
    };
    SAMGR_SendRequestSync(&id, &req, NULL);
}
```

注意：
- `SAMGR_SendRequestSync` 的响应返回值为硬件操作的返回码（0 成功，负数为错误码，如 `-ENODEV`）。
- volume / mute 会映射到所有启用的输出设备，并同步蓝牙音量（若蓝牙服务可用）。

## 5. C++ API (`HSVC::AudioMgrApi`)

头文件：`api/include/hsvc_audio_mgr_api.hpp`  
实现：`api/hsvc_audio_mgr_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int SetOutputMute(bool isMute)` | 0 成功 / 负数失败 | 调用 `HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE` 设置静音 |

当前 C++ 封装仅提供静音操作。如需其他能力，可参考 C 接口自行扩展。

### 5.1 示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_audio_mgr_api.hpp>
#include <cstdio>

using namespace HSVC;

void AudioCppDemo()
{
    AudioMgrApi api;
    if (api.SetOutputMute(true) != 0) {
        printf("mute failed\n");
    } else {
        printf("audio muted\n");
    }
}
```

## 6. 内部实现要点

- **全局属性缓存**：`g_prop` 保存当前音频属性，初始化及属性通知均更新该结构。
- **设备映射**：`MapOutputDevice()` 根据 `HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_*` 标志映射到 `AUDSINK_SND_DEVBIT_*`，并用于后续硬件操作。
- **蓝牙音量同步**：`SetVolume()` 和 `SetSndMute()` 在操作声卡后会调用 `HSVC_BT_MSG_SET_VOLUME` 同步蓝牙音量，避免音频不一致。
- **属性触发链**：属性服务更新 -> AudioMgr `PropertyNotifyCallback` -> 调用具体 `Set*` 函数 -> 写入硬件，确保系统各模块参数一致。
- **错误处理**：若 `hudi_snd_open` 失败返回 `-ENODEV`，调用方需根据返回码判定硬件状态。

## 7. 常见问题与建议

- **硬件未响应**：若返回 `-ENODEV`，检查音频输出设备是否存在或驱动是否加载；确认属性映射是否正确。
- **蓝牙音量不同步**：确保蓝牙服务已注册，且音量更改通过 AudioMgr 进行；否则 BT 子系统可能需要单独同步。
- **EQ/双音调未生效**：确认 `eqOnOff`、`twoToneOnOff` 已开启，并传入正确的 `HsvcPropertyEqParam` / `TwoToneParam`。
- **属性冲突**：若其他模块直接修改属性而未通过 AudioMgr，可能导致硬件状态不一致。建议统一使用 Property + AudioMgr 通道。
- **扩展消息**：若需要新增 DRC、音效等功能，可在消息 switch 中添加对应处理，并补充 API。

通过上述接口与机制，AudioMgr 提供了集中管理音频输出参数的能力，确保系统在多输出场景下保持一致的音频体验。结合属性服务与蓝牙模块，可实现跨模块的音量与音效协同。 


