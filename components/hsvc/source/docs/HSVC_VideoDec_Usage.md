# HSVC VideoDec 服务使用指南

## 0. 文档编写经验要点回顾

- 先明确模块职责、依赖服务与资源生命周期，再确认是否使用 SAMGR 会话或通知。
- 梳理消息与结构体，说明参数、返回值以及各模式的适用场景。
- 提供 C / C++ API 与示例，帮助快速集成；标识尚未实现或需注意的限制。
- 结合源码总结内部流程（显示参数获取、多屏配置、缓存更新等）与潜在风险。
- 若无通知机制，也需说明，并建议如何在业务层处理状态同步。

## 1. 功能概述

`HSVC_VDEC_SERVICE` 封装了视频解码器（`hudi_vdec`）的开关与 LOGO 播放功能，常用于在视频源缺失时显示品牌或占位画面。主要能力：

- 通过 `HSVC_VDEC_MSG_LOGO_ON` 播放内置或自定义 LOGO（H.264 码流），支持多种显示类型和 layer。
- 自动从 `Property`、`DisplayMgr` 获取多屏配置、翻转/缩放参数，并在 LOGO 显示期间保持与系统一致。
- 监听 `TOPIC_HSVC_DISPLAY_NOTIFY`，当翻转或缩放变化时重绘 LOGO。
- 支持用户自定义 LOGO 源（内存缓冲或文件路径），保留原始画面并在停止时恢复。

服务使用 SAMGR session 管理，每个会话可独立触发 LOGO 播放。当前仅支持 LOGO 显示场景，不包含通用视频解码播放接口。

## 2. 运行前提

- 需集成 `hudi_vdec`、`hudi_display`、`hudi_display_mgr`、`Property` 等依赖库。
- LOGO 文件路径默认从 `DEFAULT_LOGO_PATH` 下读取（可由 `BR2_PACKAGE_HSVC_VDEC_*` 配置覆盖）；在 RTOS 上会尝试挂载 `eromfs`。
- 用户自定义 LOGO 时需提供 H.264 ES 流（与 `HC_AVCODEC_ID_H264` 适配）；缓冲区需包含完整帧。
- 多屏（PBP/PIP）配置和显示翻转依赖 `Property` / `DisplayMgr` 的通知与查询接口。

## 3. 会话管理

- `HSVC_VDEC_MSG_OPEN_SESSION`：绑定会话并追踪 `sessionId`。`g_logoCfg` 为全局配置，目前服务未区分不同 session 的 LOGO，调用方需保证串行使用。
- 关闭 session 时（`OnSessionClose`）会自动调用 `VdecLogoOff` 恢复显示，并释放缓存。
- 同一时间只支持一个 LOGO 实例；重入或并发调用需要业务侧协调。

## 4. C 接口

头文件：`include/hsvc_vdec.h`

| 消息 | 描述 | 参数 (`msg->data`) |
| --- | --- | --- |
| `HSVC_VDEC_MSG_OPEN_SESSION` | 绑定会话 | `sessionId`（`msgValue`） |
| `HSVC_VDEC_MSG_LOGO_ON` | 启动 LOGO 播放 | `HsvcVdecLogoReq *` |
| `HSVC_VDEC_MSG_LOGO_OFF` | 停止 LOGO，`keepLogo` 决定是否保留最后帧 | `int`（0/1） |

`HsvcVdecLogoReq` 字段：

- `disType` / `disLayer`：目标显示类型与层（需与当前多屏配置匹配）。
- `logoType`：`HSVC_LOGO_TYPE_*`，选择默认 LOGO 或用户自定义。
- `buffer` / `length`：自定义 LOGO 数据缓冲（`logoType=USER_DEFINE` 时必选）。
- `filePath[]`：LOGO 文件路径（可选）；如果提供文件路径，将优先使用文件。

返回值：
- `LOGO_ON`：`0` 成功，负值表示失败（如文件不存在、解码器启动失败）。
- `LOGO_OFF`：`0` 成功，负值表示未开启或关闭错误。

## 5. 通知机制

- 服务未发布独立通知，LOGO 状态由调用方自行管理。
- 依赖 `DisplayMgr` 通知 (`TOPIC_HSVC_DISPLAY_NOTIFY`) 内部重绘 LOGO；若业务层需要感知 LOGO 状态，可在外部添加封装。

## 6. C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_vdec.h>
#include <stdio.h>

void VdecLogoDemo(void)
{
    Identity id = SAMGR_GetIdentity(HSVC_VDEC_SERVICE, NULL);
    int32_t sessionId = SAMGR_CreateSession("vdec_logo");

    Request open = { .msgId = HSVC_VDEC_MSG_OPEN_SESSION, .msgValue = sessionId };
    SAMGR_SendRequestSync(&id, &open, NULL);

    const char *logoPath = "/hcdemo_files/logo_cast_1920x1080.264";
    size_t reqLen = sizeof(HsvcVdecLogoReq) + strlen(logoPath) + 1;
    HsvcVdecLogoReq *req = (HsvcVdecLogoReq *)malloc(reqLen);
    memset(req, 0, reqLen);
    req->disType = HSVC_DIS_TYPE_HD;
    req->disLayer = HSVC_DIS_LAYER_MAIN;
    req->logoType = HSVC_LOGO_TYPE_USER_DEFINE;
    req->filePath[0] = '\0';
    strncpy(req->filePath, logoPath, strlen(logoPath));

    Request logoOn = { .msgId = HSVC_VDEC_MSG_LOGO_ON, .msgValue = sessionId, .data = req, .len = (uint16_t)reqLen };
    SAMGR_SendRequestSync(&id, &logoOn, NULL);

    sleep(5);

    Request logoOff = { .msgId = HSVC_VDEC_MSG_LOGO_OFF, .msgValue = sessionId, .data = (void *)0 };
    SAMGR_SendRequestSync(&id, &logoOff, NULL);

    SAMGR_CloseSession(sessionId);
}
```

注意事项：
- `logoType=USER_DEFINE` 时，若 `buffer` 和 `filePath` 同时提供，内部优先使用文件（需存在且可读）。
- LOGO 播放会自动备份原画面，停止时恢复；若 `keepLogo=1` 则保持最后帧。

## 7. C++ API（`HSVC::VdecApi`）

头文件：`api/include/hsvc_vdec_api.hpp`  
实现：`api/hsvc_vdec_api.cpp`

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 绑定 `sessionId`，后续 `LogoOn/LogoOff` 需在同一会话内调用 |
| `int LogoOn(HsvcVideoLogoType logoType, HsvcDisType disType, HsvcDisLayer disLayer)` | `0` 成功 | 播放默认 LOGO (`CAST_ENTRY`/`MUSIC`)，显示参数可选 |
| `int LogoOn(char *buffer, int length, HsvcDisType disType, HsvcDisLayer disLayer)` | `0` 成功 | 使用内存缓冲作为自定义 LOGO 数据 |
| `int LogoOn(char *logoFile, HsvcDisType disType, HsvcDisLayer disLayer)` | `0` 成功 | 使用文件路径作为 LOGO 源 |
| `int LogoOff(int keepLogo)` | `0` 成功 | 停止 LOGO，`keepLogo` 表示是否保留最后帧 |

### 7.1 使用示例

```c++
#include <hsvc_vdec_api.hpp>
#include <samgr/samgr_lite.h>
#include <cstdio>

using namespace HSVC;

void VdecCppDemo()
{
    uint32_t sessionId = SAMGR_CreateSession("vdec_cpp");
    VdecApi vdec;

    if (vdec.OpenSession(sessionId) != 0) {
        printf("open session failed\n");
        return;
    }

    // 播放内置 Cast 入口 LOGO
    vdec.LogoOn(HSVC_LOGO_TYPE_CAST_ENTRY, HSVC_DIS_TYPE_HD, HSVC_DIS_LAYER_MAIN);

    sleep(5);

    // 停止并恢复原画面
    vdec.LogoOff(0);
    SAMGR_CloseSession(sessionId);
}
```

对于自定义 LOGO，可选择 `LogoOn(buffer, length, ...)` 或 `LogoOn(logoFile, ...)`，调用后返回值应检查以确认解码器成功启动。结束播放时务必调用 `LogoOff` 并关闭 session。

## 8. 内部实现要点

- **全局配置 `g_logoCfg`**：保存当前 LOGO 设置、显示配置、多屏参数、缓冲区与解码句柄等。
- **显示参数同步**：
  - `GetDisplayMultiCfg()` 从 Property 读取多屏配置 (`HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG`)。
  - `VdecGetDisplayParam()` 通过 `DisplayMgr` 获取缩放 (`GET_SYSTEM_ZOOM`) 与翻转 (`GET_FLIP_PARAM`)。
  - 订阅 `TOPIC_HSVC_DISPLAY_NOTIFY`，在翻转/缩放变化时调用 `VdecLogoReDraw()` 重绘 LOGO。
- **解码器初始化**：`VdecLogoOpen()` 构建 `video_config`（H.264、KSHM 模式、旋转/镜像参数、多屏设置），调用 `hudi_vdec_open/start`。
- **数据输入**：`VdecLogoFeed()` 将 LOGO 码流封装成 `AvPktHd` 送入解码器；目前读取方式依赖 `VdecLogoOn()` 内部加载文件或缓冲。
- **显示备份**：`VdecLogoDisBackup()` / `VdecLogoDisBackupFree()` 用于保存/恢复原始画面，避免 LOGO 覆盖后显示异常。
- **文件挂载**：在 RTOS 环境若默认路径不存在，会尝试 `mount` `eromfs` 后再读取 LOGO 文件。
- **多屏适配**：根据 `HsvcMultiDisCfg` 设置 PBP/Multi-screen 参数，确保 LOGO 在目标屏幕显示。

## 9. 常见问题与建议

- **单实例限制**：全局 `g_logoCfg` 仅支持一个 LOGO 实例，多会话并行可能互相覆盖；建议在业务层串行调用。
- **LOGO 数据格式**：只支持 H.264 ES；若使用其他编码需扩展解码器配置。
- **缓冲区管理**：自定义 LOGO 时应确保 `buffer` 长度与 `length` 一致，且在 LOGO 播放结束后释放。
- **文件路径长度**：内部缓冲 `LOGO_FILE_LEN`（128 字节）；文件路径过长会被截断并导致打开失败。
- **DisplayMgr 依赖**：若 DisplayMgr 未启动或缩放/翻转参数异常，LOGO 可能显示不正确；需确保相关服务就绪。
- **多屏保留**：在多屏模式中 `keepLogo` 设置为 1 时，会备份当前画面并保持 LOGO；恢复原画面需显式调用 `LOGO_OFF`。
- **C++ 封装缺失**：若项目偏向 C++，可参考其他服务的 `BaseApi` 封装编写 `VdecApi`，以便统一接口风格。

VideoDec 服务主要负责 LOGO 显示，适用于开机、待机或投屏入口等场景。正确获取显示配置、提供合适的 LOGO 源，并在适当时停止播放，可确保界面过渡自然、状态一致。 


