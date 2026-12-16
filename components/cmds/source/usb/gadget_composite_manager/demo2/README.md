# demo2 用户使用说明: UAC1 Speaker + Mass Storage

[TOC]

## 1. 概述

`demo2` 是基于 `USB Composite Manager` 的一个组合示例，用于展示如何在应用层把两个 USB function 组合成一个复合设备：

- `UAC1 Speaker`
  - Host -> Device
  - 设备端接收 PCM 数据并保存为 WAV 文件
- `Mass Storage`
  - 向 Host 暴露一个 MSC 盘符
  - 后端由 demo 内部自动创建的 `10MB FAT ramdisk` 提供

对应源码：

- `components/cmds/source/usb/gadget_composite_manager/demo2/speaker_with_msc.c`

这个 demo 的定位是：

- 演示 `Composite Manager + UAC1 + MSC` 的基本使用方式
- 给后续用户扩展 `speaker + storage` 类组合提供一个简单直接的参考模板

---

## 2. 快速上手

### 2.1 示例源码和说明文档位置

本 demo 的源码和说明文档位于：

```text
components/cmds/source/usb/gadget_composite_manager/demo2/
├── speaker_with_msc.c
└── README.md
```

### 2.2 编译配置

在 `menuconfig` 中至少需要使能：

```text
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_COMPOSITE
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_UAC1
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_MASS_STORAGE
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER
```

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
g_cm_demo2 -p 0 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo2 -s
```

参数说明：

- `-p <port>`
  - USB 端口号，默认 `0`
- `/media/sda1/out.wav`
  - 保存 Host 下发 PCM 数据的 WAV 文件路径
- `-s`
  - 停止当前 demo，并执行 deinit / 文件收尾 / ramdisk 释放 / 切回 Host 模式

### 2.5 内部 ramdisk 说明

当前 `demo2` 不再要求用户传入 `lun_path`。

启动时 demo 会自动执行：

1. `malloc` 一个 `10MB` buffer
2. `ramdisk_register()` 注册为 `/dev/ram11`
3. `mkfatfs("/dev/ram11")` 格式化为 FAT 文件系统
4. 将 `/dev/ram11` 作为 MSC 的 `LUN0`

因此 PC 端枚举到的 Mass Storage 盘符，对应后端就是 demo 内部自动准备好的 RAM disk。

注意：

- 这个 MSC 后端是运行期 RAM 中的临时介质
- 执行 `g_cm_demo2 -s`、重新上电或异常退出后，盘内数据都不会保留

### 2.6 快速验证建议

建议按以下顺序验证：

1. 设备侧执行：

```bash
g_cm_demo2 -p 0 /media/sda1/out.wav
```

2. 将设备连接到 PC。

3. 在 PC 端检查是否同时识别到：

- USB Audio Speaker
- USB Mass Storage 盘符

4. 在 PC 端播放任意音频，确认设备端 WAV 文件增长。

5. 在 PC 端访问 MSC 盘符，确认盘符可见且读写行为符合预期。

建议顺手做一个最小读写验证：

- 在 PC 端往盘符里写一个小文件
- 执行 `g_cm_demo2 -s`
- 再次启动后确认该文件不会保留

6. 停止 demo：

```bash
g_cm_demo2 -s
```

7. 检查设备端 WAV 文件是否可正常播放。

---

## 3. 命令说明

### 3.1 控制台命令

```bash
g_cm_demo2 [-p <usb_port>] [-s] <output_wav_path>
```

### 3.2 典型用法

启动：

```bash
g_cm_demo2 -p 0 /media/sda1/out.wav
```

停止：

```bash
g_cm_demo2 -s
```

如果 demo 已经在运行，再次启动会返回 busy，需先执行：

```bash
g_cm_demo2 -s
```

### 3.3 参数顺序说明

命令中的非选项参数当前只有一个：

1. `output_wav_path`

例如：

```bash
g_cm_demo2 -p 0 /media/sda1/out.wav
```

其中：

- `/media/sda1/out.wav` 是 speaker 保存音频的输出文件

---

## 4. 功能说明

### 4.1 UAC1 Speaker 部分

Speaker 路径负责：

- 接收 PC 端下发的 PCM 音频数据
- 将数据追加写入指定 WAV 文件
- 在 stream on/off 时更新 WAV 头
- 在 `on_config_changed()` 中同步当前协商出来的采样率、通道数和位宽

因此在 Host 切换不同音频格式时，设备端保存出来的 WAV 头也会跟着更新。

### 4.2 MSC 部分

MSC 路径负责：

- 自动创建 `/dev/ram11`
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
device    = /dev/ram11
```

### 4.3 当前组合特点

这个 demo 没有 FunctionFS 用户态线程，因此整体结构比 `demo1` 更简单：

- 没有 `/dev/ffs/ep0` 等待流程
- 没有 descriptors 写入流程
- 没有额外的 FFS 线程启停和 endpoint 收口逻辑

它更适合作为：

- 最小复合设备组合示例
- `speaker + storage` 场景的扩展起点

---

## 5. 启停流程说明

### 5.1 启动流程

当前启动路径如下：

1. 解析参数，得到 WAV 输出路径
2. 创建 speaker WAV 上下文
3. 创建内部 `10MB` ramdisk，并格式化为 FAT
4. 组装 `hcusb_composite_gadget`
5. 调用 `hcusb_composite_init()`
6. 切换到 `MUSB_PERIPHERAL`
7. Host 开始枚举 speaker 和 MSC

### 5.2 停止流程

停止命令：

```bash
g_cm_demo2 -s
```

当前 stop 路径会执行：

1. `hcusb_composite_deinit()`
2. 刷新 WAV 头并关闭 WAV 文件
3. `unlink("/dev/ram11")` 释放 ramdisk
4. 切回 `MUSB_HOST`

### 5.3 启动失败回滚

如果启动过程中出现：

- WAV 文件创建失败
- ramdisk 创建失败
- `hcusb_composite_init()` 失败

当前 demo 也会做回滚，避免残留：

- 关闭 WAV 文件
- 释放 ramdisk
- 释放上下文
- 切回 `MUSB_HOST`

---

## 6. 代码结构说明

### 6.1 主要功能块

`speaker_with_msc.c` 主要包含以下几部分：

- `speaker` 相关上下文和回调
  - WAV 文件保存
  - UAC Speaker 回调处理
- `ramdisk` 创建、格式化和释放
- `MSC` 配置组装
- `Composite gadget` 组装
- 启停流程和 stop 处理

### 6.2 结构特点

和 `demo1` 相比，`demo2` 的结构仍然更轻：

- 没有额外工作线程
- 没有用户态 endpoint 操作
- 但现在内建了一个自动创建的 MSC 后端 ramdisk

如果后续只需要组合标准 function，而不涉及 FunctionFS，建议优先参考这个 demo。

---

## 7. 参考资源

### 7.1 本 demo 源码

```text
components/cmds/source/usb/gadget_composite_manager/demo2/speaker_with_msc.c
```

### 7.2 相关总文档

```text
document/HcRTOS USB Gadget Composite Manager 用户使用说明.md
```

### 7.3 单独 UAC 用户文档

```text
document/HcRTOS USB Gadget UAC 用户使用说明.md
```

---

## 8. 常见问题

### Q1: PC 端只识别到 speaker，没有识别到 MSC 盘符？

**A：**

先检查：

1. 内部 ramdisk 是否成功创建
2. `BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_MASS_STORAGE` 是否已使能
3. `hcusb_composite_init()` 是否成功
4. PC 端是否正确完成枚举

### Q2: WAV 文件正常生成，但 MSC 盘符访问异常？

**A：**

优先检查：

- `ramdisk_register()` 是否成功
- `mkfatfs("/dev/ram11")` 是否成功
- PC 端是否把该 MSC 盘符识别成 FAT 文件系统

### Q3: 这个 demo 和 demo1 的主要区别是什么？

**A：**

`demo2` 组合的是：

- `UAC1 Speaker + MSC`

而 `demo1` 组合的是：

- `UAC1 Speaker + FunctionFS`

因此：

- `demo2` 更简单，更适合演示标准 function 的组合
- `demo1` 更适合展示带用户态 FunctionFS 线程的组合方式

### Q4: 停止后再次启动失败怎么办？

**A：**

先确认是否执行过：

```bash
g_cm_demo2 -s
```

如果 stop 路径正常执行，当前 demo 已经支持：

- deinit
- WAV 文件收尾
- ramdisk 释放
- 切回 Host 模式

再重新启动应能恢复正常。

---

**文档版本：** v1.0
**最后更新：** 2026-04-03
