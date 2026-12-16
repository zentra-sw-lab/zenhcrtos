# USB Bulk 传输测试工具

## 概述

USB Bulk 传输测试工具是一个用于测试和验证 USB 2.0 Bulk 端点传输性能的测试程序。该工具包含两个部分：

- **Host 端**：运行在 USB Host 控制器上，主动发起数据传输
- **Device 端**：运行在 USB Device 控制器上，被动接收并回环数据

### 回环测试流程

该工具实现了一个完整的 USB 数据传输回环（Loopback）测试，流程如下：

```mermaid
sequenceDiagram
    participant H as Host 端<br/>(libusb)
    participant USB as USB 线缆
    participant D as Device 端<br/>(FunctionFS)
    
    Note over H: 1. 生成测试数据<br/>(随机或固定长度)
    
    H->>USB: 2. 发送 [4字节长度]
    USB->>D: 接收长度字段
    H->>USB: 3. 发送 [数据块]
    USB->>D: 接收数据块
    
    Note over D: 4. 接收完整数据
    
    D->>USB: 5. 回环 [4字节长度]
    USB->>H: 接收长度字段
    D->>USB: 6. 回环 [数据块]
    USB->>H: 接收数据块
    
    Note over H: 7. 校验数据一致性<br/>8. 计算传输速度
    
    Note over H,D: 重复步骤 1-8 (N 次)
    
    Note over H: 9. 输出统计信息<br/>(平均值、方差、最大值、最小值等)
```

**流程说明：**

1. **Host 端生成数据**：根据测试模式（随机长度或固定长度）生成测试数据
2. **Host 发送数据**：通过 USB Bulk OUT 端点发送数据（先发送 4 字节长度，再发送实际数据）
3. **Device 接收数据**：通过 USB FunctionFS 的 OUT 端点接收数据
4. **Device 回环数据**：将接收到的数据原样通过 IN 端点发送回 Host
5. **Host 接收回环**：通过 USB Bulk IN 端点接收回环数据
6. **数据校验**：Host 端逐字节比较发送和接收的数据，确保一致性
7. **速度统计**：计算读写速度（排除 4 字节长度字段的传输时间）
8. **重复测试**：重复步骤 1-7，进行 N 次测试（N 由 `-t` 参数指定）
9. **输出统计**：测试完成后输出详细的统计信息

**关键特性：**
- ✅ 数据完整性验证：确保传输过程中数据无丢失或错误
- ✅ 速度测量：分别统计读写速度，排除协议开销
- ✅ 稳定性测试：支持随机长度分布，覆盖各种场景
- ✅ 性能测试：支持固定长度，获得一致的性能数据

该工具主要用于：
- 测试 USB Bulk 传输的稳定性和性能
- 测量 USB 传输速度（读写速度统计）
- 验证 USB 驱动和硬件的正确性
- 进行压力测试和长时间稳定性测试

## 架构说明

### Host 端实现

Host 端使用 **libusb** 库实现，这是一个跨平台的 USB 库，提供了统一的 API 来访问 USB 设备。

**特点：**
- 使用 `libusb_bulk_transfer()` 进行阻塞式传输
- 自动处理 USB 设备枚举和端点发现
- 支持通过 VID/PID 或接口描述符匹配设备

### Device 端实现

Device 端使用 **USB FunctionFS** 实现，这是 Linux 内核提供的用户空间 USB gadget 框架。

**特点：**
- 通过文件系统接口（`/dev/ffs`）访问 USB 端点
- 使用标准的 `read()`/`write()` 系统调用进行数据传输
- 支持通过 `poll()` 等待数据就绪，提高计时准确性

## 传输协议格式

该工具使用简单的协议格式进行数据传输：

```
[4字节长度字段（小端序）] + [实际数据块]
```

- **长度字段**：32位无符号整数（`uint32_t`），小端序（little-endian），表示后续数据块的长度
- **数据块**：实际要传输的数据，长度由前面的长度字段指定

**示例：**
- 如果要传输 1024 字节的数据，先发送 4 字节：`00 00 04 00`（1024 的小端序表示）
- 然后发送 1024 字节的实际数据

**注意：** 速度统计时，4 字节长度字段的传输时间不计入统计，只统计实际数据块的传输时间。

## 功能配置

### Menuconfig 配置

在使用该工具前，需要在 menuconfig 中使能以下选项：

1. **BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_FUNCTIONFS**
   - 使能 USB FunctionFS 驱动支持
   - Device 端必需

2. **BR2_PACKAGE_LIBUSB**
   - 使能 libusb 库支持
   - Host 端必需

3. **CONFIG_CMDS_USB**
   - 使能 USB 命令集

4. **CONFIG_CMDS_USB_CHAT_DEMO**
   - 使能 USB Chat Demo 功能

5. **BR2_USBGADGETDRIVER_VID**
   - 配置 USB Device 的 Vendor ID（VID）
   - **默认值：** `0x04e8`（Samsung Electronics）
   - **用途：** Host 端通过 VID/PID 识别设备，必须与代码中匹配

6. **BR2_USBGADGETDRIVER_PID**
   - 配置 USB Device 的 Product ID（PID）
   - **默认值：** `0xe1ce`
   - **用途：** Host 端通过 VID/PID 识别设备，必须与代码中匹配

**重要说明：** Host 端程序通过指定的 VID/PID 值来查找和匹配 USB 设备。因此，Device 端的 VID/PID 配置必须与 Host 端代码中定义的 VID/PID 值一致，否则 Host 端无法识别设备。

**推荐配置：**
- `BR2_USBGADGETDRIVER_VID = 0x04e8`
- `BR2_USBGADGETDRIVER_PID = 0xe1ce`

这与 Host 端默认使用的 VID/PID 值（定义在 `find_interface.c` 中）相匹配。

### 编译命令

配置完成后，使用以下命令编译：

```bash
make kernel-rebuild cmds-rebuild all
```


## 快速入手

本节提供最简单的使用流程，帮助您快速开始测试。

### 步骤 1：配置并编译

1. 运行 menuconfig 并配置：
   - 使能 `BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_FUNCTIONFS`
   - 使能 `BR2_PACKAGE_LIBUSB`
   - 使能 `CONFIG_CMDS_USB`
   - 使能 `CONFIG_CMDS_USB_CHAT_DEMO`
   - 配置 `BR2_USBGADGETDRIVER_VID = 0x04e8`
   - 配置 `BR2_USBGADGETDRIVER_PID = 0xe1ce`

2. 编译：
   ```bash
   make kernel-rebuild cmds-rebuild all
   ```

3. 烧录镜像到设备

### 步骤 2：启动 Device 端

在设备端（作为 USB Device）运行：

```bash
usb_chat device /dev/ffs
```

程序会显示：
```
Waiting for connection...
```

### 步骤 3：启动 Host 端

通过USB线将两个终端相接, 在主机端（作为 USB Host）运行：

```bash
# 快速功能验证（10次测试）
usb_chat host -t 10
```

或者进行速度测试：

```bash
# 速度测试（100次，固定5MB长度）
usb_chat host -t 100 -l 5M
```

### 步骤 4：查看结果

Host 端会显示实时传输速度，测试完成后会显示统计信息：

```
========== Final Statistics ==========

=== Write Speed Statistics ===
  Count: 100
  Max: 37.31 MB/s
  Min: 36.76 MB/s
  Average (excluding max/min): 37.01 MB/s
  ...
```

### 常见问题

- **Host 端找不到设备**：检查 VID/PID 是否匹配，确认 Device 端已启动
- **Device 端无法枚举**：检查 `/dev/ffs` 是否存在，确认 USB 模式为 Device
- **传输速度异常**：检查 USB 线缆质量，确认工作在高速模式（HS）

更多详细信息请参阅后续章节。

## 使用方法

### Device 端

在设备端（USB Device 模式）运行：

```bash
usb_chat device /dev/ffs
```

**参数说明：**
- `/dev/ffs`：USB FunctionFS 挂载点路径

**功能：**
- 初始化 USB FunctionFS，配置 USB 描述符
- 等待 Host 端连接
- 接收 Host 发送的数据并原样回环
- 实时显示读写速度统计
- 连接断开时打印统计信息

**输出示例：**
```
Waiting for connection...
Chat started.
  Read (recv) speed: 37.04 MB/s (length: 5242880)
  Write (send) speed: 36.23 MB/s
  ...
```

### Host 端

在主机端（USB Host 模式）运行：

#### 基本用法

```bash
usb_chat host
```

使用默认参数运行：
- 测试次数：2000 次
- 数据长度：随机分布（32 字节 ~ 6MB）
- **最大长度限制：** 6MB（6291456 字节）
- 用途：稳定性测试

#### 指定测试次数

```bash
usb_chat host -t 100
```

- `-t N`：指定测试迭代次数
- 示例：`-t 100` 表示进行 100 次测试

#### 固定长度测试（速度测试）

```bash
usb_chat host -t 100 -l 5M
```

- `-l SIZE`：指定固定的测试数据长度
- **重要限制：** 最大长度为 **6MB**（6291456 字节），超过此值会导致错误
- 用途：速度测试（排除长度变化的影响）
- 支持格式：
  - `5M` 或 `5m`：5 MB
  - `500K` 或 `500k`：500 KB
  - `1024`：1024 字节
  - `6M` 或 `6m`：6 MB（最大值）
  - **注意：** 不支持超过 6MB 的值（如 `7M`、`10M` 等）

**示例：**
```bash
# 测试 5MB 固定长度的传输速度（100次）
usb_chat host -t 100 -l 5M

# 测试 500KB 固定长度的传输速度（50次）
usb_chat host -t 50 -l 500K

# 测试 1MB 固定长度的传输速度（200次）
usb_chat host -t 200 -l 1M

# 测试最大长度 6MB（100次）
usb_chat host -t 100 -l 6M
```

**错误示例（会导致错误）：**
```bash
# ❌ 错误：超过最大长度限制
usb_chat host -t 100 -l 7M    # 超过 6MB 限制
usb_chat host -t 100 -l 10M  # 超过 6MB 限制
```

#### 查看帮助

```bash
usb_chat host -h
```

或

```bash
usb_chat host --help
```

## 测试模式说明

### 稳定性测试模式（默认）

不使用 `-l` 参数时，程序使用随机长度分布：

```bash
usb_chat host -t 100
```

**特点：**
- 每次测试的数据长度在 32 字节到 **6MB**（最大值）之间随机选择
- 均匀分布，覆盖各种数据长度
- 适合测试不同长度下的传输稳定性
- 可以发现特定长度下的问题
- **注意：** 最大长度限制为 6MB，超过此值的长度会被拒绝

### 速度测试模式

使用 `-l` 参数指定固定长度：

```bash
usb_chat host -t 100 -l 5M
```

**特点：**
- 所有测试使用相同的数据长度
- 排除长度变化对速度的影响
- 适合测量特定长度下的传输速度
- 结果更一致，便于对比

## 统计信息说明

测试完成后，程序会输出详细的统计信息：

```
========== Final Statistics ==========

=== Write Speed Statistics ===
  Count: 100
  Max: 37.31 MB/s
  Min: 36.76 MB/s
  Average (excluding max/min): 37.01 MB/s
  Variance: 0.01
  Std Dev: 0.10 MB/s

=== Read Speed Statistics ===
  Count: 100
  Max: 44.25 MB/s
  Min: 43.48 MB/s
  Average (excluding max/min): 43.91 MB/s
  Variance: 0.02
  Std Dev: 0.13 MB/s
======================================
```

### 统计指标说明

- **Count**：测试次数
- **Max**：最大传输速度
- **Min**：最小传输速度
- **Average (excluding max/min)**：平均值（排除最大值和最小值后计算）
  - 这样可以减少异常值的影响，得到更准确的平均性能
- **Variance**：方差，衡量数据的离散程度
- **Std Dev**：标准差，方差的平方根，与速度单位相同，更直观

### 性能评估

对于 USB 2.0：
- **理论最大速度**：480 Mbps = 60 MB/s
- **实际可达速度**：通常为 40-50 MB/s（受协议开销影响）
- **写入速度**：通常为 30-40 MB/s
- **读取速度**：通常为 40-50 MB/s（通常比写入快）

**良好的性能指标：**
- 写入速度 > 35 MB/s
- 读取速度 > 40 MB/s
- 标准差 < 1 MB/s（表示稳定性好）

## 使用场景

### 1. 功能验证

验证 USB 驱动和硬件是否正常工作：

```bash
# Device 端
usb_chat device /dev/ffs

# Host 端（另一个终端）
usb_chat host -t 10
```

### 2. 性能测试

测量特定数据长度下的传输速度：

```bash
usb_chat host -t 100 -l 5M
```

### 3. 稳定性测试

长时间运行，测试不同长度下的稳定性：

```bash
usb_chat host -t 2000
```

### 4. 压力测试

使用最大长度进行压力测试：

```bash
usb_chat host -t 500 -l 6M
```

## 技术细节

### 端点配置

- **FS（全速）模式**：包大小为 64 字节
- **HS（高速）模式**：包大小为 512 字节
- 支持自动速度协商

### 计时精度

- Device 端使用 `poll()` 等待数据就绪后再开始计时
- 只统计实际数据传输时间，排除等待时间
- 使用微秒级精度（`gettimeofday()`）

### 内存管理

- 使用动态内存分配（`malloc`）
- **最大支持 6MB 数据长度**（6291456 字节）
- 使用 `-l` 参数时，如果指定的长度超过 6MB，程序会报错并退出
- 自动释放资源

**长度限制说明：**
- 代码中定义了 `MAX_LINE_LENGTH = 6MB`
- 这是硬编码的限制，无法通过配置修改
- 如果测试需要更大的数据长度，需要修改源码中的 `MAX_LINE_LENGTH` 定义

## 故障排查

### Device 端无法枚举

1. 检查 menuconfig 配置是否正确
2. 确认 `/dev/ffs` 路径是否存在
3. 检查 USB 模式是否正确设置为 Device 模式
4. 查看内核日志是否有错误信息

### Host 端找不到设备

1. 确认 Device 端已启动并等待连接
2. 检查 USB 线缆连接
3. 确认 VID/PID 匹配（默认：0x04e8:0xe1ce）
4. 检查接口字符串描述符是否匹配

### 传输速度异常低

1. 检查 USB 线缆质量
2. 确认 USB 控制器工作在高速模式（HS）
3. 检查系统负载，避免其他进程占用 USB 带宽
4. 尝试不同的数据长度，找出最优值（注意：最大长度为 6MB）

### 指定长度超过限制

如果使用 `-l` 参数指定了超过 6MB 的长度，会看到错误信息：

```
Length 7340032 exceeds maximum 6291456
```

**解决方法：**
- 使用 6MB 或更小的长度值
- 如果需要测试更大的长度，需要修改源码中的 `MAX_LINE_LENGTH` 定义

### 编译错误

1. 确认所有 menuconfig 选项已正确配置
2. 检查依赖库是否正确安装
3. 清理后重新编译：`make cmds-clean && make cmds-rebuild all`

## 注意事项

1. **测试前确保 USB 连接稳定**，避免在测试过程中断开连接
2. **大长度测试会占用较多内存**，确保系统有足够内存
3. **长时间测试会产生大量日志**，注意磁盘空间
4. **速度测试建议使用固定长度**（`-l` 参数），结果更准确
5. **稳定性测试使用随机长度**（不使用 `-l`），覆盖更多场景

## 示例输出

### 稳定性测试输出

```
Starting USB bulk transfer stability test (count=100, random_length=32-6291456 bytes)

	loops: 0
host> send message, length 1234567
  Write speed: 36.45 MB/s
host> receive message, length 1234567
  Read speed: 43.12 MB/s
Data compare successfully (length: 1234567)
...
```

### 速度测试输出

```
Starting USB bulk transfer speed test (count=100, fixed_length=5242880 bytes)

	loops: 0
host> send message, length 5242880
  Write speed: 37.01 MB/s
host> receive message, length 5242880
  Read speed: 43.91 MB/s
Data compare successfully (length: 5242880)
...
```

## 相关文件

- Host 端源码：`components/cmds/source/usb/usb_funtionfs/bulk/host_synch_source/`
- Device 端源码：`components/cmds/source/usb/usb_funtionfs/bulk/device_synch_sink/`
- 接口查找：`components/cmds/source/usb/usb_funtionfs/bulk/host_synch_source/find_interface.c`

## 版本信息

- **支持最大数据长度：6MB**（6291456 字节）
  - 这是硬编码的限制，定义在 `MAX_LINE_LENGTH` 宏中
  - 使用 `-l` 参数时，超过 6MB 的值会被拒绝
- 支持测试次数：可配置（默认 2000）
- 支持固定长度和随机长度两种测试模式
- 提供详细的统计信息（平均值、方差、标准差等）

**长度限制位置：**
- Host 端：`host_synch_source/host_schat.c` 中的 `MAX_LINE_LENGTH` 定义
- Device 端：`device_synch_sink/device_schat.c` 中的 `MAX_LINE_LENGTH` 定义

---
