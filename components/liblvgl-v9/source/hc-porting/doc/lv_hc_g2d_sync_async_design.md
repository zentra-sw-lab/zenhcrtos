# LVGL v9 HC G2D 同步/异步设计矩阵

本文不是现状说明，而是后续专项 agent 的设计任务书。

目标只有一个：

- 不再用“反复试一个路径会不会闪”的方式推进 `lv_hc_g2d.c`
- 改为先建立理论上自洽的同步/异步设计矩阵
- 再按矩阵逐项映射到代码与测试

适用代码：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`
- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.h`
- `components/liblvgl-v9/source/src/draw/lv_draw.c`
- `components/liblvgl-v9/source/hc-porting/lv_hc_fbdev.c`

参考资料：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d_ge_design_note.md`
- `output/build/libge-5f5e52a1954199e6b20b4294b2bec4c30f511ece/gpu_datasheet.pdf`
- `output/build/libge-5f5e52a1954199e6b20b4294b2bec4c30f511ece/src/src16/`
- `components/cmds/source/ge/hcge_alpha_blend_test.c`

---

## 1. 背景结论

本轮定位已经确认：

- 不是所有问题都来自 `libge`
- `libge/src16` 确实修过一批真实问题，但剩余 UI 闪烁的根因不只是 GE 算法
- 真正关键的是：`LVGL CPU/SW 绘制` 与 `GE 硬件绘制` 在同一 draw buffer 上的并发访问语义

更具体地说：

- `lv_draw.c` 原先只按像素矩形判断任务是否独立
- `hc_g2d` 的 cache 维护按 32-byte cache line 生效
- 同一 layer 上，两个任务即使像素区域不相交，也可能共享 cache line
- 一旦其中一条是 `read-modify-write` 的 GE 路径，就会把邻近 CPU 脏数据带坏

这就是此前出现以下问题的根因模型：

- 滚动 `label` 上方几条线闪烁
- 异常区域扩到文字宽度外
- 单次 GE 单测都对，但真实 UI 连续重绘仍然错

---

## 2. 设计目标

新 agent 的任务不是“再多放开几条 GE 路径”，而是先建立一张理论上闭环的设计矩阵：

- 哪些路径应该默认 `async`
- 哪些路径应该默认 `sync`
- 哪些路径应该默认 `fallback`

要求：

- 每个结论必须由访问语义推导得到
- 不能只按 `task type` 粗暴分类
- 必须区分 `root main layer` 与 `child layer`
- 必须区分 `overwrite` 与 `read-modify-write`
- 必须给出代码中的具体判断点和后续修改建议

---

## 3. 基本原则

### 3.0 先从 LVGL v9.4 绘制原理推结论

`hc_g2d` 的 `sync/async` 结论不应先从 GE 能力表出发，而应先从 LVGL v9.4 的 draw pipeline 出发。

LVGL v9.4 的关键事实是：

- 绘制被拆成一串 `draw task`
- task 按 `layer` 组织，而不是按“控件一次性顺序画完”组织
- 调度器会尝试把同一 layer 上“看起来独立”的任务分发到不同 draw unit
- `CPU/SW draw unit` 与 `GE/G2D draw unit` 可以并行推进
- 后续 task 可能继续访问同一个 `target_layer->draw_buf`

因此，LVGL v9.4 原理上只能保证：

- task 有先后顺序
- layer 有依赖关系
- 调度器会尽量避免明显重叠的矩形并发

但 LVGL 本身并不能替 `hc_g2d` 回答这些硬件相关问题：

- 一条 GE 路径是否需要先读旧 `dst`
- cache 维护是按像素还是按 cache line 生效
- 同一 `target_layer->draw_buf` 是否会被后续 SW fallback / glyph / A8 路径继续访问

所以从 v9.4 原理直接可推得：

- `evaluate_cb()` 只应回答“GE 能不能画”
- `dispatch` 阶段才回答“GE 该同步还是异步画”
- `sync/async` 决策必须是目标缓冲并发语义问题，而不是单纯格式支持问题

### 3.1 第一原则：先看目标缓冲访问语义

一条 GE 任务对目标 `dst` 只有两种本质：

- `overwrite`
- `read-modify-write`

定义：

- `overwrite`
  - 新值不依赖旧 `dst`
  - 更接近“覆盖写”
  - 例如 opaque copy、replace flush、某些纯色 fill

- `read-modify-write`
  - GE 必须读取旧 `dst` 参与运算后再写回
  - 例如 alpha blend、mask blend、layer blend、半透明 fill

推论：

- `overwrite` 比较适合异步
- `read-modify-write` 默认应同步

### 3.2 第二原则：目标 layer 比源格式更重要

同一条 GE 路径，落到不同目标层，风险不同：

- `root ARGB8888 main layer`
  - 风险最高
  - 同帧最容易与 `SW label/letter/A8/fallback` 交错

- `child layer`
  - 风险中等
  - 生命周期更封闭
  - 更适合异步

- `non-ARGB` 或不常与 SW 文本混写的目标
  - 风险更低

因此矩阵必须首先区分目标层类别，再区分源语义。

### 3.3 第三原则：开放目标和封闭目标要分开

即使是 `read-modify-write`，也不一定永远要同步。

关键还要看目标缓冲在这段时间是否“开放”：

- `开放目标`
  - 后续同帧还有其他 CPU/SW task 继续在同一 layer 上写
  - 典型是根主 layer

- `封闭目标`
  - GE 工作期间，这块缓冲不会再被其他路径并发写
  - 典型是某些子 layer

推论：

- `read-modify-write + 开放目标`：默认同步
- `read-modify-write + 封闭目标`：可评估异步
- `overwrite + 开放目标`：在 cache-line 调度保护下通常可异步
- `overwrite + 封闭目标`：可异步

### 3.4 第四原则：调度独立性只是底线，不等于天然安全

LVGL v9.4 的调度器按任务区域判断独立性，但外部加速器对 cache 的可见性往往按 cache line 生效。

因此：

- “像素矩形不相交” 不等于 “可以安全并行”
- `is_independent()` 只能提供调度层的基础互斥
- `hc_g2d` 仍要额外考虑 `dst` 的访问语义

这也是为什么当前实现必须保留：

- `lv_draw.c` 中的 cache-line aware 安全区域扩张
- `hc_g2d` 中 `engine_sync + invalidate(dst)` 这条正确性底线

结论：

- cache-line 感知调度是 `async overwrite` 的必要前提
- 但它不足以证明 `read-modify-write` 在开放目标上也能安全异步

### 3.5 从 v9.4 原理直接推导出的默认矩阵

不考虑个别白名单例外时，单从 LVGL v9.4 绘制模型可以直接推出：

- `overwrite + 开放目标`
  - 默认：`async`
  - 原因：不依赖旧 `dst`，只要调度层已按 cache line 串行化邻近任务，适合交给 GE worker

- `overwrite + 封闭目标`
  - 默认：`async`
  - 原因：目标生命周期更封闭，并发风险更低

- `read-modify-write + 开放目标`
  - 默认：`sync`
  - 原因：同帧后续 SW task 仍可能继续访问同一目标缓冲，最容易产生 CPU/GE 并发语义问题

- `read-modify-write + 封闭目标`
  - 默认：`可评估 async`
  - 原因：风险取决于该 layer 生命周期是否真的封闭，以及消费链是否受控

- 无法证明语义或实现边界不清晰的路径
  - 默认：`fallback` 或 `sync`

这张矩阵的本质不是“GE 快不快”，而是：

- LVGL v9.4 允许并行
- 但不会替 porting 层定义外部加速器对共享 draw buffer 的并发语义

---

## 4. 从 LVGL v9.4 原理映射到当前代码

### 4.1 调度层负责“能否并行取任务”

文件：

- `components/liblvgl-v9/source/src/draw/lv_draw.c`

对应点：

- `lv_draw_get_next_available_task()`
- `is_independent()`
- `get_cache_safe_area()`

当前职责：

- 按 layer 内前后任务关系筛选候选 task
- 依据扩张后的安全区域判断两个 task 能否并行调度

这里回答的是：

- “这两个 task 是否可以被不同 draw unit 同时拿走”

这里不回答的是：

- “GE 拿走后该同步执行还是异步执行”

### 4.2 `evaluate_cb()` 负责“GE 能不能画”

文件：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`

对应点：

- `hc_g2d_evaluate_cb()`
- `hc_g2d_image_dsc_supported()`
- `hc_g2d_can_blend_with_dest()`

当前职责：

- 判断该 task 是否能被 GE 正确表达
- 判断源/目标格式、变换、mask、premultiplied alpha 等能力边界

这里回答的是：

- “GE 有没有能力接这个任务”

这里不回答的是：

- “接了以后应该 `sync` 还是 `async`”

### 4.3 `dispatch_cb()` 负责“GE 应该怎么执行”

文件：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`

对应点：

- `hc_g2d_dispatch_cb()`
- `hc_g2d_choose_exec_policy()`
- `hc_g2d_classify_target_layer()`
- `hc_g2d_classify_fill_access()`
- `hc_g2d_classify_image_access()`

当前职责：

- 根据目标 layer 类型判断目标是开放还是更封闭
- 根据任务访问语义判断其是 `overwrite` 还是 `read-modify-write`
- 最终产出：
  - `HC_G2D_EXEC_ASYNC`
  - `HC_G2D_EXEC_SYNC`
  - `HC_G2D_EXEC_FALLBACK`

这一步才是 LVGL v9.4 原理在 `hc_g2d` 里的真正落点。

### 4.4 当前实现对原理矩阵的偏离都必须显式记录

例如：

- 根主 layer 上半透明 `fill`
  - 从原理看偏向 `sync`
  - 但当前稳定基线暂时仍保留 `async`

- `RGB565A8`
  - 从原理看属于 `read-modify-write`
  - 但因为已有专项路径和验证结果，所以作为异步白名单例外处理

- 根主 layer 上 `alpha layer, 1:1, no transform, opa == 255`
  - 从原理看仍是 `read-modify-write`
  - 若允许 `async`，必须明确它是“已验证白名单”，而不是“原理上天然安全”

今后任何新放开路径，都应先回答两件事：

1. 按 v9.4 原理，它应该落在哪个默认格子里？
2. 如果实现上偏离默认格子，验证依据是什么？

---

## 5. 当前应采用的理论矩阵

这是新 agent 应优先整理、校准并落到代码中的矩阵。

### 4.1 根 ARGB8888 主 layer

#### FILL

- opaque fill
  - 归类：`overwrite`
  - 默认：`async`

- 半透明 fill
  - 归类：`read-modify-write`
  - 默认：`sync`
  - 例外：若能严格证明目标封闭，可再评估

#### IMAGE

- opaque image copy
  - 条件：`opa == 255` 且源不带 alpha
  - 归类：`overwrite`
  - 默认：`async`

- `RGB565A8`
  - 虽然有 mask，但已有专门路径与测试支撑
  - 归类：`read-modify-write`
  - 当前建议：作为单独白名单处理
  - 默认：`async if explicitly validated`

- 普通 alpha image
  - 例如 `ARGB8888/1555/4444 -> ARGB8888`
  - 归类：`read-modify-write`
  - 默认：`sync`

#### LAYER

- 无 alpha layer
  - 归类：`overwrite`
  - 默认：`async`

- alpha layer, 1:1, no transform, `opa == 255`
  - 归类：`read-modify-write`
  - 默认：`sync`
  - 可作为下一阶段候选子集，但必须单独验证

- alpha layer with extra opa / transform / tile
  - 归类：`read-modify-write`
  - 默认：`sync`

### 4.2 Child Layer

#### FILL

- opaque fill
  - `async`

- 半透明 fill
  - 优先 `async`，但需确认该 child layer 生命周期封闭

#### IMAGE

- opaque image
  - `async`

- alpha image
  - 比主 layer 更适合 `async`
  - 但仍需结合 layer 生命周期和后续消费路径判断

#### LAYER

- child-on-child 或 child-to-parent 合成
  - 原则上比主 layer 更容易异步
  - 但 transform/tile/extra-opa 仍要保守

### 4.3 Flush / Present

flush 不参与 draw-stage 的同步矩阵，但有自己的硬规则：

- `replace` 必须保留
- FULL 模式源地址修正必须保留
- `px_map -> FB` 不属于“可按 draw task 异步化”的对象

---

## 6. 当前代码中应关注的判断点

新 agent 应重点分析并整理以下代码点。

### 5.1 调度独立性

文件：

- `components/liblvgl-v9/source/src/draw/lv_draw.c`

关注点：

- `is_independent()`
- 当前已经加入 cache-line 感知区域扩张

任务：

- 判断当前“横向扩张一条 cache line”的做法是否足够
- 明确这属于通用底线，不应被随意回退

### 5.2 GE 任务是否同步提交

文件：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`

关注点：

- `hc_g2d_dispatch_cb()`

任务：

- 把当前分散的同步/异步判定规则整理成显式矩阵
- 避免继续用零散 `if` 分支堆结论

建议：

- 引入一个明确的决策函数，例如：
  - `hc_g2d_task_exec_policy(task, layer)`
- 返回值至少区分：
  - `HC_G2D_EXEC_ASYNC`
  - `HC_G2D_EXEC_SYNC`
  - `HC_G2D_EXEC_FALLBACK`

### 5.3 图像/图层语义判定

文件：

- `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c`

关注点：

- `hc_g2d_image_dsc_supported()`
- `hc_g2d_can_blend_with_dest()`
- `hc_g2d_image_task_uses_alpha()`
- 当前 layer 同步判定相关 helper

任务：

- 把“格式支持”和“执行策略”分开
- 前者回答“GE 能不能画”
- 后者回答“GE 该同步还是异步画”

这两件事现在在逻辑上还有耦合，新 agent 应拆清楚。

---

## 7. 推荐的数据结构

建议新 agent 先设计一层显式枚举，而不是继续散落布尔条件。

例如：

```c
typedef enum {
    HC_G2D_ACCESS_OVERWRITE = 0,
    HC_G2D_ACCESS_RMW,
} hc_g2d_dst_access_t;

typedef enum {
    HC_G2D_TARGET_ROOT_ARGB8888 = 0,
    HC_G2D_TARGET_CHILD_LAYER,
    HC_G2D_TARGET_OTHER,
} hc_g2d_target_class_t;

typedef enum {
    HC_G2D_EXEC_ASYNC = 0,
    HC_G2D_EXEC_SYNC,
    HC_G2D_EXEC_FALLBACK,
} hc_g2d_exec_policy_t;
```

再由辅助函数分层判断：

- `hc_g2d_classify_target_layer(layer)`
- `hc_g2d_classify_image_access(draw_dsc, is_layer)`
- `hc_g2d_choose_exec_policy(task)`

这样后续新增路径时，先分类，再决策，不容易再次陷入“修一个场景坏另一个场景”。

---

## 8. 推荐工作顺序

新 agent 推荐按“先结构治理、再增量开放、每步都可验证”的顺序推进。

如果从项目推进效率来排序，建议优先做“低工作量、高确定性、高复用价值”的事项，而不是优先追求“再多放开几条 GE 路径”。按开发工作量/收益比看，前半段的结构治理价值明显高于后半段的能力扩张。

### 第一步：先整理矩阵，不改行为

建议先完成以下两项：

1. 同步/异步决策逻辑显式化
2. 拆分“格式支持判定”和“执行策略判定”

目标：

- 把当前稳定版本的同步/异步边界整理成注释化、结构化的决策逻辑
- 把“GE 能不能画”和“GE 该同步还是异步画”彻底分层
- 行为不变化

这样做的原因是：

- 工作量低，但收益最高
- 能立刻把当前边界从散落的隐式规则收口成可维护的显式策略
- 后续所有能力开放都会复用这套结构
- 不先拆开 support/policy，后续每增加一个支持子集，都容易把能力判断和并发语义判断混在一起

交付：

- 一版只做重构不做能力放开的 patch

### 第二步：再按矩阵逐项放开最安全的下一子集

建议按以下顺序推进，每次只放开一个子集：

1. 根主 layer 上已验证路径的显式白名单化
2. `RGB565A8`
3. 无 alpha layer
4. 1:1 alpha layer
5. 普通 alpha image

排序理由：

- 根主 layer 上已验证路径的显式白名单化
  - 工作量低到中，收益很高
  - 虽不一定带来大规模新增能力，但能先把已验证安全路径固化下来，避免后续改动误伤现有稳定行为
- `RGB565A8`
  - 工作量中，收益中高
  - 在真正新增能力的事项里，这一项边界相对清楚，验证范围通常也比通用 alpha image 更收敛
- 无 alpha layer
  - 工作量中，收益中高
  - 相比普通 alpha image，这一路径通常更容易证明访问语义，更适合作为下一批开放对象
- 1:1 alpha layer
  - 工作量中到高，收益中
  - 需要更强语义证明和更多 UI 回归，适合在前述结构整理和验证体系稳定后再做
- 普通 alpha image
  - 工作量高，收益不确定
  - 最容易重新落回 `read-modify-write + 开放目标` 的并发问题，应作为最后阶段处理

### 第三步：每放开一项都补验证

固定验证基线本身就是高收益事项，建议尽早建立，并在每次放开一个子集时重复使用。

至少包含：

- `make liblvgl-v9-rebuild`
- 真实 UI 回归
- 如有必要，补 `components/cmds/source/ge/hcge_alpha_blend_test.c`

注意：

- 单测只验证 GE 算法和驱动语义
- UI 回归才验证 CPU/GE 并发模型
- 两者不能互相替代

结论：

- 本专项最优推进方式，不是先追求“多放开几条 GE 路径”
- 而是先用较小工作量完成规则收口和验证体系固化
- 再按风险从低到高逐项开放能力

---

## 9. 明确禁止的错误方向

后续 agent 不应再重走这些方向：

- 不要再次改全局 `draw_buf` handler 来给 GE 兜 cache
- 不要把“某条单测通过”直接等价成“真实 UI 可以异步”
- 不要再按 `task type` 整类大开大合
- 不要删除 `engine_sync + invalidate(dst)` 这条底线
- 不要把 `root main layer` 和 `child layer` 混为一谈

---

## 10. 该专项的最终交付物

新 agent 最终不应只交一堆 patch，而应同时交付：

1. 一张明确的同步/异步设计矩阵
2. `lv_hc_g2d.c` 中与矩阵一致的决策代码
3. 对每一类已放开路径的验证依据
4. 仍未放开的路径列表与原因

理想输出形式：

- 一个更新后的设计文档
- 一组小而明确的代码提交
- 每个提交只放开一类路径

---

## 11. 当前稳定基线

截至本文件创建时，当前稳定基线可以概括为：

- 根 `ARGB8888` 主 layer
  - `fill`: async
  - opaque `image`: async
  - `RGB565A8`: async
  - 普通 alpha `image`: sync
  - `LAYER`: 保守，复杂 alpha layer 仍 sync

- child layer
  - 比主 layer 更积极使用 async

- 调度层
  - 使用 cache-line 感知独立性判断

- flush
  - 使用 `replace`
  - FULL 模式源地址修正已保留

新 agent 应以这个稳定基线为起点，不应回到更粗糙的试探式状态。

---

## 12. 当前代码映射状态

以下状态对应 `components/liblvgl-v9/source/hc-porting/lv_hc_g2d.c` 当前实现。

### 12.1 已结构化落地

- 已将“格式/能力支持”与“执行策略”拆开
  - `hc_g2d_image_dsc_supported()`
  - `hc_g2d_can_blend_with_dest()`
  - `hc_g2d_choose_exec_policy()`

- 已引入显式分类维度
  - `hc_g2d_target_class_t`
  - `hc_g2d_dst_access_t`
  - `hc_g2d_exec_policy_t`

- 已将目标 layer 分类独立成 helper
  - `hc_g2d_classify_target_layer()`

- 已将访问语义分类独立成 helper
  - `hc_g2d_classify_fill_access()`
  - `hc_g2d_classify_image_access()`

### 12.2 当前执行策略

- 根 `ARGB8888` 主 layer
  - `fill`
    - 继续沿用当前稳定基线：默认 `async`
    - 即便半透明 `fill` 从理论上属于 `read-modify-write`，本轮暂不放大行为变更
  - `image`
    - opaque image：`async`
    - `RGB565A8`：显式白名单 `async`
    - 普通 alpha image：`sync`
  - `layer`
    - 无 alpha layer：`async`
    - `alpha layer, 1:1, no transform, opa == 255`：显式白名单 `async`
    - 其他 alpha layer：默认 `sync`

- child layer / other target
  - 当前保持更积极的 `async` 策略

### 12.3 仍待后续验证后再放开

- 根主 layer 上半透明 `fill` 是否改为 `sync`
- child layer 上 alpha image / alpha layer 的更细粒度开放条件
- 根主 layer 上 `alpha layer` 白名单是否还可继续扩到更复杂但仍稳定的子集
