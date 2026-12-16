# HDMI Wireless Display (TCP) 使用文档

本文档对应目录：
`components/hc-examples/source/hdmi_wireless_display/hdmi_wireless_display.tcp`

适用对象：
- `display_source`：采集 HDMI 输入并通过网络发送
- `display_sink`：接收网络流并显示输出

## 1. 先做配置（Kconfig）

先在 `menuconfig` 中配置本应用：
- 路径：`Components` -> `hc-examples` -> `hdmi_wireless example` -> `hdmi wireless example`

建议配置（5G 无线、Source、TCP、H264、自启动）：
- `hdmi wireless sample sending data way`：`Using tcp`
- `Video encode format`：`h264`
- `Network connection type`：`Wireless (WiFi)`
- `HDMI wireless role`：`Source (HDMI input -> network)`
- `Default WiFi SSID for HDMI wireless`：`SSID_TO_BE_SET-234_5G`
- `Default WiFi password for HDMI wireless`：`12345678`
- `Auto start HDMI wireless display example`：勾选启用

等效 Kconfig 宏可理解为：
- `BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_TCP=y`
- `BR2_PACKAGE_FORMAT_H264=y`
- `BR2_PACKAGE_HDMI_WIRELESS_MODE_WIRELESS=y`
- `BR2_PACKAGE_HDMI_WIRELESS_ROLE_SOURCE=y`
- `BR2_PACKAGE_HDMI_WIRELESS_SSID="SSID_TO_BE_SET-234_5G"`
- `BR2_PACKAGE_HDMI_WIRELESS_PASSWORD="12345678"`
- `BR2_PACKAGE_HDMI_WIRELESS_AUTO_START=y`

## 2. 功能概述

- 支持传输协议：`tcp` / `udp`
- 支持编码格式：`MJPEG` / `H264`（由 source 侧参数控制）
- 支持网络形态：
  - 无线模式（Wi-Fi）
  - 有线模式（Ethernet）
- 默认端口（见 `common.h`）：
  - 音频控制：`7001`
  - 音频数据：`7002`
  - 视频控制：`7003`
  - 视频数据：`7004`

## 3. 可执行命令（RTOS 控制台）

### 2.1 sink 侧

- 前台阻塞启动：
  - `display_sink [-t tcp|udp]`
- 停止前台阻塞任务：
  - `display_sink_stop`
- 后台启动（推荐）：
  - `start_sink [-t tcp|udp] [-m 0|1]`
- 停止后台任务：
  - `stop_sink`

### 2.2 source 侧

- 前台阻塞启动（完整参数）：
  - `display_source [-s server_ip] [-a audio_path] [-v video_path] [-r rotate] [-f frame_size] [-x enc_type] [-y port] [-t tcp|udp]`
- 停止前台阻塞任务：
  - `display_source_stop`
- 后台启动（推荐）：
  - `start_source [-t tcp|udp] [-m 0|1]`
- 停止后台任务：
  - `stop_source`

## 4. 参数说明

### 3.1 通用参数

- `-t`：传输模式
  - `tcp`：可靠传输
  - `udp`：低时延

### 3.2 source 侧参数（`display_source`）

- `-s`：sink IP，默认常用 `192.168.61.1`
- `-a`：音频路径（HDMI_RX 音频数据路径枚举值）
- `-v`：视频路径（HDMI_RX 视频数据路径枚举值）
- `-r`：旋转模式
- `-f`：每帧码率控制目标（frame size）
- `-x`：编码类型
  - `0`：MJPEG
  - `1`：H264
- `-y`：HDMI RX 端口（当前代码限制 `< 2`）

### 3.3 `-m` 网络模式说明（用于 `start_source/start_sink`）

代码中定义如下：
- `WIRELESS_MODE = 0`
- `ETHERNET_MODE = 1`

因此实际行为是：
- `-m 0`：无线模式
- `-m 1`：有线模式

说明：当前命令帮助字符串里写的是 `0=ethernet, 1=wireless`，与代码行为相反。以代码行为为准。

## 5. 无线模式行为说明

## 4.1 sink（AP 侧）

`start_sink -m 0` 时，sink 会：
- 配置 `wlan0` 静态地址为 `192.168.61.1`
- 启动 `udhcpd`
- 启动 `hostapd`（5G 配置文件：`/etc/hostapd_sink_5G.conf`）
- 通过 `hostapd_cli` 动态下发：
  - `ssid`（默认：`SSID_TO_BE_SET-234_5G`）
  - `wpa_passphrase`（默认：`12345678`）
  - `hw_mode a`
  - `channel 36`

即 AP 默认工作在 5G（`hw_mode=a` + `channel=36`）。

### 4.2 source（STA 侧）

`start_source -m 0` 时，source 会：
- 启动 `wpa_supplicant`
- 通过 `wpa_cli` 配置并连接到目标 SSID/PSK
- 通过 `dhclient` 获取 IP
- 再执行 `display_source ...` 发送流到 sink

## 6. 快速联调示例（RTOS）

## 5.1 5G 无线 + TCP

1) 在 sink 板执行：

`start_sink -t tcp -m 0`

2) 在 source 板执行：

`start_source -t tcp -m 0`

3) 停止：

- sink：`stop_sink`
- source：`stop_source`

## 5.2 有线 + UDP

1) 在 sink 板执行：

`start_sink -t udp -m 1`

2) 在 source 板执行：

`start_source -t udp -m 1`

## 7. 自动启动配置（Kconfig）

可在 `hdmi_wireless_display/Kconfig` 配置：

- 角色选择：
  - `BR2_PACKAGE_HDMI_WIRELESS_ROLE_SOURCE`
  - `BR2_PACKAGE_HDMI_WIRELESS_ROLE_SINK`
- 传输模式：
  - `BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_TCP`
  - `BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_UDP`
- 编码格式：
  - `BR2_PACKAGE_FORMAT_MJPEG`
  - `BR2_PACKAGE_FORMAT_H264`
- 网络模式：
  - `BR2_PACKAGE_HDMI_WIRELESS_MODE_WIRELESS`
  - `BR2_PACKAGE_HDMI_WIRELESS_MODE_ETHERNET`
- 无线默认参数：
  - `BR2_PACKAGE_HDMI_WIRELESS_SSID`
  - `BR2_PACKAGE_HDMI_WIRELESS_PASSWORD`
- 自动启动：
  - `BR2_PACKAGE_HDMI_WIRELESS_AUTO_START`

## 8. 常见问题

- 看不到 AP：
  - 确认 `hostapd_sink_5G.conf` 存在于 `/etc`
  - 确认 Wi-Fi 驱动已加载（例如 `8821cu`）
- source 连不上 sink：
  - 确认 source/sink 的 `-t` 一致（都 tcp 或都 udp）
  - 确认 source 的目标 IP 与 sink 实际 IP 一致
- 画面不稳定：
  - 优先尝试 `-t tcp`
  - 在弱网络下优先使用 MJPEG（`-x 0`）验证链路
