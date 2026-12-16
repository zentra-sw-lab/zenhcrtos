/*
 * hcusb_gadget_uvc_uac.h - UVC+UAC 复合 Gadget 应用层聚合头文件
 *
 * 用途：
 *   - 为应用层 demo 提供一个统一的 include 点；
 *   - 聚合 UVC/UAC v2 应用层 API 和 AV 复合 attach API；
 *   - 不额外定义新的 ABI，只是转发到各自模块的头文件。
 *
 * 使用建议：
 *   - 纯音频/纯视频 demo 可继续直接 include `hcusb_gadget_uac.h` 或 `hcusb_gadget_uvc.h`；
 *   - 同时使用 UVC+UAC 的复合 demo（例如 AV 组合测试）可只 include 本头文件。
 */

#ifndef __HCUSB_GADGET_UVC_UAC_H__
#define __HCUSB_GADGET_UVC_UAC_H__

#include <kernel/drivers/hcusb_gadget_uac.h>
#include <kernel/drivers/hcusb_gadget_uvc.h>
#include <kernel/drivers/hcusb_gadget_av.h>

/* 目前不在此增加额外 API，后续如有需要，可在此处添加
 * 针对 AV 复合场景的 helper 函数声明，同时保持与
 * `hcusb_gadget_uac.h` / `hcusb_gadget_uvc.h` 的 ABI 一致。
 */

#endif /* __HCUSB_GADGET_UVC_UAC_H__ */

