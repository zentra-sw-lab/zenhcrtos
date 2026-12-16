/*
 * hcusb_gadget_av.h - UVC+UAC 音视频复合 Gadget API
 *
 * 使用前需 include hcusb_gadget_uvc.h、hcusb_gadget_uac.h 并完成 UVC/UAC 配置，
 * 再调用本头文件中的 init/register 完成复合设备初始化。
 */

#ifndef __HCUSB_GADGET_AV_H__
#define __HCUSB_GADGET_AV_H__

/* ========================================================================== */
/* AV 复合 Init / Deinit                                                      */
/* ========================================================================== */

int hcusb_gadget_av_init_v2(const char *udc_name);
void hcusb_gadget_av_deinit_v2(void);

#endif /* __HCUSB_GADGET_AV_H__ */
