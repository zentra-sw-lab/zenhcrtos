/*
 * hcusb_gadget_uac.h - UAC Gadget 应用层 API（纯音频）
 *
 * 提供数据流抽象（config 结构）+ 独立 mic/speaker context 按需注册。
 * 方向使能由是否调用 register_microphone / register_speaker 决定。
 */

#ifndef __HCUSB_GADGET_UAC_H__
#define __HCUSB_GADGET_UAC_H__

#include <linux/types.h>
#include <stdbool.h>
#include <stdint.h>

/* ========================================================================== */
/* 数据流配置（驱动更新，应用只读）                                            */
/* ========================================================================== */

typedef struct {
	uint32_t sample_rate;      /* 采样率 Hz */
	uint8_t  channels;         /* 通道数 */
	uint8_t  bits_per_sample;  /* 位深 */
	bool     is_streaming;     /* 是否正在流传输 */
} uac_microphone_config_t;

typedef struct {
	uint32_t sample_rate;
	uint8_t  channels;
	uint8_t  bits_per_sample;
	bool     is_streaming;
} uac_speaker_config_t;

/* ========================================================================== */
/* Context 类型（应用分配并注册）                                               */
/* ========================================================================== */

struct uac_microphone_context {
	uac_microphone_config_t config;
	int (*get_frame)(struct uac_microphone_context *ctx,
			 uint8_t **frame, int *frame_sz);
	int (*on_config_changed)(struct uac_microphone_context *ctx,
				 const uac_microphone_config_t *new_config);
	int (*on_stream_switch)(struct uac_microphone_context *ctx, bool is_on);
	void *priv;
	void *priv_driver;
};

struct uac_speaker_context {
	uac_speaker_config_t config;
	int (*put_frame)(struct uac_speaker_context *ctx,
			 uint8_t *frame, int frame_sz);
	int (*on_config_changed)(struct uac_speaker_context *ctx,
				 const uac_speaker_config_t *new_config);
	int (*on_stream_switch)(struct uac_speaker_context *ctx, bool is_on);
	void *priv;
	void *priv_driver;
};

/* ========================================================================== */
/* Init / Deinit                                                              */
/* ========================================================================== */
/*
 * v2 API 使用建议（与 UVC 使用习惯对齐）：
 *
 *   1) 应用层先创建并填充 context：
 *        - 可选：hcusb_gadget_uac_register_microphone()
 *        - 可选：hcusb_gadget_uac_register_speaker()
 *   2) 最后调用 hcusb_gadget_uac_init_v2(udc_name)：
 *        - 完成内部参数初始化；
 *        - 根据已注册的方向（mic/spk）构建描述符；
 *        - 完成 gadget attach（绑定到指定 UDC）。
 *
 * 特别说明：
 *   - v2 模式下不再需要显式的 attach_v2()；init_v2 即“初始化流程的终点”。
 *   - 若仅调用 init_v2 而未注册任一方向，驱动会初始化成功但不会创建实际流接口。
 */
int hcusb_gadget_uac_init_v2(const char *udc_name);
void hcusb_gadget_uac_deinit_v2(void);

/* ========================================================================== */
/* 注册（按需调用，决定使能方向；推荐在 init_v2 之前调用）                       */
/* ========================================================================== */

int hcusb_gadget_uac_register_microphone(struct uac_microphone_context *ctx);
void hcusb_gadget_uac_unregister_microphone(struct uac_microphone_context *ctx);
int hcusb_gadget_uac_register_speaker(struct uac_speaker_context *ctx);
void hcusb_gadget_uac_unregister_speaker(struct uac_speaker_context *ctx);

/* ========================================================================== */
/* 格式枚举与按索引设置（直接写入配置描述符，类似 UVC enum_formats / set_resolution） */
/* ========================================================================== */
/* 每档对应一个 Alternate Setting：format_index 1=Alt1, 2=Alt2, 3=Alt3 */
#define UAC1_MIC_FORMAT_COUNT  3
#define UAC1_SPK_FORMAT_COUNT  3

typedef struct {
	uint8_t  format_index;     /* 1..UAC1_MIC_FORMAT_COUNT，对应描述符中的 Alt */
	uint32_t sample_rate;
	uint8_t  channels;
	uint8_t  bits_per_sample;
} uac_mic_format_info_t;

typedef struct {
	uint8_t  format_index;
	uint32_t sample_rate;
	uint8_t  channels;
	uint8_t  bits_per_sample;
} uac_spk_format_info_t;

/**
 * 枚举当前 Mic 支持的格式档位（数量与每档参数）
 * @param formats: 输出数组，由调用者分配，建议至少 UAC1_MIC_FORMAT_COUNT(3) 项
 * @param max_count: 数组容量
 * @param actual_count: 输出实际档位数
 * @return: 0=成功, -1=失败
 */
int hcusb_gadget_uac_enum_mic_formats(uac_mic_format_info_t *formats,
				      int max_count, int *actual_count);

/**
 * 按 format_index 设置 Mic 某一档参数，并写入对应配置描述符
 * 必须在 hcusb_gadget_uac_init_v2() 或 AV init 之前调用。
 * @param format_index: 1~3，对应 Alt1/Alt2/Alt3
 */
int hcusb_gadget_uac_set_mic_format(uint8_t format_index, uint32_t rate,
				    uint8_t ch, uint8_t bits);

/**
 * 枚举当前 Speaker 支持的格式档位
 */
int hcusb_gadget_uac_enum_spk_formats(uac_spk_format_info_t *formats,
				      int max_count, int *actual_count);

/**
 * 按 format_index 设置 Speaker 某一档参数，并写入对应配置描述符
 * 必须在 init 之前调用。
 */
int hcusb_gadget_uac_set_spk_format(uint8_t format_index, uint32_t rate,
				    uint8_t ch, uint8_t bits);

#endif /* __HCUSB_GADGET_UAC_H__ */
