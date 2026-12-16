# LVGL HC G2D 圆角 Mask Cache 与日志分析指南

本文用于分析 `hc-porting/lv_hc_g2d.c` 里的圆角图片加速路径，重点回答三个问题：

- LVGL 的 `clip_radius` 图片任务是否被 GE 接管
- 圆角 mask cache 是否有效命中
- 当前 cache 配置是否合适

适用日志前缀为 `[g2d]`。

## 1. 设计目标

LVGL v9 的 `clip_radius` 图片如果完全走软件路径，会先生成圆角 mask，再由 CPU 做逐像素混合。当前 HC G2D 对接的目标是：

- 仍然复用 LVGL 软件 mask 生成算法，保证圆角边缘效果与 LVGL 一致
- 将生成后的 A8 mask 作为 GE 的 `source_mask`
- 让 GE 执行图片 blit、矩阵变换和 mask blend
- 对相同尺寸、相同半径的圆角 mask 做缓存，避免每帧重复生成

所以这个 cache 缓存的是圆角 A8 mask，不是原始图片，也不是最终混合后的颜色结果。

## 2. Cache Key 与数据布局

当前 cache key 是：

- `w`
- `h`
- `radius`

也就是说，只要圆角图片的 mask 尺寸和半径相同，就可以复用同一个 mask。位置不同不影响复用，因为 mask 内容只和局部尺寸及半径有关。

缓存数据格式：

- 每个像素 1 byte，格式为 A8
- 透明区域为 `0x00`
- 完全覆盖区域为 `0xff`
- 边缘抗锯齿区域为中间 alpha 值
- stride 按 `HC_G2D_ROUND_MASK_STRIDE_ALIGN` 对齐，目前等于 `HC_MEM_ALIGN_MASK + 1`

缓存项大小计算方式：

```text
stride = align_up(w, HC_G2D_ROUND_MASK_STRIDE_ALIGN)
size = stride * h
```

## 3. 生命周期

圆角 mask cache 是全局缓存，初始化于 `lv_hc_g2d_init()`，释放于 `lv_hc_g2d_deinit()`。

一次使用流程：

1. `hc_g2d_blit_clip_radius_mask()` 根据图片区域和 `clip_radius` 请求 mask。
2. `hc_g2d_get_round_mask()` 查询 cache。
3. 命中时增加 `ref_cnt`，返回已有 buffer。
4. 未命中时用 `lv_malloc()` 分配 buffer，通过 LVGL 软件 mask 算法生成 A8 mask，然后 clean cache，加入缓存。
5. GE 提交 `source_mask` blit。
6. `hc_g2d_put_round_mask()` 降低 `ref_cnt`。
7. cache deinit 或 LRU 淘汰时释放 buffer。

只要 `get` 和 `put` 成对执行，正常不会泄漏。日志中如果出现下面几类信息，需要重点检查生命周期：

- `round mask cache put unknown`
- `round mask cache put with zero ref`
- `round mask cache deinit with ref`
- `round mask cache evict reject`

## 4. 容量控制机制

当前 cache 同时受三个限制控制：

- `LV_HC_G2D_ROUND_MASK_CACHE_SIZE`
  - 最大缓存条目数，默认 12
- `LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES`
  - 所有 mask 总字节数上限，默认 256 KiB
- `LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES`
  - 单个 mask 最大字节数，默认是总上限的一半

当新 mask 需要加入缓存时，如果 slot 不够或者总字节数会超限，会淘汰 `ref_cnt == 0` 的最久未使用条目。

不能淘汰的情况：

- 所有候选项都还在使用中，即 `ref_cnt != 0`
- 新 mask 大于单项上限
- 新 mask 大于总上限
- 内存分配失败
- mask 构建失败

这些情况会导致 GE 圆角 mask 路径失败，然后回退到软件路径。

## 5. 日志字段含义

初始化日志示例：

```text
[g2d]init begin: use_draw_unit=1 sw_blend=0 draw_buf_copy=1 matrix=1 async_root_rmw=0 round_mask_cache=12 round_mask_max_bytes=262144 round_mask_max_single=131072 round_mask_log_period=64
```

关注字段：

- `use_draw_unit=1`：G2D draw unit 已启用
- `matrix=1`：GE 矩阵变换路径已启用
- `async_root_rmw=0`：root RMW 任务默认同步，优先保证正确性
- `round_mask_cache=12`：圆角 mask cache slot 数
- `round_mask_max_bytes=262144`：总容量 256 KiB
- `round_mask_max_single=131072`：单个 mask 最大 128 KiB

圆角路径接管日志示例：

```text
[g2d]eval accept: task=image ... clip_radius=13 score=70 unit=11
[g2d]dispatch sync: task=image ...
```

判断方法：

- `task=image` 且 `clip_radius > 0`
- 后面能看到 `dispatch sync` 或 `dispatch async queued`
- 没有对应的 `image fallback: clip_radius mask blit failed`

这说明该圆角图片任务被 G2D 接管。

注意：`clip_radius` 图片任务和 `border` 任务不是同一类任务。当前 G2D draw unit 接管的是 `task=image` 的圆角 mask blit；如果日志中出现：

```text
[g2d]eval reject: task=border ... reason=task_type
```

这表示边框绘制本身仍然走 LVGL 软件路径。它不代表圆角图片 mask cache 失效，但会带来额外 CPU 开销。

cache 统计日志示例：

```text
[g2d]round mask cache add: cfg=12 used=7 high=7 bytes=253792/262144 single_max=131072 req=10 hit=3 miss=7 full=0 alloc_fail=0 build_fail=0 evict=0 too_big=0 busy=0 last=102x120 radius=13
```

字段含义：

- `cfg`：配置的最大 slot 数
- `used`：当前正在缓存的条目数
- `high`：历史最高使用条目数
- `bytes=A/B`：当前已用字节数 / 总字节上限
- `single_max`：单个 mask 字节上限
- `req`：累计请求次数
- `hit`：累计命中次数
- `miss`：累计未命中次数
- `full`：因为无可用空间或无可淘汰项导致失败的次数
- `alloc_fail`：`lv_malloc()` 失败次数
- `build_fail`：mask 构建失败次数
- `evict`：LRU 淘汰次数
- `too_big`：单个 mask 太大而不缓存的次数
- `busy`：所有候选项都在使用中导致无法腾空间的次数
- `last`：本次统计对应的 mask 尺寸
- `radius`：本次统计对应的圆角半径

注意：命中不会每次都打印。通常要通过后续 `round mask cache add` 或 `periodic/deinit` 行里的累计 `hit` 值判断。

## 6. 快速分析步骤

下面用 `$LOG` 表示待分析日志。

### 6.1 确认 G2D 配置

```sh
rg -n "\\[g2d\\]init begin|\\[g2d\\]init done" "$LOG"
```

重点看：

- `use_draw_unit`
- `matrix`
- `async_root_rmw`
- `round_mask_cache`
- `round_mask_max_bytes`
- `round_mask_max_single`

### 6.2 确认圆角 image 是否被接管

```sh
rg -n "eval accept: task=image.*clip_radius=[1-9]" "$LOG"
rg -n "dispatch sync|dispatch async queued" "$LOG"
```

如果 `clip_radius > 0` 的 image task 被 `eval accept`，并且有 dispatch，说明 evaluate 阶段已接管。

继续确认没有失败回退：

```sh
rg -n "clip_radius mask reject|clip_radius mask blit failed|image fallback|a8mask reject|a8mask submit failed|submit failed|engine sync failed" "$LOG"
```

如果没有输出，说明日志里未观察到圆角 GE 路径失败。

如果有输出，通常会看到两类日志：

- `clip_radius mask reject: ...`
  - 圆角 mask GE 路径内部的具体失败原因
- `image fallback: clip_radius mask blit failed ...`
  - 外层 image 绘制确认回退到 LVGL 软件路径

优先看 `clip_radius mask reject` 或 `a8mask reject`，它们比外层 fallback 日志更接近根因。

### 6.3 看 cache 是否有效命中

```sh
rg -n "round mask cache" "$LOG"
```

重点看最后一条统计中的：

- `req`
- `hit`
- `miss`
- `evict`
- `full`
- `too_big`
- `busy`

命中率计算：

```text
hit_rate = hit / req
```

如果 `hit` 持续增加，说明 cache 有效命中。

如果 `miss` 很多但 `hit` 很少，需要看 UI 是否确实有大量不同尺寸或不同半径的圆角图。

### 6.4 判断 slot 是否够

看 `high` 与 `cfg`：

```text
high < cfg    slot 还有余量
high == cfg   slot 可能偏紧
```

但 slot 不是唯一限制。即使 `high < cfg`，也可能因为 `bytes` 接近总上限而发生淘汰。

### 6.5 判断 byte 上限是否够

看 `bytes=A/B` 和 `evict`：

```text
bytes 接近 B 且 evict 增加   总字节上限偏紧
evict=0 且 full=0           当前容量基本够
too_big>0                   单个 mask 上限偏小，或存在异常大圆角图
busy>0                      有并发/生命周期压力，需要检查 get/put 或异步策略
```

如果 `used` 明显小于 `cfg`，但仍然发生 `evict`，通常说明限制来自 `LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES`，不是 slot 数。

## 7. 常见结论模板

### 7.1 符合预期

满足以下条件时，可以认为圆角 GE 路径基本符合预期：

- `eval accept: task=image ... clip_radius=N`
- 有对应 `dispatch sync` 或 `dispatch async queued`
- `hit` 非 0 且会随重复圆角图增加
- `full=0`
- `alloc_fail=0`
- `build_fail=0`
- `too_big=0`
- 没有 `clip_radius mask blit failed`
- 没有 `a8mask submit failed`
- 没有 `engine sync failed`

### 7.2 cache slot 偏小

典型特征：

- `high == cfg`
- `evict` 持续增加
- `bytes` 没有接近总上限

优化方向：

- 增大 `LV_HC_G2D_ROUND_MASK_CACHE_SIZE`

### 7.3 cache byte 上限偏小

典型特征：

- `used < cfg`
- `bytes` 接近 `round_mask_max_bytes`
- `evict` 持续增加

优化方向：

- 增大 `LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES`
- 如果单个大 mask 经常不缓存，同时增大 `LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES`

### 7.4 mask 尺寸离散度太高

典型特征：

- `miss` 持续增加
- `hit` 很低
- `last` 中出现大量不同尺寸
- `evict` 可能增加，也可能不增加

优化方向：

- 先确认 UI 是否真的需要这么多不同尺寸
- 若不改 UI，可考虑后续实现更复杂的 mask 复用策略，例如按最大尺寸缓存并裁剪复用，但这会增加坐标和边缘语义复杂度

### 7.5 GE 圆角路径失败

典型特征：

- `clip_radius mask reject`
- `image fallback: clip_radius mask blit failed`
- `a8mask reject`
- `a8mask submit failed`
- `engine sync failed`

优化方向：

- 先看 reject reason
- 地址问题优先检查 32 字节对齐和 `hc_g2d_check_addr`
- matrix 问题优先检查 shifted surface
- mask 越界优先检查 `image_area`、`img_coords`、`clipped_img_area` 的相对坐标

常见 `clip_radius mask reject` 原因：

- `invalid args`
  - 调用参数异常，优先检查 decoder、image coords、clip area 是否为空
- `matrix disabled`
  - 编译关闭了 `LV_HC_G2D_USE_MATRIX_TRANSFORM`，但图片需要旋转或缩放
- `unsupported image dsc`
  - image descriptor 带有 tile、bitmap mask、recolor 或 colorkey，当前圆角 mask GE 路径不接
- `unsupported decoded cf`
  - 解码后的源格式不适合当前 source-mask 圆角路径，例如 A8/L8/AL88/RGB565A8 或 premultiplied alpha
- `decoded size zero` 或 `image area invalid`
  - 图片尺寸或绘制区域异常
- `missing target layer`
  - draw task 没有有效目标 layer 或 draw buffer
- `px size zero`
  - 源或目标 color format 未映射到有效像素大小
- `dst stride unaligned` 或 `src stride unaligned`
  - stride 不能被像素大小整除
- `ge fmt unknown`
  - 源或目标 color format 无法转换为 GE format
- `decoded/img size mismatch`
  - 矩阵变换路径要求 decoded 尺寸与 image 绘制尺寸一致
- `matrix build failed`
  - LVGL 变换参数无法转换成 GE 矩阵
- `mask area out of bounds`
  - mask 相对区域超出 `image_area` 或 `img_coords`
- `round mask unavailable`
  - cache 无法提供 mask，继续看同一段日志里的 `round mask cache full/too_big/alloc_fail/build_fail/busy`
- `a8 mask blit failed`
  - 已拿到圆角 mask，但 GE source-mask blit 失败，继续看附近的 `a8mask reject/submit failed/engine sync failed`
- `LV_DRAW_SW_COMPLEX disabled`
  - LVGL 软件复杂绘制能力未启用，无法构建圆角 mask

## 8. 一条命令做概要统计

```sh
awk '
/eval accept/ { accept++; if($0 ~ /clip_radius=[1-9]/) cr_accept++ }
/dispatch sync/ { sync++ }
/dispatch async queued/ { async++ }
/round mask cache add/ { add++; last=$0 }
/round mask cache evict/ { evict++ }
/image fallback/ { imgfb++ }
/clip_radius mask reject|clip_radius mask blit failed|a8mask reject|a8mask submit failed|engine sync failed|submit failed/ { bad++ }
END {
    print "accept=" accept
    print "clip_radius_accept=" cr_accept
    print "dispatch_sync=" sync
    print "dispatch_async=" async
    print "round_add=" add
    print "round_evict=" evict
    print "image_fallback=" imgfb
    print "bad=" bad
    print "last_round_stat=" last
}' "$LOG"
```

## 9. 示例：Serial-COM4-20260627-093616.log

本次日志中的初始化配置：

```text
use_draw_unit=1 sw_blend=0 draw_buf_copy=1 matrix=1 async_root_rmw=0 round_mask_cache=12 round_mask_max_bytes=262144 round_mask_max_single=131072 round_mask_log_period=64
```

概要统计：

```text
accept=14
clip_radius_accept=14
dispatch_sync=14
dispatch_async=0
round_add=8
round_evict=1
image_fallback=0
bad=0
border_reject=4
label_reject=10
```

最后一条 cache 统计：

```text
cfg=12 used=7 high=7 bytes=192160/262144 single_max=131072 req=14 hit=6 miss=8 full=0 alloc_fail=0 build_fail=0 evict=1 too_big=0 busy=0 last=102x96 radius=13
```

结论：

- 14 个带 `clip_radius` 的 image task 全部被 G2D 接管。
- 4 个 `border` task 被 `reason=task_type` 拒绝，说明圆角边框绘制本身仍然是软件路径；这与圆角图片 mask cache 是否命中是两个问题。
- 10 个 `label` task 被 `reason=task_type` 拒绝，文字仍然是软件路径。
- 没有观察到圆角 mask reject、image fallback、A8 mask submit 失败或 engine sync 失败。
- cache 有效命中，`req=14 hit=6 miss=8`，命中率约 42.9%。
- 当前 `cfg=12`，`high=7`，slot 数不是瓶颈。
- 发生 1 次 LRU 淘汰，原因更像是总 byte 上限偏紧：峰值曾达到 `253792/262144`，再加入新 mask 时需要淘汰旧的 `216x330 radius=13` 条目。
- 如果后续 UI 会反复回到顶部四个 `216x330 radius=13` 卡片，当前 256 KiB 总容量可能导致二次 miss。可以优先考虑把 `LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES` 从 256 KiB 提高到 384 KiB 或 512 KiB，再看 `evict` 是否消失。
