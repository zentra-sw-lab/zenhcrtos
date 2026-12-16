# HSVC 显示缩放流程说明

本文说明本地播放场景下的两级缩放：

- 视窗/系统缩放：缩放整个显示视窗，影响视频窗口和 OSD/UI 视窗。
- 播放缩放：在系统视窗基础上，对播放器画面继续做缩小、放大、比例适配。

需要特别区分两个坐标体系：

- 视频显示逻辑坐标：全屏通常按 `1920x1080` 表示，`src_area=1920x1080` 表示整个解码源，`dst_area=1920x1080` 表示视频输出目标全屏。
- OSD/UI 物理坐标：全屏按实际屏参表示，例如 LCD 是 `800x480`，UI framebuffer 会缩放到整个物理屏或系统缩放后的物理窗口。

## 1. 视窗/系统缩放

### 1.1 工作流程

设置页入口在 `components/applications/apps-hstudio-projector/source/app/actions_idd_setting_zoom.cpp` 的 `__action_zoom_on_click()`。

用户操作包括：

- `4 : 3`：设置系统显示比例为 `HSVC_DIS_TV_4_3`
- `16 : 9`：设置系统显示比例为 `HSVC_DIS_TV_16_9`
- 缩小：增加 `zoomout_cnt`，系统缩放因子为 `(100 - zoomout_cnt) / 100.0f`
- 放大：减少 `zoomout_cnt`
- Reset：重置系统缩放

当前设置页系统缩放因子主要是 `1.00` 到 `0.75`，也就是缩小整个视窗，不做大于 `1.0` 的系统放大。

```mermaid
flowchart TD
    A[设置页 __action_zoom_on_click] --> B{用户操作}
    B -->|4:3 / 16:9| C[DisplayPropertyApi::SetDisplaySystemDisAspect]
    B -->|Zoom out / in| D[DisplayPropertyApi::SetDisplaySystemZoomFactor]
    B -->|Reset| E[DisplayPropertyApi::ResetSystemScale]

    C --> F[Property 服务保存属性并发布通知]
    D --> F
    E --> F

    F --> G[DisplayMgr::DisplayPropertyNotifyCallback]
    G --> H[SetSystemZoom 计算系统视窗]
    H --> I[SetFbViewportScale 调整 OSD/UI framebuffer 视窗]
    H --> J[SetPlayerZoom 基于新系统视窗重算播放器区域]
    J --> K[PublishAspectZoomInfo 通知 AV]
    K --> L[AV 更新播放显示区域]
```

### 1.2 关键代码

应用层：

- `components/applications/apps-hstudio-projector/source/app/actions_idd_setting_zoom.cpp`
  - `__action_zoom_on_click()`
  - `action_setting_zoom_on_screen_unload()`

Property API：

- `components/hsvc/source/api/hsvc_property_api.cpp`
  - `DisplayPropertyApi::SetDisplaySystemDisAspect()`
  - `DisplayPropertyApi::SetDisplaySystemZoomFactor()`
  - `PropertyApiCommon::SaveAll()`

DisplayMgr：

- `components/hsvc/source/DisplayMgr/display_mgr.c`
  - `DisplayPropertyNotifyCallback()`
  - `SetSystemZoom()`
  - `SetFbViewportScale()`
  - `SetPlayerZoom()`
  - `SaveSystemScaleParam()`

几何计算：

- `components/hsvc/source/DisplayMgr/display_calculate.c`
  - `DisTvModeToRatio()`
  - `CalculateZoomArea()`
  - `SetRectAlign()`
  - `ConvertRealAreaToLogicalArea()`
  - `ConvertVerticalDisArea()`

### 1.3 SetSystemZoom 的职责

`SetSystemZoom()` 维护系统级显示窗口：

```text
sysDis.srcRect
sysDis.dstRect
sysDis.dstRectLogical
```

处理步骤：

1. 把 `srcRect` 和 `dstRect` 重置为原始全屏逻辑区域。
2. 根据系统比例 `sysDis.aspect` 得到目标比例。
3. 根据系统缩放因子 `sysDis.zoomFactor` 调用 `CalculateZoomArea()`。
4. 用 `SetRectAlign()` 把源区域和目标区域居中。
5. 对非 AUTO 系统比例，计算 `dstRectLogical`。
6. 调用 `SetFbViewportScale()` 更新 OSD/UI 的 framebuffer 视窗。
7. 构造 `dis_zoom_t`，必要时做竖屏坐标转换。
8. 保存系统缩放参数，用于开机 logo 等场景恢复。

系统缩放改变后，DisplayMgr 会立即调用 `SetPlayerZoom()`，让播放器区域也基于新的系统窗口重新计算。

### 1.4 系统缩放计算原理

系统比例转换：

```text
DIS_TV_AUTO -> 0，表示使用当前窗口比例
DIS_TV_16_9 -> 16 / 9
DIS_TV_4_3  -> 4 / 3
```

`CalculateZoomArea()` 的核心规则：

```text
zoomFactor <= 1.0:
    不裁剪 srcRect
    缩小 dstRect

zoomFactor > 1.0:
    裁剪 srcRect
    dstRect 通常保持目标窗口大小
```

系统缩放当前主要使用 `zoomFactor <= 1.0`。

横屏 LCD、视频逻辑全屏 `1920x1080`：

```text
curRatio = 1920 / 1080 = 1.7778
```

`16:9 + zoom=0.9`：

```text
targetRatio = 1.7778
dst.h = 1080 * 0.9 = 972
dst.w = 972 * 1.7778 = 1728
居中后 dst = 96,54,1728,972
```

`4:3 + zoom=1.0`：

```text
targetRatio = 1.3333
dst.h = 1080
dst.w = 1080 * 1.3333 = 1440
居中后 dst = 240,0,1440,1080
```

`4:3 + zoom=0.9`：

```text
dst.h = 1080 * 0.9 = 972
dst.w = 972 * 1.3333 = 1296
居中后 dst = 312,54,1296,972
```

### 1.5 OSD/UI 缩放

视频逻辑坐标通常按 `1920x1080` 表示，但 OSD/UI framebuffer 使用实际屏参。例如 LCD 物理分辨率为 `800x480` 时：

```text
UI 全屏 = 800x480
视频逻辑全屏 = 1920x1080
```

`SetFbViewportScale()` 的作用是把 UI framebuffer 缩放到系统视窗对应的物理屏区域。

典型过程：

1. 从 `prop->scr.area` 获取物理屏幕区域。
2. 按系统 `aspect/zoomFactor` 计算物理 viewport。
3. 经过 keystone 后得到最终 viewport。
4. 设置 `hcfb_scale_t`：

```text
h_div/v_div = OSD framebuffer 原始尺寸
h_mul/v_mul = viewport 目标尺寸
```

5. 通过 framebuffer ioctl 设置 scale 和 viewport。

因此系统缩放会同时影响：

- 视频输出区域
- OSD/UI 输出区域

但二者的全屏坐标基准不同。

### 1.6 LCD 横屏与竖屏

横屏 LCD：

```text
ScreenIsVertical() = false
系统视窗直接按横屏逻辑计算
OSD viewport 直接用物理屏宽高计算
```

竖屏 LCD：

```text
ScreenIsVertical() = true
先按横屏逻辑计算
再转换到竖屏坐标
```

`SetFbViewportScale()` 对竖屏 LCD 会先交换宽高，按横屏逻辑算出区域，再交换回物理坐标。

`SetSystemZoom()` 发给显示层前，会调用 `ConvertVerticalDisArea()` 转换 `src_area/dst_area`。

竖屏转换的原因是：内部缩放算法统一使用横屏逻辑坐标，实际输出到竖屏 LCD 时需要把逻辑区域映射到旋转后的物理坐标。

## 2. 播放缩放

### 2.1 工作流程

播放缩放入口在 `components/applications/apps-hstudio-projector/source/app/actions_idd_video.cpp` 的 `__action_set_zoom()`。

应用层维护播放器缩放档位：

```text
0.5, 0.66, 0.83, 1.0, 1.2, 1.6, 1.8
```

播放开始时会先重置播放器缩放参数，默认回到 `1.0`。

```mermaid
flowchart TD
    A[播放页缩放按键] --> B[__action_set_zoom]
    B --> C[DisMgrApi::SetPlayerZoom]
    C --> D[DisplayMgr 消息处理: SET_PLAYER_ZOOM]
    D --> E[SetPlayerZoom]
    E --> F{AUTO 比例?}
    F -->|是| G[GetMpRatio 获取真实视频比例]
    F -->|否| H[使用固定 16:9 / 4:3 比例]
    G --> I[CalculateZoomArea 计算 src/dst]
    H --> I
    I --> J[SetRectAlign 居中]
    J --> K{系统比例非 AUTO?}
    K -->|是| L[ConvertRealAreaToLogicalArea]
    K -->|否| M[保持逻辑区域]
    L --> N{LCD 竖屏?}
    M --> N
    N -->|是| O[ConvertVerticalDisArea]
    N -->|否| P[PublishAspectZoomInfo]
    O --> P
    P --> Q[AV DisplayNotifyCallback]
    Q --> R[hcplayer_set_display_rect]
    Q --> S[ExecuteSetAspect]
```

### 2.2 关键代码

应用层：

- `components/applications/apps-hstudio-projector/source/app/actions_idd_video.cpp`
  - `__action_set_zoom()`
  - `__action_vbar_on_click()`
  - `get_full_path_and_start_play()`

DisplayMgr：

- `components/hsvc/source/DisplayMgr/display_mgr.c`
  - `SetPlayerZoom()`
  - `GetMpRatio()`
  - `PublishAspectZoomInfo()`
  - `RequestAvSetRect()`
  - `ZoomMoveInit()`

AV：

- `components/hsvc/source/AV/av.c`
  - `DisplayNotifyCallback()`
  - `AVSetRect()`

显示公共接口：

- `components/hsvc/source/common/display_inner.c`
  - `ExecuteSetAspect()`
  - `ExecuteSetDisZoom()`

几何计算：

- `components/hsvc/source/DisplayMgr/display_calculate.c`
  - `CalculateZoomArea()`
  - `SetRectAlign()`
  - `ConvertRealAreaToLogicalArea()`
  - `ConvertVerticalDisArea()`

### 2.3 PILLBOX 与 NORMAL_SCALE

播放缩放涉及两个显示模式：

```text
DIS_PILLBOX:
    底层根据真实视频比例自动加黑边
    适合初始播放和避免竖屏视频被拉伸

DIS_NORMAL_SCALE:
    不依赖底层自动黑边
    需要 DisplayMgr 显式计算正确 src_area/dst_area
```

当前逻辑的核心策略：

```text
初始播放:
    AUTO + zoom=1.0 + autoNormalScaleReady=false
    使用 PILLBOX

第一次非 1.0 缩放:
    通过 GetMpRatio 获取真实视频比例
    如果视频比例与当前系统窗口比例不一致，设置 autoNormalScaleReady=true

后续缩放:
    保持 NORMAL_SCALE + GetMpRatio
    包括回到 zoom=1.0，也不再退回 PILLBOX + full dst
```

这样做的原因是：竖屏视频如果发生以下瞬间状态，就会闪一下全屏拉伸：

```text
NORMAL_SCALE + full dst
```

`PILLBOX + full dst` 不会拉伸，因为底层会自动加黑边；但 `NORMAL_SCALE + full dst` 会把竖屏视频强行拉满 `1920x1080`。

不能一直使用 `PILLBOX` 的原因是：`PILLBOX` 的目标是完整显示画面并自动补黑边，而播放放大的目标是裁剪源画面后放大显示。这两个目标冲突。

`PILLBOX` 适合：

```text
给定一个 dst_area
底层保持视频原始比例
完整显示视频内容
多余区域自动补黑边
```

例如初始播放竖屏视频时：

```text
dst_area = 1920x1080
mode = PILLBOX
```

底层会把竖屏画面放在中间，两侧补黑边，不会拉伸。

缩小时也可以继续使用 `PILLBOX`，因为缩小仍然是完整显示画面：

```text
src_area 不变
dst_area 变小
底层继续保持比例显示
```

但放大时不一样。播放缩放的 `zoom > 1.0` 逻辑是：

```text
dst_area 基本保持目标窗口大小
src_area 被裁剪
裁剪后的源区域再铺到 dst_area
```

也就是说，放大本质上是只显示原图的一部分，这是裁剪行为。如果继续使用 `PILLBOX`，底层会倾向于保持完整画面并补黑边，可能抵消或干扰 `src_area` 裁剪放大的意图，表现为某个方向放大异常、黑边策略异常或区域不符合预期。

因此当前策略是：

```text
初始播放:
    使用 PILLBOX
    原因是视频比例刚开始可能还未稳定，交给底层自动黑边最稳

缩小:
    可以使用 PILLBOX
    原因是缩小不需要裁剪源画面，仍然是完整显示

放大:
    需要使用 NORMAL_SCALE
    原因是放大依赖 src_area 裁剪，必须按 DisplayMgr 显式给出的 src/dst 执行
```

`NORMAL_SCALE` 的风险是：它不会自动替竖屏视频补黑边。如果 `dst_area` 仍然是 full dst，竖屏视频会被拉伸成全屏。所以切到 `NORMAL_SCALE` 前后，DisplayMgr 必须确保 `src_area/dst_area` 已经按真实视频比例计算正确。

### 2.4 播放缩放计算原理

播放器缩放也使用 `CalculateZoomArea()`。

`zoomFactor <= 1.0`：

```text
src_area 不裁剪
dst_area 缩小
```

横屏 LCD、竖屏视频 `720x1280`、系统窗口 `1920x1080`、播放缩放 `0.83`：

```text
视频比例 targetRatio = 720 / 1280 = 0.5625
当前系统窗口 curRatio = 1920 / 1080 = 1.7778

dst.h = 1080 * 0.83 = 896
dst.w = 896 * 0.5625 = 504
居中后约 dst = 708,92,504,896
```

`zoomFactor > 1.0`：

```text
src_area 裁剪
dst_area 通常保持目标窗口大小
```

这表示播放放大不是继续把窗口变大，而是裁剪源画面后铺到目标区域。

### 2.5 视频比例获取

`GetMpRatio()` 通过 `ExecuteGetDisplayInfo()` 获取当前视频的 `pic_width/pic_height`。

横屏 LCD：

```text
ratio = pic_width / pic_height
```

竖屏 LCD：

```text
ratio = pic_height / pic_width
```

如果底层 DE 已经做了 90/270 旋转，会先交换 `pic_width/pic_height`。

例子：

```text
横屏视频 1920x1080 -> ratio = 1.7778
竖屏视频 720x1280  -> ratio = 0.5625
```

横屏视频不容易看到 PILLBOX/NORMAL_SCALE 切换问题，是因为 `NORMAL_SCALE + full dst` 仍然是 16:9，不会明显变形。

竖屏视频容易看到闪屏，是因为 `NORMAL_SCALE + full dst` 会把 9:16 拉伸成 16:9。

## 3. 系统缩放与播放缩放的叠加关系

系统缩放先发生，播放器缩放后发生。

```mermaid
flowchart LR
    A[原始视频逻辑全屏 1920x1080] --> B[系统缩放 SetSystemZoom]
    B --> C[系统窗口 sysDis.dstRect]
    C --> D[播放缩放 SetPlayerZoom]
    D --> E[播放器最终 dst_area]

    F[OSD framebuffer 实际尺寸 如 800x480] --> G[SetFbViewportScale]
    B --> G
    G --> H[UI 最终物理 viewport]
```

系统缩放输出的 `sysDis.dstRect` 是播放器缩放的基础。

例如横屏 LCD：

```text
系统 4:3:
sysDis.dstRect = 240,0,1440,1080

播放器竖屏视频 zoom=0.83:
播放器不再以 1920x1080 为目标窗口
而是在 1440x1080 这个系统窗口里继续计算
```

所以最终显示区域是两级约束：

```text
系统/视窗缩放决定最大显示窗口
播放器缩放决定视频在该窗口内如何缩放、裁剪、居中
```

## 4. LCD 横屏与竖屏综合说明

### 4.1 LCD 横屏

```text
视频逻辑全屏：1920x1080
OSD 物理全屏：实际屏参，例如 800x480、1280x720 等
```

系统缩放：

```text
直接按横屏比例计算 sysDis.dstRect
SetFbViewportScale 把 OSD framebuffer 缩放到对应物理 viewport
```

播放缩放：

```text
以 sysDis.dstRect 为目标窗口
按视频真实比例计算播放器 src/dst
```

### 4.2 LCD 竖屏

竖屏 LCD 下，内部仍然优先按横屏逻辑坐标计算，再转换到竖屏显示坐标。

系统缩放：

```text
SetFbViewportScale 先 Swap 宽高，按横屏逻辑算 viewport
再 Swap 回竖屏物理坐标
```

播放/系统 zoom 发给显示层前：

```text
ConvertVerticalDisArea 转换 src_area/dst_area
```

转换原因：

```text
缩放计算统一基于逻辑坐标
实际 LCD 竖屏输出需要旋转后的物理坐标
```

## 5. 关键结论

1. 视频与 OSD 的全屏基准不同：

```text
视频全屏目标区域通常是 1920x1080
OSD/UI 全屏是实际屏参，例如 800x480
```

2. 系统缩放是一级窗口：

```text
改变整个显示视窗
同时影响视频和 OSD/UI
```

3. 播放缩放是二级窗口：

```text
在系统窗口基础上继续缩放播放器画面
```

4. `PILLBOX` 依赖底层自动加黑边，适合初始播放。

5. `NORMAL_SCALE` 需要 DisplayMgr 提供正确的 `src_area/dst_area`，否则竖屏视频会被拉伸。

6. 对竖屏视频，避免闪全屏的关键是避免出现：

```text
NORMAL_SCALE + full dst
```

7. 对 LCD 竖屏，缩放不是重新写一套算法，而是：

```text
横屏逻辑计算 + 竖屏坐标转换
```
