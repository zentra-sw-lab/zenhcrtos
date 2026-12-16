# cdc_serial 用户使用说明：CDC ACM-only 二进制回环

## 功能

`g_cdc_serial` 通过 Composite Manager 创建一个只包含 `hcusb_func_acm` 的 USB Gadget。Windows 应使用系统自带的 `usbser.sys` 将它枚举为 COM 端口；板端应用打开 `/dev/ttyGS0`，把主机发来的原始字节完整写回。

本 demo 不调用 legacy serial Gadget 初始化接口，也不依赖 `CONFIG_CMDS_USB_GADGET_SERIAL`。回环没有包头、长度、CRC、换行或字符串转换，`0x00` 等任意二进制值都会保留。

## 编译配置

至少使能：

```text
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_COMPOSITE
BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_SERIAL_FUNCTION
CONFIG_CMDS_USB
CONFIG_CMDS_USB_GADGET_DEMOS
CONFIG_CMDS_USB_GADGET_DEMO_CDC_SERIAL
```

`SERIAL_FUNCTION` 通常由 Composite 配置选择，不需要启用 legacy `BR2_PACKAGE_PREBUILTS_USBGADGETDRIVER_SERIAL` 或 `CONFIG_CMDS_USB_GADGET_SERIAL`。

## 用法

```text
g_cdc_serial
g_cdc_serial -p 0
g_cdc_serial -r -p 0
g_cdc_serial -q
g_cdc_serial -s
g_cdc_serial -h
```

- `-p <USB端口>`：选择 Gadget 控制器，默认 `0`。
- `-s`：停止线程，关闭 `/dev/ttyGS0`，deinit Composite Gadget 并切回 Host 模式。未运行时执行也安全。
- `-r`：独占 `/dev/ttyGS0` 运行驱动回归。板端先检查空的非阻塞 `read()` 返回 `-EAGAIN`，随后校验 PC 写入的固定 64 KiB 确定性二进制数据；该模式不回显。
- `-q`：输出 Gadget 配置/连接状态、连接/断连次数以及当前或最近一次连接的 FIFO 水位，并复位水位统计。
- `-h`：显示帮助。
- demo 运行中再次启动会返回错误；必须先执行 `g_cdc_serial -s`。

## 固定配置

| 项目 | 值 |
|---|---|
| VID:PID | `0xABCD:0x0007` |
| manufacturer | `HiChip` |
| product | `HC Composite CDC Serial Loopback` |
| serial | `CM-ACM-LOOPBACK-0001` |
| configuration label | `Composite CDC Serial Config` |
| function | 恰好一个 `hcusb_func_acm` |
| function/control/data 字符串 | `CDC ACM Loopback` / `CDC Abstract Control Model (ACM)` / `CDC ACM Data` |
| 初始 line coding | `115200 / 8 data bits / no parity / 1 stop bit` |
| serial port | `HCUSB_ACM_PORT_AUTO`，当前得到 `/dev/ttyGS0` |
| RX/TX ring | 各 `4096` 字节 |
| RX/TX request | 各 `16` 个 |
| notification interval | `32 ms` |

Windows 串口软件仍应显式按 `115200/8N1` 打开 COM 端口。CDC ACM 的 line coding 是控制面设置；回环数据本身是无格式字节流。

## 生命周期与回环行为

启动顺序为 Composite init、端口切到 Peripheral、启动 notifier 驱动的 link-manager。收到 USB CONNECT 后，manager 才以 `O_RDWR | O_NONBLOCK` 打开 `/dev/ttyGS0` 并创建 loopback 线程。收到 DISCONNECT 后，manager 停止 RX/TX、关闭设备并释放 FIFO，但保留 Composite Gadget 和 Peripheral 模式；重插 USB 后会自动重新建立 loopback，无须重跑 `g_cdc_serial -p 0`。只有 `-s` 会 deinit 并切回 Host。

RX 线程用有限超时 `poll()` 等待 `POLLIN`，每次最多读取 4 KiB，并将收到的原始字节顺序放入启动时动态分配的 1 MiB 回环 FIFO；TX 线程每次最多取出 4 KiB，独立等待 `POLLOUT` 并循环写回。读写解耦避免 PC 在大包发送期间尚未读取回显时，板端因 TX 背压而停止消费 USB OUT。部分写和 `EAGAIN` 会转为等待 `POLLOUT`。主机关闭 COM、USB 拔出或重新枚举属于可恢复断连：线程保持运行并等待重新连接，直到执行 `g_cdc_serial -s`。

运行期间执行 `g_cdc_serial -q` 可读取当前 FIFO 占用、历史最高水位、RX 因 FIFO 满而等待的次数及 TX 因 FIFO 空而等待的次数。输出同时含 `configured`、`link`、`connects` 和 `disconnects`。已断连时显示最近一次 session 的快照；打印后会复位相应的水位统计，不会修改 FIFO 中待回显的数据。

停止顺序为 signal、join 线程、关闭 `/dev/ttyGS0`、`hcusb_composite_deinit()`、切回 Host，并打印累计 RX/TX、I/O 错误及断连计数。

## Windows 测试

1. 板端执行 `g_cdc_serial -p 0`，用 USB0 连接 Windows。
2. 在设备管理器确认设备使用 `usbser.sys`，记录分配的 COM 号。
3. 将本目录的 `acm_loopback_test.py` 复制到 Windows PC，安装 `pyserial`。
4. 例如 COM7：`python acm_loopback_test.py --port COM7`。默认的每笔 I/O 无进展超时为 8 秒，可用 `--io-timeout` 覆盖。
5. 覆盖二进制 NUL、64/1024/4096 边界、大包、多轮、COM 重开、USB 拔插和 stop/start。

驱动回归使用 `g_cdc_serial -r -p 0`，待 Windows 枚举后执行 `python acm_loopback_test.py --port COM7 --driver-regression`。PC 只发送固定 64 KiB 而不等待 echo；以板端打印的 `regression PASS` 作为通过依据。每次 regression 只消费一笔数据，重跑前应 `g_cdc_serial -s` 后重新启动，或重新插拔 USB 使 worker 重建。

Linux 构建不能替代真实板卡和 Windows 枚举/传输验收。
