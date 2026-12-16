/**
* @file
* @brief		        Hichip Services Interface
* @par Copyright(c): 	Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_COM_H__
#define __HSVC_COM_H__

#include "config.h"
#include <samgr/broadcast_interface.h>
#include <samgr/samgr_lite.h>

typedef enum {
	HSVC_LL_FATAL = 0,
	HSVC_LL_ERROR,
	HSVC_LL_WARNING,
	HSVC_LL_NOTICE,
	HSVC_LL_INFO,
	HSVC_LL_DEBUG,
	HSVC_LL_SPEW,
	HSVC_LL_FLOOD,
} hsvc_log_level;

#define TOPIC_HSVC_FMGR_NOTIFY          (0x001000)
#define TOPIC_HSVC_AV_NOTIFY            (0x002000)
#define TOPIC_HSVC_PROPERTY_NOTIFY      (0x003000)
#define TOPIC_HSVC_NETMGR_NOTIFY        (0x004000)
#define TOPIC_HSVC_CAST_AIR_NOTIFY      (0x005000)
#define TOPIC_HSVC_CAST_DLNA_NOTIFY     (0x006000)
#define TOPIC_HSVC_CAST_UM_NOTIFY       (0x007000)
#define TOPIC_HSVC_CAST_SCENE_NOTIFY    (0x008000)
#define TOPIC_HSVC_DISPLAY_NOTIFY       (0x009000)
#define TOPIC_HSVC_IPTVMGR_NOTIFY       (0x00A000)
#define TOPIC_HSVC_BT_NOTIFY            (0x00B000)
#define TOPIC_HSVC_CAST_MIRA_NOTIFY     (0x00C000)
#define TOPIC_HSVC_CAST_DIAL_NOTIFY     (0x00D000)
#define TOPIC_HSVC_EBOOK_NOTIFY         (0x00E000)
#define TOPIC_HSVC_CVBSRX_NOTIFY      	(0x00F000)
#define TOPIC_HSVC_HDMIRX_NOTIFY      	(0x010000)
#define TOPIC_HSVC_HDMITX_NOTIFY      	(0x011000) 
#define TOPIC_HSVC_NETUPG_NOTIFY      	(0x012000) 
#define TOPIC_HSVC_FOTA_NOTIFY      	(0x013000) 
#define TOPIC_HSVC_UART_NOTIFY          (0x014000)
#define TOPIC_HSVC_GPIO_NOTIFY          (0x015000)
#define TOPIC_HSVC_I2C_NOTIFY           (0x016000)
#define TOPIC_HSVC_HTTPDMGR_NOTIFY      (0x017000)
#define TOPIC_HSVC_CAST_ICAR_NOTIFY     (0x018000)
#define TOPIC_HSVC_CAST_HID_NOTIFY      (0x019000) 
#define TOPIC_HSVC_FM_NOTIFY            (0x01a000) 
#define TOPIC_HSVC_REVERSE_NOTIFY       (0x01B000) 
#define TOPIC_HSVC_CS2313_NOTIFY        (0x01C000)
#define TOPIC_HSVC_GF35_NOTIFY          (0x021000)
#define TOPIC_HSVC_CAST_ACAR_NOTIFY     (0x01D000)
#define TOPIC_HSVC_SCREENSHOT_NOTIFY    (0x01E000) 
#define TOPIC_HSVC_HDMI_NET_DISPLAY_NOTIFY (0x01F000)
#define TOPIC_HSVC_CAST_HCLINK_NOTIFY   (0x020000)
#define TOPIC_HSVC_DISPLAYLINK_NOTIFY   (0x024000)
#define TOPIC_HSVC_WOTV_NOTIFY          (0x025000)

#ifdef __cplusplus
extern "C" {
#endif

void hsvc_log_level_set(hsvc_log_level level);

unsigned short HsvcCommGBK2Unicode(unsigned char ch, unsigned char cl);

#ifdef __cplusplus
}
#endif

#endif
