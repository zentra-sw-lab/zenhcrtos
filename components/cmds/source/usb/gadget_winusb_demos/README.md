# WinUSB Gadget Demo 用户使用说明

\[TOC]

## 1. 概述

本目录用于集中放置 WinUSB gadget 的板端 demo、主机侧 loopback demo，以及最常用的联调说明。

当前 WinUSB demo 已收口为两套用法：

- **v2 API demo**
  - `g_winusb`
  - `g_winusb_demo`
- **legacy compatibility demo**
  - `g_winusb_legacy`
  - `g_winusb_legacy_demo`

推荐原则：

- **新代码优先使用 v2**
- legacy 仅用于兼容性验证
- 当前提供两种 WinUSB loopback 验证方式：
  - 方式 1：板端 WinUSB gadget + PC 侧 Python 脚本 `test_winusb.py`
  - 方式 2：板端 WinUSB gadget + 另一块板子的 `libusb` host demo

本目录源码位置：

```
components/cmds/source/usb/gadget_winusb_demos/
├── README.md
├── test_winusb.py
├── usb_winusb_host_bulk_loopback_demo.c
├── usb_gadget_cmd_winusb.c
├── usb_gadget_cmd_winusb_legacy.c
├── winusb_loopback_demo.c
└── winusb_loopback_demo.h
```

***

## 2. 快速上手

### 2.1 编译配置

在 `menuconfig` 中至少需要使能：

```text
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_WINUSB
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_WINUSB
```

编译命令：

```bash
make usbdriver-rebuild cmds-rebuild all
```

如果本次只修改了命令层 demo，也可以使用：

```bash
make cmds-rebuild all
```

### 2.2 最快验证 v2 路径

当前推荐的 v2 loopback 验证方式有两种：

- 方式 A：使用 Windows 主机上的 Python 脚本
- 方式 B：使用另一块板子的 `libusb` host demo

如果只是第一次联调，建议先走方式 A；如果希望完全在板端完成 USB host/device 联调，则可使用方式 B。

#### 2.2.1 使用 PC 端 Python 脚本做 loopback 验证

板端：

```text
usb g_winusb -p 0 -v 0xABCD -d 0x1230   ## 配置 usb0 为 WinUSB gadget，并指定 VID/PID
usb g_winusb_demo -p 0                  ## 应用端启动一个 loopback demo，绑定 /dev/winusb0
```

PC 端：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230
```

#### 2.2.2 使用板端 `libusb` host demo 做 loopback 验证

设备端板子：

```text
usb g_winusb -p 1 -v 0xABCD -d 0x1230   ## 将 usb1 配置为 WinUSB gadget
usb g_winusb_demo -p 1                  ## 在 /dev/winusb1 上启动 loopback demo
```

主机端板子：

```text
usb_winusb_host_demo host               ## 默认测试 0xABCD:0x1230，长度 100B~512KB，共 100 次
```

如果设备端使用了不同的 `VID/PID`，主机端也可以显式指定：

```text
usb_winusb_host_demo host 0xABCD 0x1231
usb_winusb_host_demo host 0xABCD 0x1230 200
```

如果你想验证 split read：

#### 板端

```text
usb g_winusb_demo -p 0 -r 60            ## 应用端按每次 read 60 字节的方式启动 loopback，用于测试 split read
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230
```

### 2.3 最快验证 legacy 路径

#### 板端

```text
usb g_winusb_legacy -p 0                ## 用 legacy API 将 usb0 配置为 WinUSB gadget
usb g_winusb_legacy_demo                ## 应用端启动 legacy loopback demo，绑定 /dev/winusb
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py
```

### 2.4 最常用停止命令

#### v2

```text
usb g_winusb_demo -s -p 0               ## 先停止应用层 loopback demo
usb g_winusb -s -p 0                    ## 再停止 usb0 对应的 WinUSB gadget
```

#### legacy

```text
usb g_winusb_legacy_demo -s             ## 先停止 legacy loopback demo
usb g_winusb_legacy -s -p 0             ## 再停止 legacy WinUSB gadget
```

***

## 3. 命令说明

## 3.1 `g_winusb`（v2，推荐）

作用：

- 使用重构后的 WinUSB v2 API 初始化 gadget
- 支持多实例 / 显式端口
- 对应设备节点为 `/dev/winusb0`、`/dev/winusb1`

### 常用命令

启动 usb0：

```text
usb g_winusb -p 0
```

启动 usb1：

```text
usb g_winusb -p 1
```

自定义 `VID/PID/Serial`：

```text
usb g_winusb -p 0 -v 0xABCD -d 0x1230 -n WINUSB-P0
usb g_winusb -p 1 -v 0xABCD -d 0x1231 -n WINUSB-P1
```

停止全部实例：

```text
usb g_winusb -s
```

停止指定端口：

```text
usb g_winusb -s -p 0
usb g_winusb -s -p 1
```

### 说明

- `g_winusb` 当前默认走：
  - `hcusb_gadget_winusb_get_default_config()`
  - `hcusb_gadget_winusb_init_v2()`
  - `hcusb_gadget_winusb_specified_init_v2()`
- 启动时会先打印：
  - `default config`
  - `effective config`
- 方便用户直接看到默认 WinUSB 参数，以及 `-v/-d/-n` 覆盖后的最终生效参数

## 3.2 `g_winusb_demo`（v2 loopback）

作用：

- 在 `/dev/winusbN` 上启动回环 worker

### 常用命令

启动 usb0 loopback：

```text
usb g_winusb_demo -p 0
```

启动 usb1 loopback：

```text
usb g_winusb_demo -p 1
```

以小块 `read()` 测 split read：

```text
usb g_winusb_demo -p 0 -r 60
```

停止指定端口 worker：

```text
usb g_winusb_demo -s -p 0
usb g_winusb_demo -s -p 1
```

停止全部 worker：

```text
usb g_winusb_demo -s
```

### 说明

- `g_winusb_demo` 现在**必须显式指定** **`-p`**
- `v2` 路径不再暴露 `/dev/winusb`
- `-r` 表示每次 `read()` 的长度
- demo 会把多次 `read()` 聚合到一个更大的 buffer 后，再统一回写给 Host

## 3.3 `g_winusb_legacy`（legacy compatibility）

作用：

- 使用 legacy API 初始化单实例 WinUSB gadget
- 兼容性验证专用

### 常用命令

启动 legacy gadget 到 usb0：

```text
usb g_winusb_legacy -p 0
```

启动 legacy gadget 到 usb1：

```text
usb g_winusb_legacy -p 1
```

停止 legacy gadget：

```text
usb g_winusb_legacy -s
usb g_winusb_legacy -s -p 0
usb g_winusb_legacy -s -p 1
```

### 说明

- legacy 保持单实例模型
- legacy 只暴露 `/dev/winusb`
- 不额外扩展 `VID/PID/Serial` 配置入口

## 3.4 `g_winusb_legacy_demo`

作用：

- 在 `/dev/winusb` 上启动 legacy loopback worker

### 常用命令

启动：

```text
usb g_winusb_legacy_demo
```

停止：

```text
usb g_winusb_legacy_demo -s
```

***

## 4. Windows 主机侧脚本

主机脚本：

- `test_winusb.py`

功能：

- 枚举 USB 设备
- 选择目标 WinUSB 设备
- 向 Bulk OUT 发送数据
- 从 Bulk IN 读取回环结果
- 对接收数据做**完整字节比对**

### 4.1 前置条件（Windows）

- Windows 10/11
- Python 3.8+
- 安装 `pyusb`
- 目标设备已绑定 WinUSB 驱动

安装依赖：

```powershell
pip install pyusb
```

### 4.2 常用命令

列出当前 USB 设备：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --list-only
```

按 `VID/PID` 测试：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230
```

按 `Serial` 精确选择：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230 --serial WINUSB-P0
```

固定长度覆盖：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230 --lengths 512,1024,1536,4096,32768,2097152
```

调整 timeout 与读分片大小：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --timeout 20000 --read-chunk 262144
```

### 4.3 脚本参数

- `--vid` / `--pid`
- `--serial`
- `--bus`
- `--addr`
- `--list-only`
- `--timeout`
- `--count`
- `--read-chunk`
- `--lengths`

### 4.4 数据校验说明

脚本会：

- 生成随机发送数据
- 完整读回数据
- 对 `received` 与 `sent` 做逐字节比较

也就是说，它不是只验证“能否收到数据”，而是验证：

- 收到的长度是否正确
- 收到的内容是否完全一致

### 4.5 板端 `libusb` host loopback demo

除 Windows Python 脚本外，本目录还提供了一个 C 版 `libusb` host bulk loopback demo：

- `usb_winusb_host_bulk_loopback_demo.c`

作用：

- 在板端 USB host 模式下枚举目标 WinUSB gadget
- 查找 vendor-specific + bulk in/out 接口
- 向 Bulk OUT 发送随机数据
- 从 Bulk IN 读回数据并做完整字节比对

默认行为：

- 默认目标 `VID/PID`：`0xABCD:0x1230`
- 默认随机长度范围：`100B ~ 512KB`
- 默认测试次数：`100`
- 不跳过 `512` 字节对齐长度

常用命令：

```text
usb_winusb_host_demo host
usb_winusb_host_demo host 0xABCD 0x1231
usb_winusb_host_demo host 0xABCD 0x1230 200
```

***

## 5. 典型验证场景

## 5.1 单端口 v2 回环

#### 方式 A：Windows Python

```text
usb g_winusb -p 0 -v 0xABCD -d 0x1230
usb g_winusb_demo -p 0
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230
```

#### 方式 B：板端 `libusb` host

设备端板子：

```text
usb g_winusb -p 1 -v 0xABCD -d 0x1230
usb g_winusb_demo -p 1
```

主机端板子：

```text
usb_winusb_host_demo host
```

## 5.2 双端口 v2

#### 板端

```text
usb g_winusb -p 0 -v 0xABCD -d 0x1230
usb g_winusb -p 1 -v 0xABCD -d 0x1231
usb g_winusb_demo -p 0
usb g_winusb_demo -p 1
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1231
```

## 5.3 split read

#### 板端

```text
usb g_winusb -p 0 -v 0xABCD -d 0x1230
usb g_winusb_demo -p 0 -r 60
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x1230 --lengths 512,1024,1536,4096,32768,2097152
```

## 5.4 legacy 兼容验证

#### 板端

```text
usb g_winusb_legacy -p 0
usb g_winusb_legacy_demo
```

#### Windows

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py
```

***

## 6. 当前设备节点语义

### 6.1 legacy

只暴露：

- `/dev/winusb`

### 6.2 v2

只暴露：

- `/dev/winusb0`
- `/dev/winusb1`

### 6.3 说明

当前已经不再保留“一个实例同时暴露 alias 和端口节点”的旧语义，目的是避免应用层误用多个节点操作同一个实例。

***

## 7. 源码位置

板端 demo 源码：

- `components/cmds/source/usb/gadget_winusb_demos/usb_gadget_cmd_winusb.c`
- `components/cmds/source/usb/gadget_winusb_demos/usb_gadget_cmd_winusb_legacy.c`
- `components/cmds/source/usb/gadget_winusb_demos/winusb_loopback_demo.c`
- `components/cmds/source/usb/gadget_winusb_demos/winusb_loopback_demo.h`

Windows 主机脚本：

- `components/cmds/source/usb/gadget_winusb_demos/test_winusb.py`

板端 `libusb` host demo：

- `components/cmds/source/usb/gadget_winusb_demos/usb_winusb_host_bulk_loopback_demo.c`

WinUSB 对外头文件：

- `components/kernel/source/include/kernel/drivers/hcusb_gadget_winusb.h`
- `components/kernel/source/include/kernel/drivers/hcusb.h`

当前真实参与构建的 WinUSB 驱动实现：

- `output/build/usbdriver-ebc35d0ad532209acce23dc71a159f7263c95a7d/drivers/usb/gadget/legacy/winusb.c`
- `output/build/usbdriver-ebc35d0ad532209acce23dc71a159f7263c95a7d/drivers/usb/gadget/function/f_winusb.c`
- `output/build/usbdriver-ebc35d0ad532209acce23dc71a159f7263c95a7d/drivers/usb/gadget/function/g_winusb.h`

***

## 8. 当前验证结论

截至当前版本，以下内容已经通过构建或实机验证：

- legacy 单实例路径
- v2 单端口与双端口路径
- split read
- abort / disconnect
- 硬件拔线
- `2MB` 大包回环
- `512/1024/1536/4096/32768/2097152` 固定长度回环
- family mismatch 拦截

当前仍建议后续补测：

- Full Speed 下 `hostout_buf_sz` 与真实 `maxpacket` 的窗口语义

***

## 9. 说明

原 `test_winusb_gadget.md` 的有效内容已经并入本 README。

后续如果继续维护 WinUSB demo 的测试说明，请优先更新本文件，避免同一目录下出现两份长期分叉的使用文档。
