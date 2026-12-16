# HDMI RX apath 配置指南

本文档说明 HDMI RX 音频 apath 的配置方法、约束与示例，帮助用户正确构造 `output_type` 并调用 `hdmi_rx_audio_start()`。

## 概念与位定义

新框架 apath 是一个 32 位的 bitmask：

- bit31: `HDMI_RX_AUDIO_NEW_FRAMEWORK_FLAG`
- bit[0:HDMI_RX_AUDIO_INPUT_SHIFT-1]: AUDIO_OUTPUT_*
- bit[HDMI_RX_AUDIO_INPUT_SHIFT:30]: AUDIO_INPUT_* (左移 `HDMI_RX_AUDIO_INPUT_SHIFT`)

推荐使用头文件中的 helper 生成 apath：

```c
hdmi_rx_audio_data_path_new_t apath =
    hdmi_rx_audio_data_path_new(AUDIO_INPUT_I2SI,
                                AUDIO_OUTPUT_KSHM | AUDIO_OUTPUT_I2SO);
```

> 旧框架的 apath 仍可传入 `hdmi_rx_audio_start()`，内部会自动转换为新框架。

## 输入类型 (AUDIO_INPUT_*)

```c
#define AUDIO_INPUT_DIRECT     (0)
#define AUDIO_INPUT_I2SI       (1 << 0)
#define AUDIO_INPUT_I2SIB      (1 << 1)
#define AUDIO_INPUT_SPDIF      (1 << 2)
```

## 输出类型 (AUDIO_OUTPUT_*)

```c
#define AUDIO_OUTPUT_BYPASS_TO_HDMI_TX        (1 << 0)  /* hdmi rx -> hdmi tx bypass */
#define AUDIO_OUTPUT_BYPASS_TO_I2SO           (1 << 1)  /* hdmi rx -> i2so bypass */
#define AUDIO_OUTPUT_BYPASS_TO_I2SOB          (1 << 2)  /* hdmi rx -> i2sob bypass */
#define AUDIO_OUTPUT_BYPASS_TO_SPDIF          (1 << 3)  /* hdmi rx -> spdif bypass */

#define AUDIO_OUTPUT_I2SI_BYPASS_TO_I2SO      (1 << 4)  /* via i2si -> i2so bypass */
#define AUDIO_OUTPUT_I2SI_BYPASS_TO_SPIDF     (1 << 5)  /* via i2si -> i2so+spo bypass, i2so data to spdif */
#define AUDIO_OUTPUT_I2SI_BYPASS_TO_HDMI_TX   (1 << 6)  /* via i2si -> i2so bypass (i2so feeds hdmi tx) */

#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB    (1 << 7)  /* via i2sib -> i2sob bypass */
#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_SPIDF    (1 << 8)  /* via i2sib -> i2sob+spo bypass */
#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_HDMI_TX  (1 << 9)  /* via i2sib -> i2sob bypass (i2sob feeds hdmi tx) */

#define AUDIO_OUTPUT_KSHM                     (1 << 10) /* kernel shared memory */
#define AUDIO_OUTPUT_HDMI_TX                  (1 << 11) /* write to audsink -> i2so+hdmi tx */
#define AUDIO_OUTPUT_I2SO                     (1 << 12) /* write to audsink -> /dev/sndC0i2so, also to hdmi tx */
#define AUDIO_OUTPUT_I2SOB                    (1 << 13) /* reserved, not implemented yet */
#define AUDIO_OUTPUT_SPDIF                    (1 << 14) /* need spo; audsink snd_devs includes SPO */
```

常用输出位包括：

- bypass 直通：  
  `AUDIO_OUTPUT_BYPASS_TO_HDMI_TX` / `AUDIO_OUTPUT_BYPASS_TO_I2SO` /  
  `AUDIO_OUTPUT_BYPASS_TO_I2SOB` / `AUDIO_OUTPUT_BYPASS_TO_SPDIF`

- i2si bypass：  
  `AUDIO_OUTPUT_I2SI_BYPASS_TO_I2SO` / `AUDIO_OUTPUT_I2SI_BYPASS_TO_SPIDF` /  
  `AUDIO_OUTPUT_I2SI_BYPASS_TO_HDMI_TX`

- i2sib bypass：  
  `AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB` / `AUDIO_OUTPUT_I2SIB_BYPASS_TO_SPIDF` /  
  `AUDIO_OUTPUT_I2SIB_BYPASS_TO_HDMI_TX`

- DMA 输出：  
  `AUDIO_OUTPUT_KSHM` / `AUDIO_OUTPUT_HDMI_TX` / `AUDIO_OUTPUT_I2SO` / `AUDIO_OUTPUT_SPDIF`

## 规则约束

### 1) AUDIO_INPUT_DIRECT

- 允许 bypass 输出：  
  `AUDIO_OUTPUT_BYPASS_TO_HDMI_TX / I2SO / I2SOB / SPDIF`
- 不允许 DMA 输出  
  (`AUDIO_OUTPUT_KSHM/I2SO/HDMI_TX/SPDIF` 作为 DMA 目标会被拒绝)

### 2) AUDIO_INPUT_I2SI

- i2si bypass 路径：
  - 允许 `AUDIO_OUTPUT_I2SI_BYPASS_TO_*`
  - 不允许与 DMA 混用
- DMA 路径：
  - 允许 `AUDIO_OUTPUT_KSHM / I2SO / HDMI_TX / SPDIF`
  - 允许 **KSHM-only + bypass 共存**  
    当 `output_mask` 只包含 `AUDIO_OUTPUT_KSHM` 且没有 `I2SO/HDMI_TX/SPDIF` 时，可以同时带 `AUDIO_OUTPUT_BYPASS_*`

### 3) AUDIO_INPUT_I2SIB

- i2sib bypass 路径：
  - 仅允许 `AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB`
  - 不能与 DMA 混用
- DMA 路径：
  - 允许 `AUDIO_OUTPUT_KSHM / I2SO / HDMI_TX / SPDIF`
  - 允许 **KSHM-only + bypass 共存**（同上规则）

### 4) AUDIO_INPUT_SPDIF

- 仅允许 DMA 路径：  
  `AUDIO_OUTPUT_KSHM / I2SO / HDMI_TX / SPDIF`
- 允许 **KSHM-only + bypass 共存**（同上规则）

## 其它限制与特性

- 当 i2so 接的 i2s DAC 芯片为 left-justfied mode 时，input 只能为 `AUDIO_INPUT_I2SIB` 或 `AUDIO_INPUT_SPDIF`，不能是 `AUDIO_INPUT_DIRECT` 或 `AUDIO_INPUT_I2SI`。
- 当 i2sob 接的 i2s DAC 芯片为 left-justfied mode 时，input 只能为 `AUDIO_INPUT_I2SI` 或 `AUDIO_INPUT_SPDIF`，不能是 `AUDIO_INPUT_DIRECT` 或 `AUDIO_INPUT_I2SIB`。
- direct bypass 无法调节音量；i2si/i2sib bypass 可以调节音量；其它情况可以调节音量。
- direct bypass 与 i2si/i2sib bypass 基本无延迟、无内存/CPU 消耗、无带宽消耗。
- i2si/i2sib bypass 会与 i2so/i2sob 的 DMA 播放（多媒体播放）声音做 mix，实现同时播放。
- i2si/i2sib bypass 时，i2sitx 设备不可用。

## DTS 配置说明

- 请在 DTS 中使能 HDMI RX 相关模块。
- 当 input 使用 `AUDIO_INPUT_I2SI / AUDIO_INPUT_I2SIB / AUDIO_INPUT_SPDIF` 时，需要在 DTS 中**使能对应设备**（仅使能即可）。
- 仅需使能设备，**无需配置 pinmux**。

## 设备打开映射（参考）

| 输入/输出 | 设备 |
| --- | --- |
| I2SI | `/dev/sndC0i2si` |
| I2SIB | `/dev/sndC2i2sib` |
| SPDIF IN | `/dev/sndC1spin` |
| I2SO | `/dev/sndC0i2so` |
| I2SOB | `/dev/sndC2i2sob` |
| SPDIF OUT | `/dev/sndC0spo` |
| HDMI TX | `/dev/sndC0htx` |

## 示例

### 1) Direct bypass to HDMI TX + SPDIF

```c
apath = hdmi_rx_audio_data_path_new(
    AUDIO_INPUT_DIRECT,
    AUDIO_OUTPUT_BYPASS_TO_HDMI_TX | AUDIO_OUTPUT_BYPASS_TO_SPDIF);
```

### 2) I2SI DMA: KSHM + I2SO

```c
apath = hdmi_rx_audio_data_path_new(
    AUDIO_INPUT_I2SI,
    AUDIO_OUTPUT_KSHM | AUDIO_OUTPUT_I2SO);
```

### 3) I2SIB bypass to I2SOB

```c
apath = hdmi_rx_audio_data_path_new(
    AUDIO_INPUT_I2SIB,
    AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB);
```

### 4) SPDIF DMA: KSHM only + bypass outputs

```c
apath = hdmi_rx_audio_data_path_new(
    AUDIO_INPUT_SPDIF,
    AUDIO_OUTPUT_KSHM |
    AUDIO_OUTPUT_BYPASS_TO_HDMI_TX |
    AUDIO_OUTPUT_BYPASS_TO_I2SO |
    AUDIO_OUTPUT_BYPASS_TO_I2SOB |
    AUDIO_OUTPUT_BYPASS_TO_SPDIF);
```

## 调用方式

### 应用层调用（ioctl 方式）

参考 `components/hc-examples/source/hdmi_rx/hdmi_rx_test.c` 的 `hdmi_rx_start_test`，应用层典型调用如下：

```c
int rx_fd = open("/dev/hdmi_rx", O_RDWR);
if (rx_fd < 0) {
    return -1;
}

ioctl(rx_fd, HDMI_RX_SET_AUDIO_DATA_PATH, apath);
/* 其它配置，例如 HDMI_RX_SET_VIDEO_DATA_PATH 等 */
ioctl(rx_fd, HDMI_RX_START);
```

### 驱动内部调用

```c
int hdmi_rx_audio_start(uint32_t output_type,
                        int sample_rate,
                        int rec_samplerate,
                        kshm_handle_t audio_kshm);
```

- `output_type`：建议使用 `hdmi_rx_audio_data_path_new()` 生成
- `audio_kshm`：当 `AUDIO_OUTPUT_KSHM` 使能时必须提供

---

如需更新规则或新增组合，请在本文件补充。*** End Patch"}}]}```php
