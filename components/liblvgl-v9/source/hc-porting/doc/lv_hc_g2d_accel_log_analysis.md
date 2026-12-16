# LVGL HC G2D 加速日志分析指南

本文用于通过 `[g2d]` 日志判断：

- 哪些 LVGL draw task 被 G2D 接管
- 哪些任务被拒绝或回退到软件路径
- GE 提交或同步是否失败
- 是否值得打开 `LV_HC_G2D_SW_BLEND_ACCEL`
- 是否值得打开 `LV_HC_G2D_DRAW_BUF_COPY_ACCEL`

圆角 mask cache 的设计和命中率分析见：

- `hc-porting/doc/lv_hc_g2d_round_mask_log_analysis.md`

## 1. 先看初始化配置

先确认当前二进制里打开了哪些能力：

```sh
rg -n "\\[g2d\\]init begin|\\[g2d\\]init done" "$LOG"
```

典型日志：

```text
[g2d]init begin: use_draw_unit=1 matrix=1 async_root_rmw=0 round_mask_cache=12 ...
```

字段含义：

- `use_draw_unit`
  - 是否注册 HC G2D draw unit
  - 这是 `eval accept`、`dispatch sync`、`dispatch async queued` 这些日志的来源
- `matrix`
  - 是否允许 GE 矩阵变换路径
- `async_root_rmw`
  - root ARGB8888 上的 read-modify-write 任务是否允许异步

如果某个开关为 `0`，对应路径不会出现成功日志；只能看到其它路径的日志。

## 2. 三类 G2D 加速路径

当前 `lv_hc_g2d.c` 里有三类不同入口，它们的日志不能混在一起解读。

| 路径 | 入口 | 典型日志 | 作用 |
| --- | --- | --- | --- |
| Draw unit 主路径 | `hc_g2d_evaluate_cb` / `hc_g2d_dispatch_cb` | `eval accept`、`dispatch sync` | 接管 LVGL draw task |

重点：

- `eval accept` 只说明 draw unit 主路径愿意接任务。

## 3. Draw Unit 主路径

### 3.1 判断是否被 G2D 接管

```sh
rg -n "eval accept|eval reject|dispatch sync|dispatch async queued|dispatch fallback" "$LOG"
```

成功接管的典型链路：

```text
[g2d]eval accept: task=image ...
[g2d]dispatch: task=image ... policy=sync ...
[g2d]dispatch sync: task=image ...
```

或者：

```text
[g2d]eval accept: task=image ...
[g2d]dispatch async queued: task=image ...
```

判断：

- `eval accept`：G2D 能表达这个任务，并把 preferred draw unit 指向 G2D。
- `dispatch sync`：G2D 同步执行该任务。
- `dispatch async queued`：G2D worker 异步执行该任务。
- `dispatch fallback`：虽然前面可能评估过，但最终调度策略不执行 G2D。

### 3.2 `eval reject` 怎么理解

`eval reject` 表示该 draw task 没有交给 G2D draw unit。它不一定是错误，很多 LVGL task 本来就不在当前 GE 覆盖范围内。

常见原因：

- `reason=task_type`
  - 当前 G2D draw unit 不支持该 task type
  - 常见于 `label`、`border`、`line`、`arc`、`mask_rect` 等
- `reason=too_small`
  - 区域太小，走 GE 不划算
- `reason=dest_cf`
  - 目标 layer 格式不支持
- `reason=radius`
  - fill 的圆角矩形不走当前 GE fill 路径
- `reason=gradient`
  - 渐变 fill 不走当前 GE fill 路径
- `reason=clip_radius`
  - image descriptor 的圆角条件不满足 GE mask 路径
- `reason=bitmap_mask_src`
  - image 自带 bitmap mask，当前主 image 路径不接
- `reason=premult`
  - premultiplied alpha 格式不接

结论模板：

- 大量 `label reason=task_type`：文字仍是软件路径，不代表 G2D 异常。
- 大量 `border reason=task_type`：边框仍是软件路径，不代表图片圆角 mask 失效。
- 大量 `too_small`：GE 门槛过滤生效，通常不是问题。
- 本该是大图却 `dest_cf/src_cf/premult/bitmap_mask_src`：需要检查资源格式或 porting 支持范围。

### 3.3 运行期 fallback 和 GE 失败

`eval accept` 后仍可能在执行阶段失败并回退。

搜索：

```sh
rg -n "fallback|reject: .*addr invalid|submit failed|engine sync failed|blit failed|fill fallback|image fallback|layer fallback" "$LOG"
```

重要模式：

- `fill fallback: ge_rect_fill failed`
  - fill task 已尝试 GE，但 GE fill 失败，回退软件 fill
- `image fallback: blit failed`
  - image task 已尝试 GE blit，但失败后回退软件 image
- `image fallback: clip_radius mask blit failed`
  - 圆角 image 的 source-mask GE 路径失败，回退软件 image
- `layer fallback`
  - layer 合成路径失败或不支持
- `blit reject: dst addr invalid`
  - 目标地址、范围或对齐不满足 GE 要求
- `blit reject: src addr invalid`
  - 源地址、范围或对齐不满足 GE 要求
- `blit reject: matrix with shifted surface`
  - 矩阵路径遇到非零 alignment shift，当前实现保守拒绝
- `blit submit failed`
  - GE blit 提交失败
- `engine sync failed`
  - 等 GE 完成失败

如果看到 fallback，需要继续向前找同一区域附近的 `reject`、`submit failed` 或 `engine sync failed`，它们通常更接近根因。

## 4. 判断主路径加速成功与失败

### 4.1 成功

在 INFO 级日志下，成功通常通过“正向链路 + 没有失败日志”判断：

- 有 `eval accept`
- 有 `dispatch sync` 或 `dispatch async queued`
- 同一区域附近没有 `fallback`
- 没有 `submit failed`
- 没有 `engine sync failed`
- 没有地址 invalid

如果 TRACE 打开，还可以看到更直接的提交/完成日志：

- `blit submit`
- `blit done`
- `fill submit`
- `fill done`
- `a8mask submit`
- `a8mask done`
- `rgb565a8 submit`
- `rgb565a8 done`

### 4.2 失败

失败分三层：

- 评估失败
  - `eval reject`
  - 任务直接走其它 draw unit 或软件路径
- 调度放弃
  - `dispatch fallback`
  - G2D draw unit 最终没有执行
- 执行失败
  - `fill fallback`
  - `image fallback`
  - `layer fallback`
  - `submit failed`
  - `engine sync failed`
  - 地址或矩阵 reject

## 5. 推荐的日志统计命令

下面用 `$LOG` 表示日志文件。

### 5.1 主 draw unit 概要

```sh
awk '
/eval accept/ { accept++; task=$0; sub(/^.*task=/, "", task); sub(/ .*/, "", task); acc[task]++ }
/eval reject/ { reject++; if(match($0, /reason=[^ ]+/)) { r=substr($0, RSTART, RLENGTH); rej[r]++ } }
/dispatch sync/ { sync++ }
/dispatch async queued/ { async++ }
/dispatch fallback/ { dispatch_fb++ }
/fill fallback|image fallback|layer fallback/ { runtime_fb++ }
/submit failed|engine sync failed|addr invalid/ { ge_fail++ }
END {
    print "eval_accept=" accept
    for(k in acc) print "  accept_task[" k "]=" acc[k]
    print "eval_reject=" reject
    for(k in rej) print "  reject[" k "]=" rej[k]
    print "dispatch_sync=" sync
    print "dispatch_async=" async
    print "dispatch_fallback=" dispatch_fb
    print "runtime_fallback=" runtime_fb
    print "ge_fail=" ge_fail
}' "$LOG"
```

## 6. 快速结论模板

### 主 draw unit 有效

```text
G2D draw unit 有效：有 eval accept，并且 dispatch sync/async 数量匹配；没有运行期 fallback、submit failed 或 engine sync failed。
```

### 主 draw unit 覆盖不足

```text
G2D draw unit 覆盖不足：eval reject 主要集中在 task_type，例如 label/border/line。这说明这些 task 当前不在 GE 覆盖范围内，不是 GE 提交失败。
```
