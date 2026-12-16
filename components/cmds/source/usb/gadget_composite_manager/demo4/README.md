# demo4 用户使用说明: WinUSB(v2) + Mass Storage

[TOC]

## 1. 概述

`demo4` 是基于 `USB Composite Manager` 的 WinUSB 组合示例，用于展示如何把两个 USB function 组合成一个复合设备：

- `WinUSB`
  - 采用 v2 风格配置
  - 暴露显式端口节点 `/dev/winusb0` 或 `/dev/winusb1`
  - demo 内置 bulk loopback worker，方便配合 PC 端脚本验证
- `Mass Storage`
  - 向 Host 暴露一个 MSC 盘符
  - 后端由 demo 内部自动创建的 `10MB FAT ramdisk` 提供

对应源码：

- `components/cmds/source/usb/gadget_composite_manager/demo4/winusb_with_msc.c`

这个 demo 的重点是展示 WinUSB gadget 在 Composite Manager 中的配置方式，包括：

- USB 设备身份信息：`VID/PID/manufacturer/product/serial`
- WinUSB/WCID 信息：`wcid_vendor_code/interface_name/compat_id`
- Windows 扩展属性：`DeviceInterfaceGUID`
- 运行参数：`rx_idle_timeout_ms/hostout_buf_sz`

`demo4` 不使用 legacy `/dev/winusb` 单实例节点，新代码应使用 `/dev/winusbN`。

---

## 2. 快速上手

### 2.1 编译配置

在 `menuconfig` 中至少需要使能：

```text
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_COMPOSITE
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_WINUSB
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_MASS_STORAGE
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_COMPOSITE_MANAGER
```

### 2.2 编译命令

```bash
make kernel-rebuild cmds-rebuild usbdriver-rebuild all
```

### 2.3 设备侧启动命令

```bash
g_cm_demo4 -p 0
```

停止：

```bash
g_cm_demo4 -s
```

参数说明：

- `-p <port>`
  - USB 端口号，默认 `0`
- `-s`
  - 停止当前 demo，并执行 deinit / loopback 线程退出 / ramdisk 释放 / 切回 Host 模式

### 2.4 Windows PC 侧 WinUSB loopback 验证

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x0005 --serial CM-WINUSB-MSC-P0
```

如果使用 `-p 1` 启动，serial 会变为：

```text
CM-WINUSB-MSC-P1
```

对应验证命令：

```powershell
python .\components\cmds\source\usb\gadget_winusb_demos\test_winusb.py --vid 0xABCD --pid 0x0005 --serial CM-WINUSB-MSC-P1
```

### 2.5 MSC 验证

PC 端应同时识别到一个 Mass Storage 盘符。建议做一个最小读写验证：

1. PC 端往盘符中写入一个小文件
2. 执行 `g_cm_demo4 -s`
3. 再次启动 `g_cm_demo4 -p 0`
4. 确认上一次写入的文件不会保留

原因是 `demo4` 使用运行期 RAM disk，停止或重启后数据不持久化。

---

## 3. WinUSB 配置说明

`demo4` 的 WinUSB 配置集中在 `demo4_fill_winusb_config()` 中。推荐开发者按这个模式编写自己的应用：

1. 调用 `hcusb_gadget_winusb_get_default_config()` 获取默认配置
2. 只覆盖项目关心的字段
3. 将配置填入 Composite Manager 的 WinUSB function 槽位
4. 使用 `/dev/winusbN` 做应用层数据收发

示例中的关键字段如下：

```c
g_winusb_cfg.vid = 0xABCD;
g_winusb_cfg.pid = 0x0005;
g_winusb_cfg.device_bcd = 0x0100;
g_winusb_cfg.wcid_vendor_code = 0xCD;
g_winusb_cfg.manufacturer = "HiChip";
g_winusb_cfg.product = "HC Composite Demo4: winusb + msc";
g_winusb_cfg.serial = "CM-WINUSB-MSC-P0";
g_winusb_cfg.interface_name = "cm-winusb-p0";
g_winusb_cfg.compat_id = "WINUSB";
g_winusb_cfg.ext_prop_name = "DeviceInterfaceGUID";
g_winusb_cfg.ext_prop_data = "{6B29FC40-CA47-1067-B31D-00DD010662DA}";
g_winusb_cfg.rx_idle_timeout_ms = 20;
g_winusb_cfg.hostout_buf_sz = 32 * 1024;
```

说明：

- `VID/PID/manufacturer/product/serial` 同时也是整个 composite 设备的设备级描述符信息
- `compat_id = "WINUSB"` 用于 Windows 识别 WinUSB compatible ID
- `DeviceInterfaceGUID` 用于 Windows 侧按 GUID 找到设备接口
- `rx_idle_timeout_ms` 用于处理 Host 发送满包且不补 ZLP 的判尾场景
- `hostout_buf_sz` 是 OUT 方向内部缓存窗口大小

---

## 4. Composite Manager 组合方式

`demo4` 使用两个 function 槽位：

```c
g_gadget.functions[0].type = &hcusb_func_winusb;
g_gadget.functions[0].cfg = &g_winusb_cfg;
g_gadget.functions[1].type = &hcusb_func_msc;
g_gadget.functions[1].cfg = &msc_cfg;
g_gadget.num_functions = 2;
```

MSC 使用单 LUN：

```c
msc_cfg.lun_paths[0] = "/dev/ram12";
msc_cfg.num_luns = 1;
```

启动后 demo 内置线程会打开：

```text
/dev/winusb0
```

或：

```text
/dev/winusb1
```

并参考单独 WinUSB demo 的大包回环策略执行：

```text
poll -> first read -> short drain poll/read aggregation -> write
```

形成 WinUSB bulk loopback。

---

## 5. 常见问题

### Q1: demo4 是否支持 legacy `/dev/winusb`？

不支持。

`demo4` 和 Composite Manager 的 WinUSB 示例只展示 v2 风格，固定使用 `/dev/winusbN`。

### Q2: 为什么 demo4 不提供命令行覆盖 VID/PID/GUID？

本 demo 的定位是代码模板。为了减少命令解析和状态管理复杂度，WinUSB 配置集中放在源码中，便于用户直接复制后按产品需求修改。

### Q3: PC 端只看到 MSC，看不到 WinUSB 怎么办？

优先检查：

1. 是否使能 `BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_WINUSB`
2. `g_cm_demo4` 启动时是否打印了 effective WinUSB 配置
3. Windows 是否按 `VID/PID/Serial` 找到了目标设备
4. 是否有旧的 Windows 设备缓存影响枚举

---
