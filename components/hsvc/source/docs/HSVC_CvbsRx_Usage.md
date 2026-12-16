# HSVC CvbsRx 服务使用指南

## 0. 文档编写经验要点回顾

- 概述模块职责，交代它与 Property、DisplayMgr、AudioMgr、BT 等服务的协同关系。
- 梳理消息、通知与结构体，说明每个调用的副作用（如开启音频路径、设定缩放）。
- 提供 C 示例展示典型启动/停止流程和通知订阅。
- 总结内部实现要点（全局句柄、音频路径、显示配置、训练流程）以及常见问题。
- 明确模块边界：CvbsRx 负责模拟信号采集与视觉/音频输出，上层负责 UI 和业务逻辑。

## 1. 功能概述

`HSVC_CVBSRX_SERVICE` 负责模拟视频输入（CVBS）接收，包括：

- 控制 TV 解码器（训练、启动/停止、检测插拔）。
- 设置显示输出参数：翻转、缩放、多屏模式等，与 `DisplayMgr` 服务协同。
- 管理音频路径：通过 `hudi_snd_i2si`/`i2so` 建立 CVBS → ADC → I2S → 扬声器的链路。
- 与 Property/BT 协同：读取/保存增益、音量、Bt 音量同步等。
- 发布 `CVBSRX` 通知：插件/拔出、训练成功/失败等事件。

服务内部使用全局结构与句柄管理 CVBS 设备、音频接口及显示配置信息；互斥锁和信号量确保操作线程安全。

## 2. 初始化与依赖

- **硬件句柄**：打开 `hudi_cvbsrx`（视频）、`hudi_snd_i2si`（音频输入）、`hudi_snd`（音频输出）。
- **服务依赖**：
  - `DisplayMgr`：获取翻转/缩放参数，设置显示矩形。
  - `Property`：读取 CVBS 增益、系统音量，并保存训练 DC 值。
  - `BT`：同步蓝牙音量，确保音频输出一致。
- **全局配置**：默认电视制式 `TV_NTSC`，支持通过属性修改；多屏呈现使用 `HsvcMultiDisSetting`。
- **训练流程**：`HSVC_CVBSRX_MSG_TRAINING` 控制自适应均衡，训练完成后可保存 DC 值。

## 3. C 接口概览

头文件：`include/hsvc_cvbsrx.h`

| 消息 | 说明 |
| --- | --- |
| `OPEN_SESSION` | 兼容入口，无实际 session 管理 |
| `START` / `STOP` | 启动/停止 CVBS 解码与音视频输出 |
| `TRAINING` | 触发 TV 解码器训练（自动增益/同步） |
| `GET_PLUGIN` | 查询当前插入状态（1 插入 / 0 拔出） |
| `GET_TV_DEC_STATUS` | 返回解码器状态码 |
| `SET_TRAINING_DC` / `GET_TRAINING_DC` | 写入/读取训练后的 DC 参数 |

参数 `HsvcCvbsRxInitArgs` 仅包含 `audioPath`（0 普通路径；1 走 I2S 自适应路径）。

## 4. 通知类型

通过 `TOPIC_HSVC_CVBSRX_NOTIFY` 派发 `HsvcCvbsRxNotifyTopic`：

| 类型 | 说明 / 附加信息 |
| --- | --- |
| `STATUS_PLUGIN` | 检测到 CVBS 插入（`value` 可扩展表示来源） |
| `STATUS_PLUGOUT` | 信号拔出 |
| `STATUS_TRAINING_OK` | 解码器训练成功 |
| `STATUS_TRAINING_FAIL` | 训练失败（可能信号弱或无源） |

业务层应根据通知刷新 UI 或重新启动训练。

## 5. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_cvbsrx.h>
#include <stdio.h>

static void CvbsNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    (void)consumer;
    (void)topic;
    const HsvcCvbsRxNotifyTopic *notify = (const HsvcCvbsRxNotifyTopic *)req->data;
    printf("[CVBS notify] type=%d value=%u\n", notify->status, notify->value);
}

void CvbsDemo(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);

    Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = CvbsNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    HsvcCvbsRxInitArgs args = { .audioPath = 1 };
    Request start = { .msgId = HSVC_CVBSRX_MSG_START, .data = &args, .len = sizeof(args) };
    SAMGR_SendRequestSync(&id, &start, NULL);

    // 执行训练
    Request train = { .msgId = HSVC_CVBSRX_MSG_TRAINING };
    SAMGR_SendRequestSync(&id, &train, NULL);
}
```

注意：`START` 会打开音频路径并设置显示；若 `audioPath` 为 1，会开启 I2SI→I2SO 链路并暂时静音，训练完成后恢复音量。

## 6. C++ API（`HSVC::CvbsRxApi`）

头文件：`api/include/hsvc_cvbsrx_api.hpp`  
实现：`api/hsvc_cvbsrx_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 兼容接口，记录 `sessionId`，方便与其他模块保持一致 |
| `int Start(HsvcCvbsRxInitArgs &args)` | `0` 成功 | 启动 CVBS 接收，初始化音频路径（`audioPath` 设置） |
| `int Stop()` | `0` 成功 | 停止 CVBS 解码与音频输出 |
| `int Training()` | `0` 成功 | 触发 TV 解码器训练 |
| `int IsPlugin()` | `1` 插入 / `0` 拔出 | 查询当前插拔状态 |
| `int GetTvDecStatus()` | 状态码 | 获取 TV 解码器状态 |
| `int SetTraningVal(int val)` | `0` 成功 | 设置训练得到的 DC 值 |
| `unsigned char GetTraningVal() const` | DC 值 | 读取已保存的 DC 参数 |

### 6.1 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_cvbsrx_api.hpp>
#include <cstdio>

using namespace HSVC;

void CvbsRxCppDemo()
{
    CvbsRxApi cvbs;
    cvbs.OpenSession(0); // 兼容接口，无实际 session 管理

    HsvcCvbsRxInitArgs args = { .audioPath = 1 };
    if (cvbs.Start(args) != 0) {
        printf("start cvbs failed\n");
        return;
    }
    cvbs.Training();

    if (cvbs.IsPlugin()) {
        printf("cvbs plugged, dc=%u\n", cvbs.GetTraningVal());
    }

    cvbs.Stop();
}
```

## 7. 内部实现要点

- **音频链路**：支持两种路径：
  - 直接输出（默认）。
  - ADC → I2SI → I2SO → Speaker（`audioPath = 1`）。启动时设置采样参数、静音、同步 BT 音量。
- **显示控制**：通过 `DisplayMgr` 获取翻转、缩放；根据多屏设置决定输出层（主屏/辅助屏）。
- **属性协同**：读取 CVBS 增益、系统音量；训练 DC、音量变更会写回 `Property`。
- **训练流程**：使用 `hudi_cvbsrx_training_start()` 等接口，完成后 `STATUS_TRAINING_OK` 通知；失败则通知 `TRAINING_FAIL`。
- **插拔检测**：引用 `hudi_sysnotify` 传达插拔事件，更新 `g_cvbsPlugin` 并发布通知。
- **资源管理**：`STOP` 会关闭 CVBS、音频句柄，恢复 Display 设置并停止音频链路。

## 8. 常见问题与排查

- **无视频/黑屏**：检查 `STATUS_PLUGIN` 是否触发；确认翻转/缩放参数与当前分辨率匹配；必要时重新训练。
- **音量异常**：`audioPath = 1` 启动时会静音，训练结束后调用 `hudi_snd_volume_set` 恢复；确保 BT 服务可用，否则蓝牙音量同步无效。
- **训练失败**：可能 CVBS 信号质量差；可重试或调整增益 (`HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_GAIN`)。
- **信号不稳定**：关注 `STATUS_PLUGOUT` 频繁触发，检查连接线或源设备。
- **多屏冲突**：若输出到辅助层（AUXP），需通过 `GetAuxLayerZoomScreen` 设置固定缩放范围，避免冲突。

通过上述接口与机制，CvbsRx 服务可稳定接收模拟电视信号、输出音画并与系统其它模块协同。上层可根据通知与状态实现自定义 UI 与业务逻辑，例如在 TV 模式下显示 AV 输入画面、提供重训和音量调节入口。 


