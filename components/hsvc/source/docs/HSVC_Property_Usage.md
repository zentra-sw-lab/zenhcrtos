# HSVC Property 服务使用指南

## 0. 文档编写经验要点回顾

- 先明确模块职责、依赖组件与生命周期，再核对是否存在 SAMGR 会话管理。
- 整理消息 ID、数据结构与通知主题，按业务领域分组，说明参数含义和返回值。
- 提供 C / C++ API 列表与示例，帮助调用者快速集成；同时强调常见陷阱和资源释放方式。
- 结合源码总结关键实现（缓存、持久化、线程、安全性）与跨模块协作关系。
- 对异步通知或回调，清晰描述载荷结构、触发时机和处理建议，提醒订阅和复制数据。

## 1. 功能概述

`HSVC_PROPERTY_SERVICE` 是系统的统一属性存取中心，覆盖音频、显示、网络、投屏、蓝牙、系统参数等多种配置，负责：

- 在非易失性存储（`hudi_persistentmem`）中维护 name/value 键值对。
- 提供高阶 `Set*/Get*` 消息，隐藏底层存储格式和默认值。
- 在属性变化时向 `TOPIC_HSVC_PROPERTY_NOTIFY` 发布通知，驱动 `AudioMgr`、`DisplayMgr`、`Cast` 等模块同步配置。
- 支持工厂复位、全局保存（`SAVE`）和自定义键值存取（`GET/PUT`）。

服务为全局单例，不维护会话；所有客户端共享同一内存缓存结构。

## 2. 体系结构与依赖

- `hudi_persistentmem`：底层键值存储接口，所有属性最终写入持久化区域。
- `hudi_display/hudi_screen`：用于读取/设置显示相关默认值（色彩、缩放、画中画等）。
- `Property` 内部维护多份结构体缓存（Audio/Display/System/Net/Cast/Bt/App），以旧值/新值对比方式减少重复写入。
- `DefaultProperty` 保存工厂默认值，用于 `HSVC_PROPERTY_MSG_FACTORY_RESET`。
- 通知通过 `SAMGR_Publish` 或 `SAMGR_PublishDirect` 发出，`notify.msgType` 与触发消息一致。

## 3. 会话管理

- 无 session 概念，`msg->msgValue` 未使用。
- 多客户端并发调用时依赖内部互斥锁（如 Wi-Fi 列表、Cast 配置）保持一致性。
- `HSVC_PROPERTY_MSG_SAVE` 会遍历各子模块 diff 并刷新至持久化存储。

## 4. C 接口

头文件：`include/hsvc_property.h`

### 4.1 通用键值操作

| 消息 | 描述 | 数据 |
| --- | --- | --- |
| `HSVC_PROPERTY_MSG_PUT` | 写入任意键值对 | `HsvcPropertyPutReq` |
| `HSVC_PROPERTY_MSG_GET` | 读取键值对 | `HsvcPropertyGetReq`，响应 `HsvcPropertyGetResp` |
| `HSVC_PROPERTY_MSG_SAVE` | 将缓存变更刷入持久化存储 | `NULL` |
| `HSVC_PROPERTY_MSG_FACTORY_RESET` | 恢复所有属性至默认值 | `NULL` |

### 4.2 领域分类

为便于查找，以下列出主要功能类别及常用消息。所有 `Set*` 消息通常接受标量（`msg->data` 为整数或布尔），结构化数据会传入对应结构体。`Get*` 消息大多返回 `int` 或通过响应指针返还结构体。

- **音频 (`AudioProperty`)**
  - 输出设备/数字格式/音量 (`SET/GET_AUDIO_OUTPUT_*`)
  - 左右平衡、EQ、双音频参数 (`HsvcPropertyEqParam`, `HsvcPropertyTwoToneParam`)
- **显示 (`DisplayProperty`)**
  - 亮度、对比度、色彩、色温、CVBS 增益 (`SET/GET_DISPLAY_*`)
  - 系统缩放/纵横比、AV 纵横比、梯形矫正
  - 工厂模式（PQ on/off、动态对比度、各通道 factory 参数）
  - 多屏/多显示配置 (`HsvcMultiDisCfg`、`HsvcMultiDisSrc`)
- **系统 (`SystemProperty`)**
  - 语言、翻转模式、自动休眠、菜单显示时间
  - LCD 背光、TV 类型、AirP2P 使能
  - 设备名 (`HSVC_PROPERTY_MSG_GET/SET_DEV_NAME`)
  - 产品 ID / 固件版本（只读）
- **网络 (`NetProperty`)**
  - Wi-Fi On/Off (`GET/SET_WIFI_ONOFF`)
  - Wi-Fi 参数 (`HsvcPropertyWifiParam`)
- **投屏 (`CastProperty`)**
  - AirCast 模式、镜像模式/旋转/全屏/自动旋转
  - 浏览器语言、HID 控制设备/通道
  - AirP2P 频道/切换模式/PIN
- **蓝牙 (`BtProperty`)**
  - 开关、已保存设备列表 (`HsvcPropertyBtParam`)、视频延迟
- **应用 (`AppProperty`)**
  - Screen ID、HDMI Rx 端口

完整消息枚举见 `HsvcPropertyMsgType`，可按名称快速定位用途。

### 4.3 数据结构

- `HsvcPropertyPutReq/HsvcPropertyGetReq`：通用键值操作。
- `HsvcPropertyNotifyTopic`：通知载体，`msgType` 对应触发消息，`value`/`eqParam`/`wifiParam` 等联合字段承载数据。
- `HsvcPropertyEqParam`、`HsvcPropertyTwoToneParam`、`HsvcPropertyWifiParam`、`HsvcMultiDisCfg`、`HsvcPropertyScaleParam` 等封装复杂参数。

## 5. 通知机制

主题：`TOPIC_HSVC_PROPERTY_NOTIFY`

`HsvcPropertyNotifyTopic` 结构：

```c
typedef struct {
    HsvcPropertyMsgType msgType;
    union {
        char devName[32];
        unsigned int value;
        HsvcPropertyDisArea disArea;
        HsvcPropertyEqParam eqParam;
        HsvcPropertyWifiParam wifiParam;
        HsvcPropertyScaleParam scaleParam;
        HsvcPropertyTwoToneParam twoToneParam;
        HsvcPropertyDisFactoryParam factoryVideoParma;
        HsvcMultiDisInfo disInfo;
    };
} HsvcPropertyNotifyTopic;
```

常见触发场景：

| `msgType` | 联合字段 | 备注 |
| --- | --- | --- |
| `HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_*` | `value` 或 `eqParam/twoToneParam` | 音频相关变化 |
| `HSVC_PROPERTY_MSG_SET_DISPLAY_*` | `value` 或 `disInfo` | 显示、PQ、梯形、缩放等 |
| `HSVC_PROPERTY_MSG_SET_SYSTEM_*` | `value` 或 `scaleParam` | 翻转、语言、设备名 |
| `HSVC_PROPERTY_MSG_SET_WIFI_PARAM` | `wifiParam` | Wi-Fi 保存/更新 |
| `HSVC_PROPERTY_MSG_SET_CAST_*` | `value` | 投屏配置 |
| `HSVC_PROPERTY_MSG_SET_BT_*` | `value` | 蓝牙参数 |

订阅者应根据 `msgType` 解析对应字段，并及时缓存或调用硬件控制接口。

## 6. C 端调用示例

### 6.1 通用键值

```c
#include <samgr/samgr_lite.h>
#include <hsvc_property.h>
#include <stdio.h>

void PropertyClient(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);

    const char *key = "custom.key";
    const char *val = "hello";
    size_t len = sizeof(HsvcPropertyPutReq) + strlen(val) + 1;
    HsvcPropertyPutReq *put = (HsvcPropertyPutReq *)malloc(len);
    memset(put, 0, len);
    strncpy(put->name, key, HSVC_PROPERTY_MAX_NAME_LEN);
    put->nameLen = strlen(key) + 1;
    put->valueLen = strlen(val) + 1;
    strncpy(put->value, val, put->valueLen);

    Request req = { .msgId = HSVC_PROPERTY_MSG_PUT, .data = put, .len = len };
    SAMGR_SendRequestSync(&id, &req, NULL);

    HsvcPropertyGetReq getReq = {0};
    strncpy(getReq.name, key, HSVC_PROPERTY_MAX_NAME_LEN);
    getReq.nameLen = strlen(key) + 1;
    Request get = { .msgId = HSVC_PROPERTY_MSG_GET, .data = &getReq, .len = sizeof(getReq) };
    Response resp = {0};
    SAMGR_SendRequestSync(&id, &get, &resp);
    if (resp.data) {
        HsvcPropertyGetResp *valResp = (HsvcPropertyGetResp *)resp.data;
        printf("property=%s\n", valResp->value);
    }
}
```

### 6.2 设置音量并监听通知

```c
static void PropertyNotify(Consumer *consumer, const Topic *topic, const Request *request)
{
    (void)consumer;
    (void)topic;
    const HsvcPropertyNotifyTopic *notify = (const HsvcPropertyNotifyTopic *)request->data;
    if (notify->msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME
        || notify->msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME) {
        printf("volume changed to %u\n", notify->value);
    }
}

void SetVolume(unsigned char volume)
{
    Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
    Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = PropertyNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    Request req = { .msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME, .data = (void *)(uintptr_t)volume };
    SAMGR_SendRequestSync(&id, &req, NULL);
}
```

## 7. C++ API（`HSVC::PropertyApi*` 系列）

头文件：`api/include/hsvc_property_api.hpp`  
实现：`api/hsvc_property_api.cpp`

### 7.1 公共接口

| 类 | 说明 |
| --- | --- |
| `PropertyApiCommon` | 提供 `PutProperty`、`GetProperty`、`SaveAll`、`FactoryReset` 基础操作 |
| `AudioPropertyApi` | 包装音频相关 `Set/Get` 消息 |
| `DisplayPropertyApi` | 包装显示与多屏配置 |
| `SystemPropertyApi` | 系统语言、翻转、背光、固件信息 |
| `CastPropertyApi` | 投屏模式、旋转、语言、AirP2P 参数 |
| `NetPropertyApi` | Wi-Fi 参数与开关 |
| `BtPropertyApi` | 蓝牙开关、已配对列表、延迟 |
| `AppPropertyApi` | Screen ID、HDMI 端口等应用参数 |

### 7.2 使用示例

```c++
#include <hsvc_property_api.hpp>
#include <samgr/samgr_lite.h>
#include <cstdio>

using namespace HSVC;

void PropertyCppDemo()
{
    AudioPropertyApi audio;
    audio.SetAudioOutputVolume(45);
    printf("volume=%u\n", audio.GetAudioOutputVolume());

    SystemPropertyApi system;
    std::vector<char> productId;
    if (system.GetSystemProductId(productId) == 0) {
        printf("product id=%s\n", productId.data());
    }

    NetPropertyApi net;
    HsvcPropertyWifiParam wifi{};
    if (net.GetWifiParam(wifi) == 0) {
        printf("saved AP num=%u\n", wifi.apNum);
    }

    PropertyApiCommon common;
    common.SaveAll(); // 刷新所有修改
}
```

## 8. 内部实现要点

- **缓存双副本**：每类属性维护 `prop`（当前持久化值）与 `propNew`（待保存值）。`Save*` 函数比较差异后写入 persistentmem，并用通知广播。
- **默认值加载**：启动时读取持久化存储；若不存在则写入默认值（工厂值），同时写回存储。
- **通知发布**：`PROP_SET_VAR_PUBLISH` 宏封装常见 `Set` 操作，更新静态变量并发布 `HsvcPropertyNotifyTopic`。多数通知只包含 `msgType` + `value`。
- **工厂复位**：`HSVC_PROPERTY_MSG_FACTORY_RESET` 将缓存重置为 `DefaultProperty`，并调用 `Save*` 覆盖所有键值。
- **键值保存**：`HSVC_PROPERTY_MSG_SAVE` 单独保存 `audio/display/net/cast/bt/app` 等模块内变更，避免频繁写闪存。
- **特定逻辑**：
  - Wi-Fi 参数：请求/保存时会同时更新 HostAP 配置。
  - 设备名、AirP2P PIN 修改后触发重启逻辑（在 HttpdMgr 等模块中调用）。
  - 复杂结构（EQ、TwoTone、Factory PQ 等）调用 `memcpy` 比对，以结构整体作为存储值。

## 9. 常见问题与建议

- **通知订阅**：音频/显示/投屏等模块应订阅 `TOPIC_HSVC_PROPERTY_NOTIFY` 同步配置，否则可能与持久化值不一致。
- **内存管理**：`HSVC_PROPERTY_MSG_GET` 返回的 `HsvcPropertyGetResp` 由服务端分配；在自定义 `SimpleRequest` 回调中需负责释放。
- **性能考虑**：避免高频调用 `SAVE`，服务会在必要时写入差异数据；可在批量改动后再统一保存。
- **键名长度**：自定义键名 (`PUT/GET`) 不得超过 `HSVC_PROPERTY_MAX_NAME_LEN`（64 字节）。
- **C++ API 限制**：部分 `Get` 方法返回 `int`（例如浮点 zoom factor 被 reinterpret），使用时需注意类型转换。
- **跨模块协作**：修改 Wi-Fi、Cast、Audio、Display 等属性，需确保对应服务同时更新硬件状态；例如 HttpdMgr 更新热点信息后要触发系统重启。
- **工厂复位**：调用 `FactoryReset` 会重置所有属性，应提示用户并确保重要配置备份。

Property 服务为系统配置的核心，理解其消息与通知机制有助于在多模块间共享一致的参数状态。正确使用键值接口、分领域 `Set/Get` 消息及通知订阅，可确保属性变更持久可靠。 


