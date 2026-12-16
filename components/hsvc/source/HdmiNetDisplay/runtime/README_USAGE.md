# HdmiNetDisplay Runtime 使用说明

本文档对应目录：`components/hsvc/source/HdmiNetDisplay/runtime`

核心模块包括 Source/Sink 运行时、EDID 配对（`pair_edid` / `pair_hw`）等。联调控制台命令由 `components/hc-examples/source/hdmi_net_display_test` 提供。

## EDID 配对

menuconfig **WiFi SSID source**（默认 Config SSID）：

- **Config SSID**：用 `Default WiFi SSID/password`；开机不自动 EDID 配对 / inject
- **EDID pair**：Source inject + Sink 开机配对窗（见下）

手动 `pair_edid_*` / `pair_boot_once` 两种模式均可用。

开机时通过 HDMI 线临时对插，将 Source 生成的 WiFi SSID 写入 Source HDMI RX 的 EDID 私有块；Sink 从 HDMI TX 读取 EDID 并解析 SSID，完成 WiFi 配对。

### 插线方向

```
Sink HDMI TX  ──HDMI线──>  Source HDMI RX
     │ 读 raw EDID              │ 提供含私有块的 EDID
```

- **Sink**：HDMI TX 侧读取对端 EDID（`hudi_hdmi_edid_info_get`）
- **Source**：HDMI RX 侧下发 EDID（经 `HdmiNetDisplayApi::PairInjectEdid`）
- 正常工作时不需保持对插
- **本 test app 产品角色**：Source 开 AP（`ap_setup`），Sink 作 STA（`sta_connect`）连接同一 SSID

### SSID 与 PSK 规则

| 项 | 规则 |
|---|---|
| SSID 生成方 | **Source** |
| SSID 格式 | EDID 模式：`system.devname`，空则 `HND-`+MAC；Config 模式：menuconfig SSID（及已存 `system.devname`） |
| SSID 长度 | ≤ **22** 字节（CEA Vendor payload：31 − OUI/magic/ver/ssid_len） |
| PSK | **不进 EDID**；双方使用固定默认密码（test 侧 `TARGET_AP_PWD`，默认 `12345678`） |
| EDID 识别 | CEA Vendor 私有块：OUI `00:1A:11` + magic `HNDP` |

### 开机配对窗（Sink，仅 EDID 模式）

Sink 启动后进入配对窗，默认 **30 秒**（Kconfig `BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_PAIR_WINDOW_MS`）。

| 结果 | 行为 |
|---|---|
| 命中 HNDP 私有块 | 解析 SSID → 写入 `system.devname` → 立即退出配对窗 → 使用该 SSID 连接 |
| 普通电视 EDID（无魔数） | 继续等待直至超时（Source 可能尚未 inject） |
| 超时无 HIT | 退出配对窗 → 使用已保存/默认 SSID |

Source 侧开机时会确保 SSID 存在、注入私有块并下发 RX EDID，再正常启动 WiFi 与编码发送。

### 联调命令（RTOS 控制台）

命令注册在 `hdmi_net_display_test`（控制台组 `hdmi_net_display`）：

| 命令 | 侧 | 说明 |
|---|---|---|
| `pair_edid_inject [ssid]` | Source | 将 SSID 注入 HDMI RX EDID 私有块；省略 `ssid` 时使用已保存/默认 SSID |
| `pair_edid_read` | Sink | 读 HDMI TX raw EDID，打印返回值与解析出的 SSID（`0`=配对命中，`1`=非配对 EDID，`<0`=无/失败） |
| `pair_boot_once` | Sink | 手动执行一遍开机配对窗逻辑（默认 30s） |

App 侧请经 `HdmiNetDisplayApi` / SAMGR 调用（勿直接 `#include` runtime）：

- `HSVC::HdmiNetDisplayApi::PairInjectEdid(ssid)` — Source 写 RX EDID
- `HSVC::HdmiNetDisplayApi::PairReadSsid(ssid, size)` — Sink 读 TX EDID 并解析 SSID
- `hsvc_hdmi_net_display_ssid_from_mac(mac, buf, len)` — 无硬件依赖的 SSID 生成（公开 C API）

### 快速联调步骤

1. **Source 板**：上电（自动或手动 `pair_edid_inject` 确保 RX EDID 含 SSID）
2. **Sink 板**：上电进入配对窗
3. **对插**：Sink TX → Source RX，在配对窗内完成
4. 观察 Sink 日志：`pair HIT ssid=HND-...`；双方随后用同一 SSID + 固定 PSK 建链出图
5. 拔掉 Source，Sink 接电视应走普通电视 EDID，不误配对

设计细节见：`docs/superpowers/specs/2026-07-29-hdmi-edid-ssid-pairing-design.md`
