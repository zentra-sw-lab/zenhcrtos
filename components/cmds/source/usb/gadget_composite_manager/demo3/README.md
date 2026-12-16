# demo3 用户使用说明: UAC1 Speaker + FunctionFS Bulk Loopback + Mass Storage

[TOC]

## 1. 概述

`demo3` 是基于 `USB Composite Manager` 的一个三功能组合示例，用于展示如何在应用层把以下三个 USB function 组合成一个复合设备：

- `UAC1 Speaker`
  - Host -> Device
  - 设备端接收 PCM 数据并保存为 WAV 文件
- `FunctionFS Bulk Loopback`
  - Host -> Device 通过 bulk OUT 发送数据
  - Device -> Host 通过 bulk IN 原样回环数据
- `Mass Storage`
  - 向 Host 暴露一个 MSC 盘符
  - 后端不是外部传参，而是 demo 内部自动创建的 `10MB FAT ramdisk`

对应源码：

- `components/cmds/source/usb/gadget_composite_manager/demo3/speaker_with_ffs_msc.c`

这个 demo 的定位是：

- 演示 `Composite Manager + UAC1 + FunctionFS + MSC` 的组合方式
- 提供一个可直接扩展的三功能 composite 参考模板
- 作为 `demo1` 和 `demo2` 的合并增强版，用于验证 `speaker + ffs + storage` 的协同工作

---

## 2. 快速上手

### 2.1 示例源码和说明文档位置

本 demo 的源码和说明文档位于：

```text
components/cmds/source/usb/gadget_composite_manager/demo3/
├── speaker_with_ffs_msc.c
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
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_MASS_STORAGE
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER
CONFIG_CMDS_USB_GADGET_FFS
```

说明：

- `CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER` 用于编译 `g_cm_demo3`
- `CONFIG_CMDS_USB_GADGET_FFS` 用于编译 `usb_ffs_demo`，方便验证本 demo 中的 FunctionFS loopback 路径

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
g_cm_demo3 -p 0 /media/sda1/out.wav
```

启用 split-read（示例 chunk=64）：

```bash
g_cm_demo3 -p 0 -r 64 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo3 -s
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
  - 停止当前 demo，并执行 deinit / 线程退出 / 文件收尾 / ramdisk 释放 / 切回 Host 模式

### 2.5 内部 ramdisk 说明

当前 `demo3` 和现在的 `demo2` 一样，都不再要求用户传入 `lun_path`。

启动时 demo 会自动执行：

1. `malloc` 一个 `10MB` buffer
2. `ramdisk_register()` 注册为 `/dev/ram10`
3. `mkfatfs("/dev/ram10")` 格式化为 FAT 文件系统
4. 将 `/dev/ram10` 作为 MSC 的 `LUN0`

因此 PC 端枚举到的 Mass Storage 盘符，对应后端就是 demo 内部自动准备好的 RAM disk。

注意：

- 这个 MSC 后端是运行期 RAM 中的临时介质
- 执行 `g_cm_demo3 -s`、重新上电或异常退出后，盘内数据都不会保留

### 2.6 快速验证建议

建议按以下顺序验证：

1. 设备侧执行：

```bash
g_cm_demo3 -p 0 /media/sda1/out.wav
```

2. 将设备连接到 PC。

3. 在 PC 端检查是否同时识别到：

- USB Audio Speaker
- USB Mass Storage 盘符
- FunctionFS 对应的 vendor bulk 接口

4. 在 PC 端播放任意音频，确认设备端 WAV 文件增长。

5. 在 PC 端访问 MSC 盘符，确认可枚举、可读写、可识别为 FAT。

6. 在 Host 侧执行 bulk loopback 测试：

```bash
usb_ffs_demo host 200
```

如果要验证 split-read，建议直接使用：

设备侧：

```bash
g_cm_demo3 -p 0 -r 64 /media/sda1/out.wav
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

7. 停止 demo：

```bash
g_cm_demo3 -s
```

8. 检查设备端 WAV 文件是否可正常播放。

### 2.7 VID/PID 一致性说明

当前 `demo3` 默认配置为：

```c
idVendor  = 0xABCD
idProduct = 0x0004
```

如果 Host 侧 `usb_ffs_host_bulk_loopback_demo.c` 仍按旧的 `VID/PID` 查找设备，则需要同步调整它的：

- `DEMO_VID`
- `DEMO_PID`

否则 host demo 可能找不到当前 `demo3` 暴露出来的目标设备。

---

## 3. 命令说明

### 3.1 控制台命令

```bash
g_cm_demo3 [-p <usb_port>] [-r [chunk]] [-s] <output_wav_path>
```

### 3.2 典型用法

启动：

```bash
g_cm_demo3 -p 0 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo3 -s
```

如果 demo 已经在运行，再次启动会返回 busy，需先执行：

```bash
g_cm_demo3 -s
```

### 3.3 与 demo2 的参数差异

`demo2` 现在的命令格式为：

```bash
g_cm_demo2 [-p <usb_port>] [-s] <output_wav_path>
```

而 `demo3` 同样不需要 `lun_path`，只是比 `demo2` 多了 FunctionFS 参数：

```bash
g_cm_demo3 [-p <usb_port>] [-r [chunk]] [-s] <output_wav_path>
```

---

## 4. 功能说明

### 4.1 UAC1 Speaker 部分

Speaker 路径负责：

- 接收 PC 端下发的 PCM 音频数据
- 将数据追加写入指定 WAV 文件
- 在 stream on/off 时更新 WAV 头
- 在 `on_config_changed()` 中同步当前协商出来的采样率、通道数和位宽

因此在 Host 切换不同音频格式时，设备端保存出来的 WAV 头也会跟着更新。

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

当前也支持可选的 split-read 模式：

- 关闭时：沿用原先单次 `read()` 读取当前 host OUT 数据
- 开启时：使用多笔小长度 `read()`，拼完整一笔 host OUT 传输
- 命令行入口：`-r [chunk]`

### 4.3 MSC 部分

MSC 路径负责：

- 自动创建 `/dev/ram10`
- 用 `mkfatfs()` 将其格式化为 FAT 文件系统
- 以单 LUN 模式向 PC 暴露一个 Mass Storage 盘符

当前 demo 使用单 LUN 模式：

```c
num_luns = 1
```

当前默认 ramdisk 参数为：

```c
size      = 10 * 1024 * 1024
sectsize  = 512
device    = /dev/ram10
```

### 4.4 当前组合特点

这个 demo 同时包含了：

- `demo1` 的 FFS 用户态线程模型
- `demo2` 的 MSC 组合方式
- 一个内部自动创建的 MSC 后端

因此它比 `demo1` 和 `demo2` 都更完整，也更适合作为后续三功能 composite 的基础模板。

---

## 5. 启停流程说明

### 5.1 启动流程

当前启动路径如下：

1. 创建 speaker WAV 上下文
2. 创建内部 `10MB` ramdisk，并格式化为 FAT
3. 启动 FFS loopback 线程
4. FFS 线程等待 `/dev/ffs/ep0`
5. FFS 线程写 descriptors 和 strings
6. `hcusb_composite_init()` 继续完成 bind
7. FFS 线程继续打开 `ep1/ep2`
8. USB 切到 `MUSB_PERIPHERAL`
9. Host 开始枚举 speaker / FFS / MSC

一个关键约束是：

- 必须先启动 FFS 线程，再调用 `hcusb_composite_init()`

否则 `func_ffs` 的 `pre_bind()` 可能等不到用户态写 descriptors。

### 5.2 停止流程

停止命令：

```bash
g_cm_demo3 -s
```

当前 stop 路径会执行：

1. `hcusb_composite_deinit()`
2. 请求 FFS 线程退出
3. `pthread_join()` 等待线程收口
4. 关闭主线程持有的 `ep0`
5. 刷新 WAV 头并关闭 WAV 文件
6. `unlink("/dev/ram10")` 释放 ramdisk
7. 切回 `MUSB_HOST`

### 5.3 启动失败回滚

如果启动过程中出现：

- WAV 文件创建失败
- ramdisk 创建失败
- `pthread_create()` 失败
- `hcusb_composite_init()` 失败

当前 demo 也会做回滚，避免残留：

- 回收 FFS 线程
- 释放 ramdisk
- 关闭 WAV 文件
- 切回 `MUSB_HOST`

---

## 6. 代码结构说明

### 6.1 主要功能块

`speaker_with_ffs_msc.c` 主要包含以下几部分：

- `speaker` 相关上下文和回调
  - WAV 文件保存
  - UAC Speaker 回调处理
- `FunctionFS` 描述符和字符串
- `FFS loopback` 线程
- `ramdisk` 创建、格式化和释放
- `MSC` 配置组装
- `Composite gadget` 组装
- 启停 helper 和失败回滚逻辑

### 6.2 主要 helper

当前版本中，生命周期已经拆成若干 helper，便于用户后续扩展：

- `demo3_prepare_spk()`
- `demo3_prepare_ramdisk()`
- `demo3_cleanup_ramdisk()`
- `demo3_start_ffs_thread()`
- `demo3_stop_ffs_thread()`
- `demo3_close_ffs_ep0()`
- `demo3_cleanup_spk()`
- `demo3_stop_running()`

如果后续你要继续加别的 function，建议继续沿用这种拆分方式，保持启动、停止、失败回滚逻辑清晰可维护。

---

## 7. 参考资源

### 7.1 本 demo 源码

```text
components/cmds/source/usb/gadget_composite_manager/demo3/speaker_with_ffs_msc.c
```

### 7.2 相关 demo

```text
components/cmds/source/usb/gadget_composite_manager/demo1/speaker_with_ffs.c
components/cmds/source/usb/gadget_composite_manager/demo2/speaker_with_msc.c
```

### 7.3 FunctionFS host 测试 case

```text
components/cmds/source/usb/gadget_ffs_demos/usb_ffs_host_bulk_loopback_demo.c
```

### 7.4 相关总文档

```text
document/HcRTOS USB Gadget Composite Manager 用户使用说明.md
```

---

## 8. 常见问题

### Q1: PC 端只识别到 speaker / MSC，没有完成 FunctionFS host 侧验证？

**A：**

先确认：

1. `CONFIG_CMDS_USB_GADGET_FFS` 已使能
2. Host 侧使用了合适的 bulk loopback 测试工具
3. Host 侧查找设备的 `VID/PID` 与 `demo3` 当前配置一致

建议直接使用仓库中的：

- `usb_ffs_demo host 200`

做第一轮联调。

### Q2: 为什么 demo2 / demo3 都不再传 `lun_path`？

**A：**

因为这轮 demo 的目标之一，就是把带 storage 的组合做成“开箱可跑”的模板。

所以这里把 MSC 后端也内建了：

- 自动 `malloc` 10MB buffer
- 自动注册 `/dev/ram10`
- 自动 `mkfatfs`

这样启动命令更简单，也更适合做板端直接验证。

### Q3: 停止后再次启动失败怎么办？

**A：**

先确认是否执行过：

```bash
g_cm_demo3 -s
```

如果 stop 路径正常执行，当前 demo 已经支持：

- composite deinit
- FFS 线程退出
- WAV 文件收尾
- ramdisk 释放
- 切回 Host 模式

再重新启动应能恢复正常。

### Q4: 这个 demo 和 demo1/demo2 的主要关系是什么？

**A：**

可以把它理解成：

- 以 `demo1` 为主骨架
  - 复用 speaker + ffs 的组合方式和 FFS 线程模型
- 再把 `demo2` 的 MSC function 接进来
  - 但 MSC 后端改成了内部自动创建的 ramdisk

所以 `demo3` 更像是对 `demo1` 和 `demo2` 的合并增强版。

---

**文档版本：** v1.0
**最后更新：** 2026-04-03
