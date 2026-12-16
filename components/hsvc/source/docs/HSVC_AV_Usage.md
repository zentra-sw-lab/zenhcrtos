# HSVC AV 服务使用指南

本文档总结 AV 模块（`AV/av.c`）的核心能力、接口用法与事件通知，帮助开发者快速集成音视频/图片播放、转码与频谱分析等功能。

## 1. 功能概述

`HSVC_AV_SERVICE` 依托 `SAMGR` 会话，为每个客户端维护独立的 `AVSession`，围绕 `HCPlayer` 管理多媒体播放及图像转码。主要特性：

- 支持音频、视频、图片的播放、暂停、快进、轨道切换；可构建多画面播放（PBP/Multi-grid）。
- 支持单链接或双链接播放：可将视频和音频流来自不同 URI，适配网络点播的音视频分离场景。
- 可加载本地文件或通过自定义回调输入流数据，自动识别多字幕文件。
- 通过内置转码线程执行同步/异步截图，支持 JPG、BGRA、YUV 等格式。
- 暴露音频频谱采集、旋转、效果控制、缩放等高级能力。
- 支持多层显示：`initArgs.dis_layer` 可配置播放输出到主屏或辅助屏，实现双屏异显。
- 发布丰富的播放状态与错误通知，便于 UI 同步和异常处理。

## 2. 运行前提

- 构建时需启用 `HSVC_AV`；若需要异步截图，确保 `CONFIG_HSVC_AV_TRANSCODE_ASYNC_QUEUE_SIZE` 合理配置。
- 依赖 `hcplayer` 内核驱动、显示/音频设备节点（如 `/dev/dis`、`/dev/vidsink`、`/dev/sndC0i2so`）。
- 若需要外部字幕或图片转场效果，注意磁盘路径和配置文件的可访问性。

## 3. C 接口

头文件：`include/hsvc_av.h`

### 3.1 关键结构体

- `HsvcAvCreateReq`：创建/加载媒体的请求，包含主/副 URI、字幕偏移、媒体类型。
- `HsvcAvSetPlayerArgsReq`：播放器初始化参数，如显示区域、缓冲策略、音频禁用等。
- `HsvcAvStopReq`：停止时是否关闭视频层、填充黑场。
- `HsvcAvTranscodeReq/Resp`：截图参数与结果。
- `HsvcAvGet*Resp`：封装元数据（视频流、音轨、音乐 ID3、照片 EXIF 等）。
- `HsvcSpectrumArgs`：启动频谱采集的会话 ID、列数与刷新间隔。

### 3.2 消息 ID 概览

| 消息 | 说明 |
| --- | --- |
| `HSVC_AV_MSG_OPEN_SESSION` | 创建/复用会话，可附带 `HsvcAvSetPlayerArgsReq` 初始化 |
| `HSVC_AV_MSG_CREATE` / `CREATE_AND_PLAY` | 加载媒体（或同时开始播放）；会自动停止上一次播放 |
| `HSVC_AV_MSG_CREATE_LOCAL_AND_PLAY` | 使用回调读取数据的播放方式 |
| `HSVC_AV_MSG_PLAY/PAUSE/RESUME/STOP/SEEK` | 基本播放控制 |
| `HSVC_AV_MSG_SET_*_TRACK` | 切换音/视/字幕轨道 |
| `HSVC_AV_MSG_SET_PLAY_RATE` | 调整播放速度 |
| `HSVC_AV_MSG_GET_*` | 获取时长、位置、媒体流信息、照片/音乐元数据等 |
| `HSVC_AV_MSG_TRANSCODE_*` | 同步或异步图片转码，含优先级队列控制 |
| `HSVC_AV_MSG_SPECTRUM_*` | 启动/停止音频频谱采样 |
| `HSVC_AV_MSG_SET_EFFECT/DISPLAY_MODE/MULTI_GRID_MODE` | 设置相册效果、显示模式、九宫格配置 |
| `HSVC_AV_MSG_PHOTO_*` | 图片旋转与信息查询 |
| `HSVC_AV_MSG_SET_PLAYER_ARGS` | 运行时调整播放器参数 |
| `HSVC_AV_MSG_GET_ROTATE_TYPE`/`SET_RECT` | 查询旋转状态、设置显示区域 |
| `HSVC_AV_MSG_GET_LIST_IS_EMPTY` | 调试使用，查看是否存在活跃 session |

### 3.3 通知机制

服务通过 `TOPIC_HSVC_AV_NOTIFY` 发布状态，`HsvcAvNotifyTopic` 中包含：

- `sessionId`：对应会话。
- `notifyType`：详见下表。
- `mediaType`：当前媒体类型。
- `extraInfo`/`transcodeResponse`/`spectrum_data`/`subtt`：根据 `notifyType` 携带附加数据。

| `HCPlayer` 消息 | `HSVC_AV_NOTIFY_*` | 含义 / 附加信息 | 建议处理 |
| --- | --- | --- | --- |
| `HCPLAYER_MSG_STATE_EOS` | `STATE_EOS` | 媒体播放到结尾 | 自动跳转下一条或重播 |
| `HCPLAYER_MSG_STATE_TRICK_EOS` | `STATE_TRICK_EOS` | 快进到结尾 | 停止快进提示 |
| `HCPLAYER_MSG_STATE_TRICK_BOS` | `STATE_TRICK_BOS` | 快退到开头 | 停止快退提示 |
| `HCPLAYER_MSG_OPEN_FILE_FAILED` | `OPEN_FILE_FAILED` | 文件无法打开 | 检查路径/权限 |
| `HCPLAYER_MSG_ERR_UNDEFINED` | `ERR_UNDEFINED` | 未知错误 | 记录日志回退 |
| `HCPLAYER_MSG_UNSUPPORT_FORMAT` | `UNSUPPORT_FORMAT` | 整体格式不支持 | 提示用户 |
| `HCPLAYER_MSG_BUFFERING` | `BUFFERING` | `extraInfo` 为百分比 | 显示缓冲进度 |
| `HCPLAYER_MSG_STATE_PLAYING` | `STATE_PLAYING` | 进入播放态 | 同步播放按钮 |
| `HCPLAYER_MSG_STATE_PAUSED` | `STATE_PAUSED` | 进入暂停态 | 更新 UI |
| `HCPLAYER_MSG_STATE_READY` | `STATE_READY` | 解码器准备完毕 | 启用播放控件 |
| `HCPLAYER_MSG_READ_TIMEOUT` | `READ_TIMEOUT` | 读取超时 | 检查网络/设备 |
| `HCPLAYER_MSG_UNSUPPORT_ALL_AUDIO` | `UNSUPPORT_ALL_AUDIO` | 当前所有音轨不可用，`extraInfo` 带 codec | 切换或提示 |
| `HCPLAYER_MSG_UNSUPPORT_ALL_VIDEO` | `UNSUPPORT_ALL_VIDEO` | 所有视频轨不可用 | 提示/降级显示 |
| `HCPLAYER_MSG_UNSUPPORT_VIDEO_TYPE` | `UNSUPPORT_VIDEO_TYPE` | 特定视频轨不支持 | 记录 codec 并切换 |
| `HCPLAYER_MSG_UNSUPPORT_AUDIO_TYPE` | `UNSUPPORT_AUDIO_TYPE` | 特定音轨不支持 | 切换音轨 |
| `HCPLAYER_MSG_AUDIO_DECODE_ERR` | `AUDIO_DECODE_ERR` | 音频解码失败（内部尝试切轨） | 若仍失败提示 |
| `HCPLAYER_MSG_VIDEO_DECODE_ERR` | `VIDEO_DECODE_ERR` | 视频解码失败 | 回退或提示 |
| `HCPLAYER_MSG_HTTP_FORBIDDEN` | `HTTP_FORBIDDEN` | HTTP 403 | 重新鉴权或报错 |
| `HCPLAYER_MSG_FIRST_VIDEO_FRAME_DECODED` | `FIRST_VIDEO_FRAME_DECODED` | 首帧解码成功 | 统计首帧耗时 |
| `HCPLAYER_MSG_FIRST_VIDEO_FRAME_SHOWED` | `FIRST_VIDEO_FRAME_SHOWED` / `REPLAY_FIRST_VIDEO_FRAME_SHOWED` | 首帧显示（或重播时）`mediaType` 字段指示类型 | 用于 UI 切换或截图 |
| `HCPLAYER_MSG_FIRST_VIDEO_FRAME_TRANSCODED` | `FIRST_VIDEO_FRAME_TRANSCODED` | 首帧转码完成 | 可立即展示缩略图 |
| `HCPLAYER_MSG_TRANSCODE_DONE`（内部异步流程） | `TRANSCODE_ASYNC_FINISHED_ONE` | `transcodeResponse` 携带转码结果 | 更新缩略图/缓存 |
| `HCPLAYER_MSG_SUBTITLE_*` 回调 | `SUBTITLE_ON/OFF` | `subtt` 包含字幕文字或位图 | 更新字幕显示 |
| 频谱线程回调 | `SPECTRUM_GET_DATA_DONE` | `spectrum_data` 包含列数与数据 | 绘制频谱 |

> 以上事件全部异步触发，需在订阅 `TOPIC_HSVC_AV_NOTIFY` 后处理。除表格列出的通知外，服务在特定场景下还会发布 `HSVC_AV_NOTIFY_MEDIA_INFO_UPDATED` 等扩展事件（用于媒体信息刷新）。

### 3.4 C 端调用示例

```c
#include <samgr/samgr_lite.h>
#include <hsvc_av.h>

static void AvNotify(Consumer *consumer, const Topic *topic, const Request *req)
{
    const HsvcAvNotifyTopic *notify = (const HsvcAvNotifyTopic *)req->data;
    printf("[AV notify] session=%d type=%d\n", notify->sessionId, notify->notifyType);
}

int main(void)
{
    int32_t sessionId = SAMGR_CreateSession("av_client");
    Identity avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);

    // 订阅通知（可选）
    Topic topic = TOPIC_HSVC_AV_NOTIFY;
    Consumer consumer = { .identity = INVALID_IDENTITY, .Notify = AvNotify };
    SAMGR_SubscribeTopic(&topic, &consumer);

    // 打开会话
    Request openReq = {
        .msgId = HSVC_AV_MSG_OPEN_SESSION,
        .msgValue = sessionId,
    };
    SAMGR_SendRequestSync(&avId, &openReq, NULL);

    // 构造 Create 请求
    const char *uri = "/media/usb0/movie.mp4";
    uint32_t len = sizeof(HsvcAvCreateReq) + strlen(uri) + 1;
    HsvcAvCreateReq *createReq = (HsvcAvCreateReq *)malloc(len);
    memset(createReq, 0, len);
    createReq->mediaType = HSVC_AV_TYPE_VIDEO;
    createReq->offsetUri = sizeof(HsvcAvCreateReq);
    strcpy(createReq->buf, uri);

    Request create = {
        .msgId = HSVC_AV_MSG_CREATE_AND_PLAY,
        .msgValue = sessionId,
        .data = createReq,
        .len = (uint16_t)len,
    };
    SAMGR_SendRequestSync(&avId, &create, NULL);

    // 查询播放进度
    Request getPos = { .msgId = HSVC_AV_MSG_GET_POSITION, .msgValue = sessionId };
    SAMGR_SendRequestSync(&avId, &getPos, NULL);

    SAMGR_CloseSession(sessionId);
    free(createReq);
    return 0;
}
```

- `HSVC_AV_MSG_CREATE` 会在内部调用 `AVStop()`，自动释放上一次播放实例。
- `SAMGR_CloseSession()` 会触发 `OnSessionCloseAV()`：停止播放、释放转码线程、注销消息队列。

#### 双链接播放示例（音视频分离源）

当音频与视频位于不同地址时，可以通过 `uri` 和 `uri2nd` 同时传入，服务端会使用 `hcplayer_multi_create` 进行组合播放，非常适合网络点播场景：

```c
const char *videoUri = "http://vod.example.com/media/video.ts";
const char *audioUri = "http://vod.example.com/media/audio.aac";

uint32_t len = sizeof(HsvcAvCreateReq) + strlen(videoUri) + strlen(audioUri) + 2;
HsvcAvCreateReq *req = (HsvcAvCreateReq *)malloc(len);
memset(req, 0, len);
req->mediaType = HSVC_AV_TYPE_VIDEO;
req->offsetUri = sizeof(HsvcAvCreateReq);
req->offsetUri2nd = req->offsetUri + strlen(videoUri) + 1;
strcpy(req->buf, videoUri);                         // 主视频流
strcpy(req->buf + strlen(videoUri) + 1, audioUri);  // 辅助音频流

Request create = {
    .msgId = HSVC_AV_MSG_CREATE_AND_PLAY,
    .msgValue = sessionId,
    .data = req,
    .len = (uint16_t)len,
};
SAMGR_SendRequestSync(&avId, &create, NULL);
```

注意事项：
- `uri`（主链接）通常对应视频流，`uri2nd` 对应另一条音频或备用视频流；两者均需可同时访问。
- 多画面或画中画模式下，`SetPlayerArgs` 的 `multiSrc` 与 `SetMultiGridMode` 会影响显示布局。

## 4. C++ API（`HSVC::AvApi`）

头文件：`api/include/hsvc_av_api.hpp`  
实现：`api/hsvc_av_api.cpp`

### 4.1 常用方法

| 方法 | 返回值 | 说明 |
| --- | --- | --- |
| `int OpenSession(uint32 sessionId)` | `0` 成功 | 绑定 `SAMGR` 会话 |
| `int OpenSession(uint32 sessionId, HsvcAvSetPlayerArgsReq &args)` | `0` 成功 | 初始化自定义播放器参数 |
| `int Create(const char *uri, ...)` | `0` 成功 | 加载媒体，不自动播放 |
| `int CreateAndPlay(...)` | `0` 成功 | 加载并立即播放 |
| `int Play()/Pause()/Resume()/Stop()` | `0` 成功 | 基本控制 |
| `int Stop(const HsvcAvStopReq &args)` | `0` 成功 | 带关闭/填黑选项 |
| `int Seek(unsigned int seconds)` | `0` 成功 | 跳转到指定秒 |
| `int SetPlayRate(float rate)` | `0` 成功 | 设置播放倍率 |
| `int SetAudioTrack/SetVideoTrack/SetSubttTrack(int index)` | `0` 成功 | 切换轨道 |
| `unsigned int GetPosition/GetDuration()` | 当前进度/时长（秒） |
| `int GetRotateType()` | 当前旋转角度枚举 |
| `int GetAvInfo(GetAvInfoResult &out)` | `0` 成功 | 返回所有媒体流信息 |
| `int GetCurrentVideoInfo(HsvcAvInfo &info)` | `0` 成功 | 当前视频轨信息 |
| `int GetMusicMetaInfo/HsvcAvGetMusicMetaInfoResp &` | `0` 成功 | 获取 ID3 元数据 |
| `int GetPhotoMetaInfo(...)` | `0` 成功 | 读取 EXIF |
| `int GetPhotoInfo(...)` | `0` 成功 | 当前照片尺寸/时间 |
| `int GetAttachment(std::vector<unsigned char> &mjpg)` | `0` 成功 | 获取内嵌缩略图 |
| `int TranscodeSync(...)` | `0` 成功 | 同步截图，输出 `TranscodeResult` 与字节数据 |
| `int TranscodeAsync(...)` | `0` 成功 | 提交异步截图任务 |
| `int TranscodeAsyncWithPrio(...)` | `0` 成功 | 高优先级异步任务 |
| `int TranscodeAsyncSetQueueSize(int size)` | `0` 成功 | 调整任务队列容量 |
| `int TranscodeAsyncStop(void)` | `0` 成功 | 停止并清理转码线程 |
| `int SpectrumStart(int numCol, int refreshInterval)` | `0` 成功 | 启动频谱（列数/刷新间隔可选） |
| `int SpectrumStop(void)` | `0` 成功 | 停止频谱采集 |
| `int SetEffect/SetDisplayMode/SetMultiGridMode(...)` | `0` 成功 | 调整相片播放效果/布局 |
| `int PhotoClockwise/PhotoAntiClockwise(void)` | `0` 成功 | 图片旋转 |
| `int SetPlayerArgs(HsvcAvSetPlayerArgsReq &req)` | `0` 成功 | 运行时更新播放器参数 |
| `int GetlistIsEmpty(void)` | `0` or 非零 | 调试接口，判断是否有会话 |

### 4.2 参数说明

- `OpenSession(sessionId, args)`：  
  - `sessionId` 必须由 `SAMGR_CreateSession()` 获得；重复调用复用同一上下文。  
  - `args` 根据业务调整显示区域、缓冲策略、音频禁用等，结构内部会被复制；无需保持原指针。

- `Create(uri, numSubtt, subtt, uri2nd, avType)`：  
  - `uri`：主媒体绝对路径或 URL；  
  - `numSubtt` / `subtt`：外部字幕文件列表（最多 10 个），不需要可传 0 和 `nullptr`；  
  - `uri2nd`：第二视频源，配合画中画/多画面使用；  
  - `avType`：媒体类型，用于通知和 UI 显示。  
  每次调用会自动停止上一段播放并释放旧播放器。

- `Stop(const HsvcAvStopReq &args)`：  
  - `closeVp`：1 表示关闭视频层（避免残影）；  
  - `fillBlack`：1 表示停止后填充黑场；  
  若无需特殊处理，可调用无参 `Stop()`。

- `TranscodeSync/TranscodeAsync`：  
  - `HsvcAvTranscodeReq`：`uri`、`width/height`、`timePos`（秒）、`mode`（拉伸模式）、`format`（输出格式）、`opaque`（回传标识）。  
  - 同步接口会在返回时填充 `TranscodeResult` 并复制输出字节到 `std::vector<unsigned char>`。  
  - 异步接口完成后通过 `HSVC_AV_NOTIFY_TRANSCODE_ASYNC_FINISHED_ONE` 通知，`opaque` 用于区分任务。

- `SpectrumStart(numCol, refreshInterval)`：  
  - `numCol`：频谱柱状数量；  
  - `refreshInterval`：刷新间隔（毫秒，最小建议 50~100ms）。  
  - 对 APE 等音频会自动加倍间隔以降低压力。

- `SetEffect` / `SetDisplayMode` / `SetMultiGridMode`：基于 `HsvcPhotoEffectType`、`HsvcPhotoDisplayMode`、`HsvcPhotoMultiGridMode` 枚举设置相册展示效果；在播放图片时生效。

- `GetAvInfoResult::avInfo`：顺序为视频、音频、字幕；每项含编码类型、语言、分辨率/声道等信息，可用于生成轨道选择 UI。

### 4.3 使用示例

```c++
#include <samgr/samgr_lite.h>
#include <hsvc_av_api.hpp>
#include <iostream>

using namespace HSVC;

void DemoAv()
{
    uint32_t sessionId = SAMGR_CreateSession("av_client");
    AvApi player;

    if (player.OpenSession(sessionId) != 0) {
        std::cerr << "open session failed\n";
        return;
    }

    if (player.CreateAndPlay("/media/usb0/movie.mp4") != 0) {
        std::cerr << "create failed\n";
        return;
    }

    auto duration = player.GetDuration();
    std::cout << "duration: " << duration << " seconds\n";

    AvApi::GetAvInfoResult info;
    if (player.GetAvInfo(info) == 0) {
        std::cout << "video tracks: " << info.numOfVideo << "\n";
    }

    player.SetPlayRate(1.5f);
    player.SetAudioTrack(0);

    player.Stop();
    SAMGR_CloseSession(sessionId);
}
```

#### 双链接播放示例（C++）

```c++
const char *videoUri = "http://vod.example.com/movie/video.m3u8";
const char *audioUri = "http://vod.example.com/movie/audio.m3u8";

if (player.Create(videoUri, 0, nullptr, audioUri, HSVC_AV_TYPE_VIDEO) != 0) {
    std::cerr << "create dual uri failed\n";
    return;
}
player.Play();
```

`Create(..., uri2nd, ...)` 会自动切换到多路播放模式，并共享同一消息/通知通道。

## 5. 资源管理与缓存策略

- 会话级资源：`AVOpenSession()` 为每个 `sessionId` 分配 `AVSession`，内部缓存 `HCPlayer`、字幕缓冲、图片备份等。  
- 列表清理：`Create()` 会在加载前自动调用 `AVStop()`，确保上一段媒体释放。  
- 转码线程：首次调用异步转码时创建工作线程，`TranscodeAsyncStop()` 或 `SAMGR_CloseSession()` 会终止并清空队列。  
- 会话关闭：`SAMGR_CloseSession()`（或异常中断）触发 `OnSessionCloseAV()` -> 停止播放、释放缓存、在最后一个会话退出时关闭消息线程。  
- 频谱线程：`SpectrumStart()` 会创建线程读取 `/dev/sndC0i2so`，`SpectrumStop()` 或 `SAMGR_CloseSession()` 会确保线程退出。

## 6. 常见问题与排查

- **播放失败**：通过 `HSVC_AV_NOTIFY_OPEN_FILE_FAILED` 或返回值确认路径、权限；注意网络媒体的鉴权。  
- **无首帧/黑屏**：监听 `HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED`，若未触发可能是解码格式不支持或 `SetPlayerArgs` 设置的区域不正确。  
- **异步截图未返回**：检查队列大小、`opaque` 是否重复；留意 `HSVC_AV_NOTIFY_TRANSCODE_ASYNC_FINISHED_ONE`。  
- **频谱卡死**：确认音频输出设备存在；APE 文件默认刷新间隔加倍，可适当调整参数。  
- **字幕乱码**：模块内部会尝试转换 UTF-8/ASS/GBK，仍异常时检查源字幕编码。  
- **资源残留**：确保 `Stop()` 后若需要关闭视频层，设置 `closeVp=1`；或在 `SAMGR_CloseSession()` 前显式停止播放。

通过以上接口与说明，可快速构建 AV 播放、截图、音频频谱等多媒体功能。如需扩展更多特性（自定义回调、消息订阅、显示同步），可继续阅读源码中对应实现。 


