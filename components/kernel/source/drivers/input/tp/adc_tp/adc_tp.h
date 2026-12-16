#ifndef __ADC_TP_H
#define __ADC_TP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define ADC_TP_CH_NUM		4		/* 4路ADC: X+, X-, Y+, Y- */
#define ADC_TP_BUF_LEN		3		/* 采样缓冲长度 */

/* 触摸屏采样数据结构 */
struct adc_tp_param {
	uint32_t ch_buf[ADC_TP_BUF_LEN];
	uint32_t num;
};
struct hc_adc_tp_calib {
	__s32 x_min_raw;
	__s32 x_max_raw;
	__s32 y_min_raw;
	__s32 y_max_raw;
};

struct hc_adc_tp_raw {
	__s32 raw_x;
	__s32 raw_y;
};
#define EVIOCADC_TP_SET_CALIB	_IOW('E', 0xb0, struct hc_adc_tp_calib)  /* adc_tp driver */
#define EVIOCADC_TP_GET_RAW	_IOR('E', 0xb1, struct hc_adc_tp_raw)   /* 最近一次 ADC raw */
/* ADC触摸屏私有数据结构 */
struct adc_tp_priv {
	struct input_dev *input;
	struct device *dev;
	void __iomem *base;
	void __iomem *base_wait;
	int irq;
	int ch_id[ADC_TP_CH_NUM];	/* 4路ADC通道ID: [X+, X-, Y+, Y-] */
	uint32_t width;				/* 触摸屏宽度 */
	uint32_t height;			/* 触摸屏高度 */
	uint32_t swap_xy;			/* 与 ui-input-pointer / tp-info 一致 */
	int x_min_raw;
	int x_max_raw;
	int y_min_raw;
	int y_max_raw;
	uint32_t report_panel;			/* 1: ABS 上报 0..w-1×h-1；0: 保持原始 ADC 0..255 */
	uint32_t calib_from_property;		/* SET_CALIB 后跳过 panel-obs 二次拉伸 */
	int last_raw_x;
	int last_raw_y;
	uint32_t panel_linear_fit;
	int panel_obs_x_min;
	int panel_obs_x_max;
	int panel_obs_y_min;
	int panel_obs_y_max;
	int open_count;
};

#ifdef __cplusplus
}
#endif

#endif /* __ADC_TP_H */
