# demo1 用户使用说明: UAC1 Speaker + FunctionFS Bulk Loopback

[TOC]

## 1. 概述

`demo1` 是基于 `USB Composite Manager` 的一个组合示例，用于展示如何在应用层把两个 USB function 组合成一个复合设备：

- `UAC1 Speaker`
  - Host -> Device
  - 设备端接收 PCM 数据并保存为 WAV 文件
- `FunctionFS Bulk Loopback`
  - Host -> Device 通过 bulk OUT 发送数据
  - Device -> Host 通过 bulk IN 原样回环数据

对应源码：

- `components/cmds/source/usb/gadget_composite_manager/demo1/speaker_with_ffs.c`

这个 demo 的定位是：

- 演示 `Composite Manager + UAC1 + FunctionFS` 的基本使用方式
- 给后续业务扩展提供一个可直接修改的组合模板

---

## 2. 快速上手

### 2.1 示例源码和说明文档位置

本 demo 的源码和说明文档位于：

```text
components/cmds/source/usb/gadget_composite_manager/demo1/
├── speaker_with_ffs.c
└── README.md
```

另外，FunctionFS host 侧测试 case 位于：

```text
components/cmds/source/usb/gadget_ffs_demos/usb_ffs_host_bulk_loopback_demo.c
```

### 2.2 编译配置

在 `menuconfig` 中至少需要使能：

```text
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_COMPOSITE
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_UAC1
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_FUNCTIONFS
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER
CONFIG_CMDS_USB_GADGET_FFS
```

说明：

- `CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER` 用于编译 `g_cm_demo1`
- `CONFIG_CMDS_USB_GADGET_FFS` 用于编译独立的 `usb_ffs_demo`，方便验证本 demo 中的 FunctionFS loopback 路径

### 2.3 编译命令

```bash
make usbdriver-rebuild all
```

如果这次只改了命令侧 demo，也可以使用：

```bash
make kernel-rebuild cmds-rebuild all
```

### 2.4 设备侧启动命令

```bash
g_cm_demo1 -p 0 /media/sda1/out.wav
```

启用 split-read（示例 chunk=64）：

```bash
g_cm_demo1 -p 0 -r 64 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo1 -s
```

参数说明：

- `-p <port>`
  - USB 端口号，默认 `0`
- `-r [chunk]`
  - 启用 FunctionFS split-read
  - 不带 chunk 时默认使用 `64`
  - 带 chunk 时表示每次 `read()` 的分段长度，例如 `63 / 64 / 100 / 101 / 512`
- `/media/sda1/out.wav`
  - 保存 Host 下发 PCM 数据的 WAV 文件路径
- `-s`
  - 停止当前 demo，并执行 deinit / 线程退出 / 文件收尾 / 切回 Host 模式

### 2.5 PC 端快速验证 Speaker 功能

1. 设备侧执行：

```bash
g_cm_demo1 -p 0 /media/sda1/out.wav
```

2. 将设备连接到 PC。

3. 在 Windows 播放设备中选择该 USB Audio Speaker。

4. 在 PC 上播放任意音频。

5. 停止 demo：

```bash
g_cm_demo1 -s
```

6. 执行完上面的停止demo的命令,  `/media/sda1/out.wav` 这个文件就会成功保存, 然后检查这个设备端生成的 WAV 文件是否可正常播放。

### 2.6 FunctionFS Loopback 快速验证

由于 PC host 不方便第一时间直接验证本 demo 中的 FunctionFS loopback，建议使用仓库中已经提供的 host 测试 case：

- `components/cmds/source/usb/gadget_ffs_demos/usb_ffs_host_bulk_loopback_demo.c`

设备侧：

```bash
g_cm_demo1 -p 0 /media/sda1/out.wav
```

Host 侧（另一块板子）：

```bash
usb_ffs_demo host 200
```

如果要验证 split-read，建议直接使用：

设备侧：

```bash
g_cm_demo1 -p 0 -r 64 /media/sda1/out.wav
```

Host 侧：

```bash
usb_ffs_demo host 200
```

如果后续要覆盖更多 split-read 场景，建议优先测试：

- `-r 63`
- `-r 64`
- `-r 100`
- `-r 101`
- `-r 512`

### 2.7 VID/PID 一致性说明

当前 `demo1` 默认配置为：

```c
idVendor  = 0xABCD
idProduct = 0x0002
```

而 `usb_ffs_host_bulk_loopback_demo.c` 当前默认也是按：

```c
DEMO_VID = 0xABCD
DEMO_PID = 0x0002
```

去查找目标设备。

因此：

- 如果直接使用当前默认代码，host demo 可以直接联调
- 如果你修改了 `speaker_with_ffs.c` 里的 `VID/PID`
- 也需要同步修改 `usb_ffs_host_bulk_loopback_demo.c` 里的 `DEMO_VID / DEMO_PID`

否则 host demo 可能找不到目标设备。

### 2.8 快速验证建议

建议按以下顺序验证：

1. 先验证 speaker 功能
   - 看 PC 播放音频后设备端 WAV 文件是否正常生成
2. 再验证 FunctionFS loopback
   - 使用 `usb_ffs_demo host 200`
3. 最后验证停止路径
   - `g_cm_demo1 -s`
   - 再重新启动一轮，确认 init/deinit 可重复执行

---

## 3. 命令说明

### 3.1 控制台命令

```bash
g_cm_demo1 [-p <usb_port>] [-r [chunk]] [-s] <output_wav_path>
```

### 3.2 典型用法

启动：

```bash
g_cm_demo1 -p 0 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo1 -s
```

如果 demo 已经在运行，再次启动会返回 busy，需先执行：

```bash
g_cm_demo1 -s
```

---

## 4. 功能说明

### 4.1 UAC1 Speaker 部分

Speaker 路径负责：

- 接收 PC 端下发的 PCM 音频数据
- 将数据追加写入指定 WAV 文件
- 在 stream on/off 时更新 WAV 头
- 在 `on_config_changed()` 中同步当前协商出来的采样率、通道数和位宽

因此在 Host 切换不同音频格式时，设备端保存出来的 WAV 头也会跟着更新，不再固定写死为默认格式。

### 4.2 FunctionFS Bulk Loopback 部分

FunctionFS 路径负责：

- 等待 `/dev/ffs/ep0` 创建
- 向 `ep0` 写 descriptors 和 strings
- 打开 `/dev/ffs/ep1` 和 `/dev/ffs/ep2`
- 从 `ep2` 读取 host 发来的 bulk 数据
- 再原样写回 `ep1`

端点定义：

- `ep1`
  - bulk IN
  - device -> host
- `ep2`
  - bulk OUT
  - host -> device

当前接口字符串为：

```text
HcRTOS Bulk Loopback
```

当前 loopback buffer 大小为：

```c
FFS_LOOPBACK_BUF_SZ = 32 * 1024
```

并通过 `malloc/free` 在 FFS 线程中动态申请和释放。

当前也支持可选的 split-read 模式：

- 关闭时：沿用原先单次 `read()` 读取当前 host OUT 数据
- 开启时：使用多笔小长度 `read()`，拼完整一笔 host OUT 传输
- 命令行入口：`-r [chunk]`

### 4.3 当前阻塞模型

当前 `demo1` 的 FFS 线程中：

- `ep0` 事件等待使用 `poll()`
- bulk OUT `read()` 前使用 `poll()`
- bulk IN `write()` 前使用 `poll()`

这样可以让 stop/deinit、拔线、disconnect 等场景更容易正确唤醒阻塞 I/O。

---

## 5. 启停流程说明

### 5.1 启动流程

当前启动路径如下：

1. 创建 speaker WAV 上下文
2. 启动 FFS loopback 线程
3. FFS 线程等待 `/dev/ffs/ep0`
4. FFS 线程写 descriptors 和 strings
5. `hcusb_composite_init()` 继续完成 bind
6. FFS 线程继续打开 `ep1/ep2`
7. USB 切到 `MUSB_PERIPHERAL`
8. Host 开始枚举

一个关键约束是：

- 必须先启动 FFS 线程，再调用 `hcusb_composite_init()`

否则 `func_ffs` 的 `pre_bind()` 可能等不到用户态写 descriptors。

### 5.2 停止流程

停止命令：

```bash
g_cm_demo1 -s
```

当前 stop 路径会执行：

1. `hcusb_composite_deinit()`
2. 请求 FFS 线程退出
3. `pthread_join()` 等待线程收口
4. 关闭主线程持有的 `ep0`
5. 刷新 WAV 头并关闭 WAV 文件
6. 切回 `MUSB_HOST`

### 5.3 启动失败回滚

如果启动过程中出现：

- `pthread_create()` 失败
- `hcusb_composite_init()` 失败

当前 demo 也会做回滚，避免残留：

- 回收 FFS 线程
- 补关 `ep0`
- 关闭 WAV 文件
- 切回 `MUSB_HOST`

---

## 6. 代码结构说明

### 6.1 主要功能块

`speaker_with_ffs.c` 主要包含以下几部分：

- `speaker` 相关上下文和回调
  - WAV 文件保存
  - UAC Speaker 回调处理
- `FunctionFS` 描述符和字符串
- `FFS loopback` 线程
- `Composite gadget` 组装
- 启停 helper 和失败回滚逻辑

### 6.2 主要 helper

当前版本中，生命周期已经拆成若干 helper，便于用户后续扩展：

- `demo1_prepare_spk()`
- `demo1_start_ffs_thread()`
- `demo1_stop_ffs_thread()`
- `demo1_close_ffs_ep0()`
- `demo1_cleanup_spk()`
- `demo1_stop_running()`

如果后续你要把 `speaker + ffs` 改成别的组合，建议继续保持这种拆分方式，而不要把所有启停逻辑重新揉回一个大函数中。

---

## 7. 参考资源

### 7.1 本 demo 源码

```text
components/cmds/source/usb/gadget_composite_manager/demo1/speaker_with_ffs.c
```

### 7.2 FunctionFS host 测试 case

```text
components/cmds/source/usb/gadget_ffs_demos/usb_ffs_host_bulk_loopback_demo.c
```

### 7.3 相关总文档

```text
document/HcRTOS USB Gadget Composite Manager 用户使用说明.md
```

---

## 8. 常见问题

### Q1: speaker 功能正常，但 host 侧 `usb_ffs_demo host 200` 找不到设备？

**A：**

先检查 `VID/PID` 是否一致。

当前默认值为：

- `speaker_with_ffs.c`
  - `0xABCD:0x0002`
- `usb_ffs_host_bulk_loopback_demo.c`
  - `0xABCD:0x0002`

如果你改过其中一边，就要同步另一边。

### Q2: 为什么 FunctionFS 路径要依赖另一个 host demo 来验证？

**A：**

因为这个 demo 的主要目标是展示 `Composite Manager` 的组合用法，不是单独承担完整的 FunctionFS host 工具角色。

所以仓库里提供了独立的：

- `usb_ffs_host_bulk_loopback_demo.c`

用于快速完成 host 侧 bulk loopback 验证。

### Q3: 停止后再次启动失败怎么办？

**A：**

先确认是否执行过：

```bash
g_cm_demo1 -s
```

如果 stop 路径正常执行，当前 demo 已经支持：

- deinit
- FFS 线程退出
- endpoint 关闭
- 切回 Host 模式

再重新启动应能恢复正常。

### Q4: 这个 demo 的重点是什么？

**A：**

这份 demo 的重点不是把所有 FFS 压测逻辑都塞进来，而是展示：

- `Composite Manager` 如何组合 `UAC1 + FunctionFS`
- `speaker + ffs` 在同一个 composite gadget 中如何协同工作
- 生命周期和失败回滚该如何组织

单独的 FunctionFS 驱动专项验证，仍建议继续使用：

- `components/cmds/source/usb/gadget_ffs_demos/usb_ffs_gadget_loopback_demo.c`

---

**文档版本：** v1.0
**最后更新：** 2026-03-23
