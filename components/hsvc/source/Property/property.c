#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_persistentmem.h>
#include <hudi/hudi_screen.h>
#include <hsvc_property.h>
#include "hsvc_com_inner.h"
#include <log_inner.h>
#include "config.h"

#define PropNameLen(prop)  (sizeof(prop) - 1)

#define PROP_AUDIO_OUTPUTDEVICE     "audio.outputdevice"
#define PROP_AUDIO_DIGITALFORMAT    "audio.digitalformat"
#define PROP_AUDIO_VOLUME           "sysdata.volume"
#define PROP_AUDIO_DUPLICATEMODE    "audio.duplicatemode"
#define PROP_AUDIO_LRBALANCE_ONOFF  "audio.lrbalance.onoff"
#define PROP_AUDIO_LRBALANCE_PARAM  "audio.lrbalance.param"
#define PROP_AUDIO_EQ_ONOFF         "audio.eq.onoff"
#define PROP_AUDIO_EQ_MODE          "audio.eq.mode"
#define PROP_AUDIO_EQ_PARAM         "audio.eq.param"
#define PROP_AUDIO_EQ_DEFAULT_PARAM "audio.eq.default_param"
#define PROP_AUDIO_TWOTONE_ONOFF    "audio.twotone.onoff"
#define PROP_AUDIO_TWOTONE_PARAM    "audio.twotone.param"

#define PROP_DISPLAY_DISTYPE             "display.distype"
#define PROP_DISPLAY_DISLAYER            "display.dislayer"
#define PROP_DISPLAY_SYSDISASPECT        "display.sysdisaspect"
#define PROP_DISPLAY_SYSZOOMFACTOR       "display.syszoomfactor"
#define PROP_DISPLAY_AVASPECT            "display.avaspect"
#define PROP_DISPLAY_KEYSTONE_TOP_W      "display.keystone_top_w"
#define PROP_DISPLAY_KEYSTONE_BOTTOM_W   "display.keystone_bottom_w"
#define PROP_DISPLAY_KEYSTONE_4P         "display.keystone_4p"
/*
 * Critical shared KV key:
 * - Application writes the driver-space 4-point keystone result here
 * - Bootloader reads this exact key directly from persistentmem KV
 * Keep this string strictly in sync with apps-bootloader/source/main.c.
 */
#define PROP_DISPLAY_KEYSTONE_4P_DRIVER  "display.keystone_4p_driver"

#define PROP_DISPLAY_MODE                "display.mode"
#define PROP_DISPLAY_CONTRAST            "display.contrast"
#define PROP_DISPLAY_BRIGHTNESS          "display.brightness"
#define PROP_DISPLAY_SHARPNESS           "display.sharpness"
#define PROP_DISPLAY_COLOR               "display.color"
#define PROP_DISPLAY_HUE                 "display.hue"
#define PROP_DISPLAY_COLOR_TEMP          "display.color_temp"
#define PROP_DISPLAY_CVBS_GAIN           "display.cvbs_gain"
#define PROP_DISPLAY_TV_MODE	         "display.tvmode"
#define PROP_DISPLAY_FACTORY_PQ_ONOFF                   "display.factory.pqonoff"
#define PROP_DISPLAY_FACTORY_DYN_CONTRAST_ONOFF         "display.factory.dyn_contrast_onoff"
#define PROP_DISPLAY_FACTORY_PICTURE_PARAM_CVBS         "display.factory.picture_param_cvbs"
#define PROP_DISPLAY_FACTORY_PICTURE_PARAM_HDMI         "display.factory.picture_param_hdmi"
#define PROP_DISPLAY_FACTORY_PICTURE_PARAM_MP           "display.factory.picture_param_mp"
#define PROP_DISPLAY_FACTORY_CVBS_AEF                   "display.factory.cvbs_aef"
#define PROP_DISPLAY_MULTI_DIS_CONFIG                   "display.multidis.dis_cfg"
#define PROP_DISPLAY_MULTI_DIS_SCREEN                  	"display.multidis.screen_cfg"

#define PROP_NET_WIFI_ONOFF              "net.wifi.onoff"
#define PROP_NET_WIFI_PARAM              "net.wifi.param"

#define PROP_CAST_AIRCAST_MODE           "cast.air.aircast_mode"
#define PROP_CAST_MIRROR_MODE            "cast.mirror.mode"
#define PROP_CAST_MIRROR_ROTATE          "cast.mirror.rotate"
#define PROP_CAST_MIRROR_AUTO_ROTATE     "cast.mirror.auto_rotate"
#define PROP_CAST_MIRROR_FULL_SCREEN     "cast.mirror.full_screen"
#define PROP_CAST_BROWSER_LANGUAGE       "cast.browser.language"
#define PROP_CAST_HID_CTRL_DEVICE        "cast.hid.ctrl_device"
#define PROP_CAST_HID_CTRL_CHANNEL       "cast.hid.ctrl_channel"

#define PROP_SYSTEM_LANGUAGE "system.language"
#define PROP_SYSTEM_TIMEFORMAT "system.timeformat"
#define PROP_SYSTEM_TIMEDATA "system.timedata"
#define PROP_SYSTEM_REVERSING_TRACK "system.reversing_track"
#define PROP_SYSTEM_TIME_AUTO_SLEEP "system.time_auto_sleep"
#define PROP_SYSTEM_TIME_MENU_SHOW "system.time_menu_show"
#define PROP_SYSTEM_SCALE_DIS_MODE "system.scale_param.dis_mode"
#define PROP_SYSTEM_SCALE_ZOOM_COUNT "system.scale_param.zoom_count"
#define PROP_SYSTEM_AIRP2P_EN "system.airp2p_en"
#define PROP_SYSTEM_DEVNAME "system.devname"
#define PROP_SYSTEM_FLIP_MODE "sysdata.flip_mode"
#define PROP_SYSTEM_UI_LAYOUT "system.ui_layout"
#define PROP_SYSTEM_SCALE_X "sysdata.disp_rect_x"
#define PROP_SYSTEM_SCALE_Y "sysdata.disp_rect_y"
#define PROP_SYSTEM_SCALE_W "sysdata.disp_rect_w"
#define PROP_SYSTEM_SCALE_H "sysdata.disp_rect_h"
#define PROP_SYSTEM_LCD_PWM_BLIGHT "sysdata.lcd_pwm_backlight"
#define PROP_SYSTEM_TV_TYPE "sysdata.tvtype"
#define PROP_SYSTEM_LCD_VCOM "sysdata.lcd_pwm_vcom"
#define PROP_SYSTEM_PRODUCT_ID "sysdata.product_id"
#define PROP_SYSTEM_FIRMWARE_VER "sysdata.firmware_version"

#define PROP_BT_ONOFF "bt.onoff"
#define PROP_BT_PARAM                       "bt.param"
#define PROP_BT_VIDEO_DELAY                 "bt.video_delay"

#define PROP_AIRP2P_PIN                      "airp2p.pin"
#define PROP_AIRP2P_CHANNEL                  "airp2p.channel"
#define PROP_AIRP2P_SWITCH_MODE              "airp2p.switch_mode"

#define PROP_APP_SCREEN_ID                   "app.screen_id"
#define PROP_APP_HDMI_RX_PORT                "app.hdmi_rx_port"

#define PROP_TOUCH_X_MIN_RAW                  "touch.x_min_raw"
#define PROP_TOUCH_X_MAX_RAW                  "touch.x_max_raw"
#define PROP_TOUCH_Y_MIN_RAW                  "touch.y_min_raw"
#define PROP_TOUCH_Y_MAX_RAW                  "touch.y_max_raw"
#define PROP_TOUCH_USER_CALIB_DONE            "touch.user_calib_done"
#define TOUCH_DEFAULT_X_MIN_RAW                 56
#define TOUCH_DEFAULT_X_MAX_RAW                 159
#define TOUCH_DEFAULT_Y_MIN_RAW                 20
#define TOUCH_DEFAULT_Y_MAX_RAW                 197
#define TOUCH_RAW_ABS_SANITY                    2000000
#define PROP_WHEEL_KEY_MAP                      "wheel_key_map"
#define HSVC_WHEEL_KEY_MAP_MAX                  10
#define PROP_CAR_CUR_BG_LOGO_ID					"car.cur_bg_logo_id"
#define PROP_CAR_REVERSE_CAR_TRACK_LINE_ONOFF	"car.reverse_car_track_line_onoff"
#define PROP_CAR_SUSPENSION_ONOFF				"car.suspension_onoff"
#define PROP_CAR_DRIVE_MODE						"car.drive_mode"
#define PROP_CAR_DEFAULT_PHONELINK_TYPE         "car.default_phonelink_type"
#define PROP_CAR_DEFAULT_AUDIO_OUTPUT  			"car.default_audio_output"
#define PROP_CAR_FMTX_FREQUENCY					"car.fmtx_frequency"
#define PROP_CAR_LAST_SCENE_ID					"car.last_scene_id"
#define PROP_CAR_REVERSE_FLIP_MODE				"car.flip_mode"
#define PROP_APP_MEDIA_MEMORY					HSVC_PROPERTY_APP_MEDIA_MEMORY

#define PROP_SET_VAR_PUBLISH(prop_node)                                                                                \
	do {                                                                                                           \
		prop_node = (unsigned int)msg->data;                                                                   \
		notify.msgType = msg->msgId;                                                                           \
		notify.value = (unsigned int)msg->data;                                                                \
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));                                             \
	} while (0)

#define PROP_GET_VAR_RESPONSE(prop_node)                                                                               \
	do {                                                                                                           \
		unsigned int value = prop_node;                                                                        \
		Response response = { .data = (void *)value, .len = 0 };                                               \
		SAMGR_SendResponse(msg, &response);                                                                    \
	} while (0)

#define GET_PROPERTY_VALUE(keyHandle, keyStr, keyNode, propOri, propNew)                                               \
	do {                                                                                                           \
		int rc;                                                                                                \
		uint16_t valueLen;                                                                                     \
		typeof(propOri->keyNode) keyValue;                                                                     \
		valueLen = sizeof(keyValue);                                                                           \
		rc = hudi_persistentmem_kv_get(keyHandle, keyStr, PropNameLen(keyStr), &keyValue, &valueLen);          \
		if (rc) {                                                                                              \
			keyValue = propOri->keyNode;                                                                   \
			hudi_persistentmem_kv_put(keyHandle, keyStr, PropNameLen(keyStr), &keyValue,                   \
						  sizeof(keyValue));                                                   \
		} else {                                                                                               \
			propOri->keyNode = propNew->keyNode = keyValue;                                                \
		}                                                                                                      \
	} while (0)

typedef struct {
	unsigned char wifiOnOff;
	HsvcPropertyWifiParam wifiParam;
} NetProperty;

typedef struct {
	unsigned char outputDevice;
	unsigned char digitalOutputFormat;
	unsigned char volume;
	unsigned char outputDuplicateMode;
	unsigned char lrBalanceOnOff;
	unsigned char eqOnOff;
	unsigned char eqMode;
	unsigned char twoToneOnOff;
	char lrBalanceParam;
	HsvcPropertyEqParam eqParam;
	HsvcPropertyTwoToneParam twoToneParam;
} AudioProperty;

typedef struct {
	unsigned char mode;
	unsigned char contrast;
	unsigned char brightness;
	unsigned char sharpness;
	unsigned char color;
	unsigned char hue;
	unsigned char colortemp;
	unsigned char noiseRedu;
} HsvcPropertyFactoryVideoParam;

typedef struct {
	int pqOnOff;
	int dynContrastOnOff;
	HsvcPropertyFactoryVideoParam videoSet[3];
	int cvbsAef;
} HsvcPropertyFactoryParam;

typedef struct {
	unsigned char mode;
	unsigned char contrast;
	unsigned char brightness;
	unsigned char sharpness;
	unsigned char color;
	unsigned char hue;
	unsigned char colortemp;
	unsigned char cvbsGain;
	dis_type_e disType;
	dis_layer_e disLayer;
	dis_tv_mode_e sysDisAspect;
	dis_tv_mode_e avAspect;
	float sysZoomFactor;
	uint16_t keystoneBottomWidth;
	uint16_t keystoneTopWidth;
	HsvcKeystone4pProp keystone4p;
	HsvcKeystone4pDriverProp keystone4pDriver;
	unsigned char tvMode;
	HsvcPropertyFactoryParam factoryParam;
	HsvcMultiDisCfg multiDisCfg;
	HsvcMultiScreenCfg multiScreenCfg;
} DisplayProperty;

typedef struct {
	unsigned char language;
	unsigned char timeformat;
	unsigned char timedata[30];
	unsigned char reversingTrack[50]; // �洢��ʽ: "330,70,570,70,275,180,625,180"
	unsigned char flipMode;
	unsigned char uiLayout;
	unsigned char timeAutoSleep;
	unsigned char timeMenuShow;
	unsigned char lcdPwmBacklight;
	unsigned int lcdVcom;
	unsigned char tvType;
	unsigned char airP2pEn;
	HsvcPropertyScaleParam scaleParam;
	char devName[32];
	int touchXMinRaw;
	int touchXMaxRaw;
	int touchYMinRaw;
	int touchYMaxRaw;
	unsigned char touchUserCalibDone;
} SystemProperty;

typedef struct {
	HsvcPropertyCastAircastMode aircastMode;
	HsvcPropertyCastMirrorMode mirrorMode;
	HsvcPropertyCastMirrorRotate mirrorRotate;
	HsvcPropertyCastBrowserLang browserLang;
	HsvcPropertyCastHidCtrlDevice ctrlDevice;
	HsvcPropertyCastHidCtrlChannel ctrlChannel;
	int mirrorAutoRotate;
	int mirrorFullScreen;
	int channel;
	int airP2pSwitchMode;
	char pin[5];
} CastProperty;

typedef struct {
	unsigned char btOnOff;
	HsvcPropertyBtParam btParam;
	int videoDelay;
} BtProperty;

typedef struct {
	int screenId;
	int hdmiRxPort;
} AppProperty;

typedef struct {
	int curBgLogoId;
	char reverseCarTrackLineOnOff;
	char suspensionOnoff;
	HsvcPropertyCarDriveMode driveMode;
	char defaultPhonelinkType;
	char defaultAudioOutput;
	uint16_t fmtxFrequency;
	int lastSceneId;
	unsigned char reverseFlipMode;
	struct {
		uint16_t mv_center;
		uint16_t dts;
	} wheelKeyMap[HSVC_WHEEL_KEY_MAP_MAX];
} CarProperty;

typedef HsvcPropertyMediaMemory MediaMemoryProperty;
typedef struct {
	hudi_handle hudiHandle;
	AudioProperty audioProp;
	AudioProperty audioPropNew;
	DisplayProperty displayProp;
	DisplayProperty displayPropNew;
	SystemProperty systemProp;
	SystemProperty systemPropNew;
	NetProperty netProp;
	NetProperty netPropNew;
	CastProperty castProp;
	CastProperty castPropNew;
	BtProperty btProp;
	BtProperty btPropNew;
	AppProperty appProp;
	AppProperty appPropNew;
	CarProperty carProp;
	CarProperty carPropNew;
	MediaMemoryProperty mediaMemoryProp;
	MediaMemoryProperty mediaMemoryPropNew;
} Property;

typedef struct {
	AudioProperty audioProp;
	DisplayProperty displayProp;
	SystemProperty systemProp;
	NetProperty netProp;
	CastProperty castProp;
	BtProperty btProp;
	AppProperty appProp;
	CarProperty carProp;
	MediaMemoryProperty mediaMemoryProp;
} DefaultProperty;

static Property *g_prop;
//DefaultProperty is for factory reset
static DefaultProperty *g_propDef;
static char g_product_id[16] = {
	0,
};
static unsigned long g_firmware_version = 0;

#ifdef __linux__
static int GetDtsInt32(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static int GetDtsString(const char *path, char *string, int size)
{
	int fd = open(path, O_RDONLY);

	if (fd >= 0) {
		read(fd, string, size);
		close(fd);
		return 0;
	}
	return -1;
}
#endif


static int PropertyPut(HsvcPropertyPutReq *req)
{
	if (!req)
		return -EINVAL;
	int ret = hudi_persistentmem_kv_put(g_prop->hudiHandle, req->name, req->nameLen, req->value, req->valueLen);
	if (ret)
		return ret;

#if defined(CONFIG_HC_ADC_TP)
	if (req->value && req->valueLen == sizeof(int)) {
		int v;
		memcpy(&v, req->value, sizeof(v));
		if (req->nameLen == PropNameLen(PROP_TOUCH_X_MIN_RAW) &&
		    !strncmp(req->name, PROP_TOUCH_X_MIN_RAW, (size_t)req->nameLen)) {
			g_prop->systemPropNew.touchXMinRaw = g_prop->systemProp.touchXMinRaw = v;
		} else if (req->nameLen == PropNameLen(PROP_TOUCH_X_MAX_RAW) &&
			   !strncmp(req->name, PROP_TOUCH_X_MAX_RAW, (size_t)req->nameLen)) {
			g_prop->systemPropNew.touchXMaxRaw = g_prop->systemProp.touchXMaxRaw = v;
		} else if (req->nameLen == PropNameLen(PROP_TOUCH_Y_MIN_RAW) &&
			   !strncmp(req->name, PROP_TOUCH_Y_MIN_RAW, (size_t)req->nameLen)) {
			g_prop->systemPropNew.touchYMinRaw = g_prop->systemProp.touchYMinRaw = v;
		} else if (req->nameLen == PropNameLen(PROP_TOUCH_Y_MAX_RAW) &&
			   !strncmp(req->name, PROP_TOUCH_Y_MAX_RAW, (size_t)req->nameLen)) {
			g_prop->systemPropNew.touchYMaxRaw = g_prop->systemProp.touchYMaxRaw = v;
		}
	}
#endif
	if (req->value && req->valueLen == sizeof(unsigned char)
		&& req->nameLen == PropNameLen(PROP_TOUCH_USER_CALIB_DONE)
		&& !strncmp(req->name, PROP_TOUCH_USER_CALIB_DONE, (size_t)req->nameLen)) {
		unsigned char v;
		memcpy(&v, req->value, sizeof(v));
		g_prop->systemPropNew.touchUserCalibDone = g_prop->systemProp.touchUserCalibDone = v ? 1 : 0;
	}
	if (req->nameLen == PropNameLen(PROP_WHEEL_KEY_MAP) &&
	    !strncmp(req->name, PROP_WHEEL_KEY_MAP, (size_t)req->nameLen) && req->value && req->valueLen > 0) {
		memset(g_prop->carPropNew.wheelKeyMap, 0, sizeof(g_prop->carPropNew.wheelKeyMap));
		uint32_t copyLen = req->valueLen < sizeof(g_prop->carPropNew.wheelKeyMap) ?
					   req->valueLen :
					   (uint32_t)sizeof(g_prop->carPropNew.wheelKeyMap);
		memcpy(g_prop->carPropNew.wheelKeyMap, req->value, copyLen);
		memcpy(g_prop->carProp.wheelKeyMap, g_prop->carPropNew.wheelKeyMap,
		       sizeof(g_prop->carProp.wheelKeyMap));
	}
	if (req->nameLen == PropNameLen(PROP_APP_MEDIA_MEMORY) &&
	    !strncmp(req->name, PROP_APP_MEDIA_MEMORY, (size_t)req->nameLen) && req->value &&
	    req->valueLen == sizeof(g_prop->mediaMemoryPropNew)) {
		memcpy(&g_prop->mediaMemoryPropNew, req->value, sizeof(g_prop->mediaMemoryPropNew));
		memcpy(&g_prop->mediaMemoryProp, &g_prop->mediaMemoryPropNew, sizeof(g_prop->mediaMemoryProp));
	}
	/* Keep runtime value in sync for generic PUT of system.devname. */
	if (req->nameLen == PropNameLen(PROP_SYSTEM_DEVNAME) &&
	    !memcmp(req->name, PROP_SYSTEM_DEVNAME, PropNameLen(PROP_SYSTEM_DEVNAME))) {
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		HsvcPropertyNotifyTopic notify = { 0 };
		uint32_t copyLen = req->valueLen < sizeof(g_prop->systemPropNew.devName) ?
					   req->valueLen :
					   sizeof(g_prop->systemPropNew.devName);
		memset(g_prop->systemPropNew.devName, 0, sizeof(g_prop->systemPropNew.devName));
		if (req->value && copyLen > 0)
			memcpy(g_prop->systemPropNew.devName, req->value, copyLen);
		notify.msgType = HSVC_PROPERTY_MSG_SET_DEV_NAME;
		memcpy(notify.devName, g_prop->systemPropNew.devName, sizeof(notify.devName));
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}

	return 0;
}

static HsvcPropertyGetResp *PropertyGetWheelKeyMapFromCarProp(void)
{
	uint16_t valueLen = (uint16_t)sizeof(g_prop->carProp.wheelKeyMap);
	HsvcPropertyGetResp *resp = malloc(sizeof(*resp) + valueLen);
	if (!resp)
		return NULL;
	memcpy(resp->value, g_prop->carProp.wheelKeyMap, valueLen);
	resp->valueLen = valueLen;

	return resp;
}
static HsvcPropertyGetResp *PropertyGet(HsvcPropertyGetReq *req)
{
	if (!req)
		return NULL;
	if (g_prop && req->nameLen == PropNameLen(PROP_WHEEL_KEY_MAP) &&
	    !strncmp(req->name, PROP_WHEEL_KEY_MAP, (size_t)req->nameLen))
		return PropertyGetWheelKeyMapFromCarProp();
	uint16_t valueLen;
	if (hudi_persistentmem_kv_get_value_len(g_prop->hudiHandle, req->name, req->nameLen, &valueLen) < 0)
		return NULL;
	HsvcPropertyGetResp *resp = malloc(sizeof(*resp) + valueLen);
	if (!resp)
		return NULL;
	if (hudi_persistentmem_kv_get(g_prop->hudiHandle, req->name, req->nameLen, resp->value, &valueLen) < 0) {
		free(resp);
		return NULL;
	}
	resp->valueLen = valueLen;
	return resp;
}

static void SaveAudioProperty(void)
{
	AudioProperty *prop = &g_prop->audioProp;
	AudioProperty *propNew = &g_prop->audioPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->outputDevice != propNew->outputDevice)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_OUTPUTDEVICE, PropNameLen(PROP_AUDIO_OUTPUTDEVICE),
					  &propNew->outputDevice, sizeof(propNew->outputDevice));
	if (prop->digitalOutputFormat != propNew->digitalOutputFormat)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_DIGITALFORMAT, PropNameLen(PROP_AUDIO_DIGITALFORMAT),
					  &propNew->digitalOutputFormat, sizeof(propNew->digitalOutputFormat));
	if (prop->volume != propNew->volume)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_VOLUME, PropNameLen(PROP_AUDIO_VOLUME), &propNew->volume,
					  sizeof(propNew->volume));
	if (prop->outputDuplicateMode != propNew->outputDuplicateMode)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_DUPLICATEMODE, PropNameLen(PROP_AUDIO_DUPLICATEMODE),
					  &propNew->outputDuplicateMode, sizeof(propNew->outputDuplicateMode));
	if (prop->lrBalanceOnOff != propNew->lrBalanceOnOff)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_LRBALANCE_ONOFF, PropNameLen(PROP_AUDIO_LRBALANCE_ONOFF),
					  &propNew->lrBalanceOnOff, sizeof(propNew->lrBalanceOnOff));
	if (prop->lrBalanceParam != propNew->lrBalanceParam)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_LRBALANCE_PARAM, PropNameLen(PROP_AUDIO_LRBALANCE_PARAM),
					  &propNew->lrBalanceParam, sizeof(propNew->lrBalanceParam));
	if (prop->eqOnOff != propNew->eqOnOff)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_EQ_ONOFF, PropNameLen(PROP_AUDIO_EQ_ONOFF), &propNew->eqOnOff,
					  sizeof(propNew->eqOnOff));
	if (prop->eqMode != propNew->eqMode)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_EQ_MODE, PropNameLen(PROP_AUDIO_EQ_MODE), &propNew->eqMode,
					  sizeof(propNew->eqMode));
	if (memcmp(&prop->eqParam, &propNew->eqParam, sizeof(HsvcPropertyEqParam)))
		hudi_persistentmem_kv_put(h, PROP_AUDIO_EQ_PARAM, PropNameLen(PROP_AUDIO_EQ_PARAM), &propNew->eqParam,
					  sizeof(propNew->eqParam));
	if (prop->twoToneOnOff != propNew->twoToneOnOff)
		hudi_persistentmem_kv_put(h, PROP_AUDIO_TWOTONE_ONOFF, PropNameLen(PROP_AUDIO_TWOTONE_ONOFF),
					  &propNew->twoToneOnOff, sizeof(propNew->twoToneOnOff));
	if (memcmp(&prop->twoToneParam, &propNew->twoToneParam, sizeof(HsvcPropertyTwoToneParam)))
		hudi_persistentmem_kv_put(h, PROP_AUDIO_TWOTONE_PARAM, PropNameLen(PROP_AUDIO_TWOTONE_PARAM),
					  &propNew->twoToneParam, sizeof(propNew->twoToneParam));

	*prop = *propNew;
}

static void SaveDisplayProperty(void)
{
	DisplayProperty *prop = &g_prop->displayProp;
	DisplayProperty *propNew = &g_prop->displayPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->mode != propNew->mode)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_MODE, PropNameLen(PROP_DISPLAY_MODE), &propNew->mode,
					  sizeof(propNew->mode));
	if (prop->contrast != propNew->contrast)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_CONTRAST, PropNameLen(PROP_DISPLAY_CONTRAST),
					  &propNew->contrast, sizeof(propNew->contrast));
	if (prop->brightness != propNew->brightness)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_BRIGHTNESS, PropNameLen(PROP_DISPLAY_BRIGHTNESS),
					  &propNew->brightness, sizeof(propNew->brightness));
	if (prop->sharpness != propNew->sharpness)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_SHARPNESS, PropNameLen(PROP_DISPLAY_SHARPNESS),
					  &propNew->sharpness, sizeof(propNew->sharpness));
	if (prop->color != propNew->color)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_COLOR, PropNameLen(PROP_DISPLAY_COLOR), &propNew->color,
					  sizeof(propNew->color));
	if (prop->hue != propNew->hue)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_HUE, PropNameLen(PROP_DISPLAY_HUE), &propNew->hue,
					  sizeof(propNew->hue));
	if (prop->colortemp != propNew->colortemp)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_COLOR_TEMP, PropNameLen(PROP_DISPLAY_COLOR_TEMP),
					  &propNew->colortemp, sizeof(propNew->colortemp));
	if (prop->cvbsGain != propNew->cvbsGain)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_CVBS_GAIN, PropNameLen(PROP_DISPLAY_CVBS_GAIN),
					  &propNew->cvbsGain, sizeof(propNew->cvbsGain));
	if (prop->disType != propNew->disType)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_DISTYPE, PropNameLen(PROP_DISPLAY_DISTYPE), &propNew->disType,
					  sizeof(propNew->disType));
	if (prop->disLayer != propNew->disLayer)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_DISLAYER, PropNameLen(PROP_DISPLAY_DISLAYER),
					  &propNew->disLayer, sizeof(propNew->disLayer));
	if (prop->sysDisAspect != propNew->sysDisAspect)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_SYSDISASPECT, PropNameLen(PROP_DISPLAY_SYSDISASPECT),
					  &propNew->sysDisAspect, sizeof(propNew->sysDisAspect));
	if (prop->sysZoomFactor != propNew->sysZoomFactor)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_SYSZOOMFACTOR, PropNameLen(PROP_DISPLAY_SYSZOOMFACTOR),
					  &propNew->sysZoomFactor, sizeof(propNew->sysZoomFactor));
	if (prop->avAspect != propNew->avAspect)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_AVASPECT, PropNameLen(PROP_DISPLAY_AVASPECT),
					  &propNew->avAspect, sizeof(propNew->avAspect));
	if (prop->keystoneTopWidth != propNew->keystoneTopWidth)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_KEYSTONE_TOP_W, PropNameLen(PROP_DISPLAY_KEYSTONE_TOP_W),
					  &propNew->keystoneTopWidth, sizeof(propNew->keystoneTopWidth));
	if (prop->keystoneBottomWidth != propNew->keystoneBottomWidth)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_KEYSTONE_BOTTOM_W,
					  PropNameLen(PROP_DISPLAY_KEYSTONE_BOTTOM_W), &propNew->keystoneBottomWidth,
					  sizeof(propNew->keystoneBottomWidth));
	if (memcmp(&prop->keystone4p, &propNew->keystone4p, sizeof(HsvcKeystone4pProp))) {
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_KEYSTONE_4P, PropNameLen(PROP_DISPLAY_KEYSTONE_4P),
					  &propNew->keystone4p, sizeof(propNew->keystone4p));
		/*
		printf("Save keystone 4p: mode=%u, angle=(%.1f,%.1f,%.1f);\n  points=(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)\n",
		       propNew->keystone4p.mode,
		       propNew->keystone4p.angle.yaw, propNew->keystone4p.angle.pitch, propNew->keystone4p.angle.roll,
		       propNew->keystone4p.points.x0, propNew->keystone4p.points.y0,
		       propNew->keystone4p.points.x1, propNew->keystone4p.points.y1,
		       propNew->keystone4p.points.x2, propNew->keystone4p.points.y2,
		       propNew->keystone4p.points.x3, propNew->keystone4p.points.y3);
		*/
	}
	if (memcmp(&prop->keystone4pDriver, &propNew->keystone4pDriver, sizeof(HsvcKeystone4pDriverProp)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_KEYSTONE_4P_DRIVER,
					  PropNameLen(PROP_DISPLAY_KEYSTONE_4P_DRIVER), &propNew->keystone4pDriver,
					  sizeof(propNew->keystone4pDriver));
	if (prop->tvMode != propNew->tvMode)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_TV_MODE, PropNameLen(PROP_DISPLAY_TV_MODE), &propNew->tvMode,
					  sizeof(propNew->tvMode));
	if (prop->factoryParam.pqOnOff != propNew->factoryParam.pqOnOff)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_PQ_ONOFF, PropNameLen(PROP_DISPLAY_FACTORY_PQ_ONOFF),
					  &propNew->factoryParam.pqOnOff, sizeof(propNew->factoryParam.pqOnOff));
	if (prop->factoryParam.dynContrastOnOff != propNew->factoryParam.dynContrastOnOff)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_DYN_CONTRAST_ONOFF,
					  PropNameLen(PROP_DISPLAY_FACTORY_DYN_CONTRAST_ONOFF),
					  &propNew->factoryParam.dynContrastOnOff,
					  sizeof(propNew->factoryParam.dynContrastOnOff));
	if (memcmp(&prop->factoryParam.videoSet[0], &propNew->factoryParam.videoSet[0],
		   sizeof(HsvcPropertyFactoryVideoParam)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_CVBS,
					  PropNameLen(PROP_DISPLAY_FACTORY_PICTURE_PARAM_CVBS),
					  &propNew->factoryParam.videoSet[0],
					  sizeof(propNew->factoryParam.videoSet[0]));
	if (memcmp(&prop->factoryParam.videoSet[1], &propNew->factoryParam.videoSet[1],
		   sizeof(HsvcPropertyFactoryVideoParam)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_HDMI,
					  PropNameLen(PROP_DISPLAY_FACTORY_PICTURE_PARAM_HDMI),
					  &propNew->factoryParam.videoSet[1],
					  sizeof(propNew->factoryParam.videoSet[1]));
	if (memcmp(&prop->factoryParam.videoSet[2], &propNew->factoryParam.videoSet[2],
		   sizeof(HsvcPropertyFactoryVideoParam)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_MP,
					  PropNameLen(PROP_DISPLAY_FACTORY_PICTURE_PARAM_MP),
					  &propNew->factoryParam.videoSet[2],
					  sizeof(propNew->factoryParam.videoSet[2]));
	if (prop->factoryParam.cvbsAef != propNew->factoryParam.cvbsAef)
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_FACTORY_CVBS_AEF, PropNameLen(PROP_DISPLAY_FACTORY_CVBS_AEF),
					  &propNew->factoryParam.cvbsAef, sizeof(propNew->factoryParam.cvbsAef));
	if (memcmp(&prop->multiDisCfg, &propNew->multiDisCfg, sizeof(HsvcMultiDisCfg)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_MULTI_DIS_CONFIG, PropNameLen(PROP_DISPLAY_MULTI_DIS_CONFIG),
					  &propNew->multiDisCfg, sizeof(HsvcMultiDisCfg));
	if (memcmp(&prop->multiScreenCfg, &propNew->multiScreenCfg, sizeof(HsvcMultiScreenCfg)))
		hudi_persistentmem_kv_put(h, PROP_DISPLAY_MULTI_DIS_SCREEN, PropNameLen(PROP_DISPLAY_MULTI_DIS_SCREEN),
					  &propNew->multiScreenCfg, sizeof(HsvcMultiScreenCfg));

	*prop = *propNew;
}

static void LoadAudioEqDefaultParam(void)
{
	int rc;
	uint16_t valueLen;
	typeof(g_propDef->audioProp.eqParam) keyValue;

	valueLen = sizeof(keyValue);
	rc = hudi_persistentmem_kv_get(g_prop->hudiHandle, PROP_AUDIO_EQ_DEFAULT_PARAM,
		PropNameLen(PROP_AUDIO_EQ_DEFAULT_PARAM), &keyValue, &valueLen);
	if (rc) {
		keyValue = g_propDef->audioProp.eqParam;
		hudi_persistentmem_kv_put(g_prop->hudiHandle, PROP_AUDIO_EQ_DEFAULT_PARAM,
			PropNameLen(PROP_AUDIO_EQ_DEFAULT_PARAM), &keyValue, sizeof(keyValue));
	} else {
		g_propDef->audioProp.eqParam = keyValue;
		g_prop->audioProp.eqParam = keyValue;
		g_prop->audioPropNew.eqParam = keyValue;
	}
}

static void SaveSystemProperty(void)
{
	SystemProperty *prop = &g_prop->systemProp;
	SystemProperty *propNew = &g_prop->systemPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->language != propNew->language)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_LANGUAGE, PropNameLen(PROP_SYSTEM_LANGUAGE),
			&propNew->language, sizeof(propNew->language));

	if (prop->timeformat != propNew->timeformat)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_TIMEFORMAT, PropNameLen(PROP_SYSTEM_TIMEFORMAT),
			&propNew->timeformat, sizeof(propNew->timeformat));

	if (strcmp((char *)prop->timedata, (char *)propNew->timedata) != 0)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_TIMEDATA, PropNameLen(PROP_SYSTEM_TIMEDATA),
					  &propNew->timedata, sizeof(propNew->timedata));

	if (strcmp((char *)prop->reversingTrack, (char *)propNew->reversingTrack) != 0)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_REVERSING_TRACK, PropNameLen(PROP_SYSTEM_REVERSING_TRACK),
					  &propNew->reversingTrack, sizeof(propNew->reversingTrack));

	if (prop->flipMode != propNew->flipMode)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_FLIP_MODE, PropNameLen(PROP_SYSTEM_FLIP_MODE),
			&propNew->flipMode, sizeof(propNew->flipMode));
	if (prop->uiLayout != propNew->uiLayout)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_UI_LAYOUT, PropNameLen(PROP_SYSTEM_UI_LAYOUT),
			&propNew->uiLayout, sizeof(propNew->uiLayout));
	if (prop->timeAutoSleep != propNew->timeAutoSleep)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_TIME_AUTO_SLEEP, PropNameLen(PROP_SYSTEM_TIME_AUTO_SLEEP),
			&propNew->timeAutoSleep, sizeof(propNew->timeAutoSleep));
	if (prop->timeMenuShow != propNew->timeMenuShow)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_TIME_MENU_SHOW, PropNameLen(PROP_SYSTEM_TIME_MENU_SHOW),
			&propNew->timeMenuShow, sizeof(propNew->timeMenuShow));

	if (prop->scaleParam.dis_x != propNew->scaleParam.dis_x)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_X, PropNameLen(PROP_SYSTEM_SCALE_X),
			&propNew->scaleParam.dis_x, sizeof(propNew->scaleParam.dis_x));
	if (prop->scaleParam.dis_y != propNew->scaleParam.dis_y)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_Y, PropNameLen(PROP_SYSTEM_SCALE_Y),
			&propNew->scaleParam.dis_y, sizeof(propNew->scaleParam.dis_y));
	if (prop->scaleParam.dis_w != propNew->scaleParam.dis_w)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_W, PropNameLen(PROP_SYSTEM_SCALE_W),
			&propNew->scaleParam.dis_w, sizeof(propNew->scaleParam.dis_w));
	if (prop->scaleParam.dis_h != propNew->scaleParam.dis_h)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_H, PropNameLen(PROP_SYSTEM_SCALE_H),
			&propNew->scaleParam.dis_h, sizeof(propNew->scaleParam.dis_h));
	if (prop->scaleParam.aspectMode != propNew->scaleParam.aspectMode)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_DIS_MODE, PropNameLen(PROP_SYSTEM_SCALE_DIS_MODE),
			&propNew->scaleParam.aspectMode, sizeof(propNew->scaleParam.aspectMode));
	if (prop->scaleParam.zoomCount != propNew->scaleParam.zoomCount)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_SCALE_ZOOM_COUNT, PropNameLen(PROP_SYSTEM_SCALE_ZOOM_COUNT),
			&propNew->scaleParam.zoomCount, sizeof(propNew->scaleParam.zoomCount));
	if (prop->lcdPwmBacklight != propNew->lcdPwmBacklight)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_LCD_PWM_BLIGHT, PropNameLen(PROP_SYSTEM_LCD_PWM_BLIGHT),
			&propNew->lcdPwmBacklight, sizeof(propNew->lcdPwmBacklight));
	if (prop->lcdVcom != propNew->lcdVcom)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_LCD_VCOM, PropNameLen(PROP_SYSTEM_LCD_VCOM), &propNew->lcdVcom,
					  sizeof(propNew->lcdVcom));
	if (prop->tvType != propNew->tvType)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_TV_TYPE, PropNameLen(PROP_SYSTEM_TV_TYPE),
			&propNew->tvType, sizeof(propNew->tvType));
	if (prop->airP2pEn != propNew->airP2pEn)
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_AIRP2P_EN, PropNameLen(PROP_SYSTEM_AIRP2P_EN),
			&propNew->airP2pEn, sizeof(propNew->airP2pEn));
	if (memcmp(prop->devName, propNew->devName, sizeof(propNew->devName)))
		hudi_persistentmem_kv_put(h, PROP_SYSTEM_DEVNAME, PropNameLen(PROP_SYSTEM_DEVNAME),
			&propNew->devName, sizeof(propNew->devName));
	if (prop->touchXMinRaw != propNew->touchXMinRaw)
		hudi_persistentmem_kv_put(h, PROP_TOUCH_X_MIN_RAW, PropNameLen(PROP_TOUCH_X_MIN_RAW),
			&propNew->touchXMinRaw, sizeof(propNew->touchXMinRaw));
	if (prop->touchXMaxRaw != propNew->touchXMaxRaw)
		hudi_persistentmem_kv_put(h, PROP_TOUCH_X_MAX_RAW, PropNameLen(PROP_TOUCH_X_MAX_RAW),
			&propNew->touchXMaxRaw, sizeof(propNew->touchXMaxRaw));
	if (prop->touchYMinRaw != propNew->touchYMinRaw)
		hudi_persistentmem_kv_put(h, PROP_TOUCH_Y_MIN_RAW, PropNameLen(PROP_TOUCH_Y_MIN_RAW),
			&propNew->touchYMinRaw, sizeof(propNew->touchYMinRaw));
	if (prop->touchYMaxRaw != propNew->touchYMaxRaw)
		hudi_persistentmem_kv_put(h, PROP_TOUCH_Y_MAX_RAW, PropNameLen(PROP_TOUCH_Y_MAX_RAW),
			&propNew->touchYMaxRaw, sizeof(propNew->touchYMaxRaw));
	if (prop->touchUserCalibDone != propNew->touchUserCalibDone)
		hudi_persistentmem_kv_put(h, PROP_TOUCH_USER_CALIB_DONE, PropNameLen(PROP_TOUCH_USER_CALIB_DONE),
			&propNew->touchUserCalibDone, sizeof(propNew->touchUserCalibDone));

	*prop = *propNew;
}

static void SaveNetProperty(void)
{
	NetProperty *prop = &g_prop->netProp;
	NetProperty *propNew = &g_prop->netPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->wifiOnOff != propNew->wifiOnOff)
		hudi_persistentmem_kv_put(h, PROP_NET_WIFI_ONOFF, PropNameLen(PROP_NET_WIFI_ONOFF), &propNew->wifiOnOff, sizeof(propNew->wifiOnOff));
	if (memcmp(&prop->wifiParam, &propNew->wifiParam, sizeof(HsvcPropertyWifiParam)))
		hudi_persistentmem_kv_put(h, PROP_NET_WIFI_PARAM, PropNameLen(PROP_NET_WIFI_PARAM), &propNew->wifiParam, sizeof(propNew->wifiParam));
	*prop = *propNew;
}

static void SaveCastProperty(void)
{
	CastProperty *prop = &g_prop->castProp;
	CastProperty *propNew = &g_prop->castPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->aircastMode != propNew->aircastMode)
		hudi_persistentmem_kv_put(h, PROP_CAST_AIRCAST_MODE, PropNameLen(PROP_CAST_AIRCAST_MODE), &propNew->aircastMode, sizeof(propNew->aircastMode));
	if (prop->mirrorMode != propNew->mirrorMode)
		hudi_persistentmem_kv_put(h, PROP_CAST_MIRROR_MODE, PropNameLen(PROP_CAST_MIRROR_MODE), &propNew->mirrorMode, sizeof(propNew->mirrorMode));
	if (prop->mirrorRotate != propNew->mirrorRotate)
		hudi_persistentmem_kv_put(h, PROP_CAST_MIRROR_ROTATE, PropNameLen(PROP_CAST_MIRROR_ROTATE), &propNew->mirrorRotate, sizeof(propNew->mirrorRotate));
	if (prop->mirrorAutoRotate != propNew->mirrorAutoRotate)
		hudi_persistentmem_kv_put(h, PROP_CAST_MIRROR_AUTO_ROTATE, PropNameLen(PROP_CAST_MIRROR_AUTO_ROTATE), &propNew->mirrorAutoRotate, sizeof(propNew->mirrorAutoRotate));
	if (prop->mirrorFullScreen != propNew->mirrorFullScreen)
		hudi_persistentmem_kv_put(h, PROP_CAST_MIRROR_FULL_SCREEN, PropNameLen(PROP_CAST_MIRROR_FULL_SCREEN), &propNew->mirrorFullScreen, sizeof(propNew->mirrorFullScreen));
	if (prop->browserLang != propNew->browserLang)
		hudi_persistentmem_kv_put(h, PROP_CAST_BROWSER_LANGUAGE, PropNameLen(PROP_CAST_BROWSER_LANGUAGE), &propNew->browserLang, sizeof(propNew->browserLang));
	if (prop->channel != propNew->channel)
		hudi_persistentmem_kv_put(h, PROP_AIRP2P_CHANNEL, PropNameLen(PROP_AIRP2P_CHANNEL), &propNew->channel, sizeof(propNew->channel));
	if (prop->airP2pSwitchMode != propNew->airP2pSwitchMode)
		hudi_persistentmem_kv_put(h, PROP_AIRP2P_SWITCH_MODE, PropNameLen(PROP_AIRP2P_SWITCH_MODE), &propNew->airP2pSwitchMode, sizeof(propNew->airP2pSwitchMode));
	*prop = *propNew;
}

static void SaveBtProperty(void)
{
	BtProperty *prop = &g_prop->btProp;
	BtProperty *propNew = &g_prop->btPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->btOnOff != propNew->btOnOff)
		hudi_persistentmem_kv_put(h, PROP_BT_ONOFF, PropNameLen(PROP_BT_ONOFF), &propNew->btOnOff, sizeof(propNew->btOnOff));
	if (memcmp(&prop->btParam, &propNew->btParam, sizeof(HsvcPropertyBtParam)))
		hudi_persistentmem_kv_put(h, PROP_BT_PARAM, PropNameLen(PROP_BT_PARAM), &propNew->btParam, sizeof(propNew->btParam));
	if (prop->videoDelay != propNew->videoDelay)
		hudi_persistentmem_kv_put(h, PROP_BT_VIDEO_DELAY, PropNameLen(PROP_BT_VIDEO_DELAY), &propNew->videoDelay, sizeof(propNew->videoDelay));
	*prop = *propNew;

}

static void SaveAppProperty(void)
{
	AppProperty *prop = &g_prop->appProp;
	AppProperty *propNew = &g_prop->appPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->screenId != propNew->screenId)
		hudi_persistentmem_kv_put(h, PROP_APP_SCREEN_ID, PropNameLen(PROP_APP_SCREEN_ID), &propNew->screenId, sizeof(propNew->screenId));
	if (prop->hdmiRxPort != propNew->hdmiRxPort)
		hudi_persistentmem_kv_put(h, PROP_APP_HDMI_RX_PORT, PropNameLen(PROP_APP_HDMI_RX_PORT), &propNew->hdmiRxPort, sizeof(propNew->hdmiRxPort));

	*prop = *propNew;
}

static void SaveMediaMemoryProperty(void)
{
	MediaMemoryProperty *prop = &g_prop->mediaMemoryProp;
	MediaMemoryProperty *propNew = &g_prop->mediaMemoryPropNew;
	hudi_handle h = g_prop->hudiHandle;
	if (memcmp(prop, propNew, sizeof(*prop)))
		hudi_persistentmem_kv_put(h, PROP_APP_MEDIA_MEMORY, PropNameLen(PROP_APP_MEDIA_MEMORY),
			propNew, sizeof(*propNew));
	*prop = *propNew;
}
static void SaveCarProperty(void)
{
	CarProperty *prop = &g_prop->carProp;
	CarProperty *propNew = &g_prop->carPropNew;
	hudi_handle h = g_prop->hudiHandle;

	if (prop->curBgLogoId != propNew->curBgLogoId)
		hudi_persistentmem_kv_put(h, PROP_CAR_CUR_BG_LOGO_ID, PropNameLen(PROP_CAR_CUR_BG_LOGO_ID), &propNew->curBgLogoId, sizeof(propNew->curBgLogoId));
	if (prop->reverseCarTrackLineOnOff != propNew->reverseCarTrackLineOnOff)
		hudi_persistentmem_kv_put(h, PROP_CAR_REVERSE_CAR_TRACK_LINE_ONOFF, PropNameLen(PROP_CAR_REVERSE_CAR_TRACK_LINE_ONOFF), &propNew->reverseCarTrackLineOnOff, sizeof(propNew->reverseCarTrackLineOnOff));
	if (prop->suspensionOnoff != propNew->suspensionOnoff)
		hudi_persistentmem_kv_put(h, PROP_CAR_SUSPENSION_ONOFF, PropNameLen(PROP_CAR_SUSPENSION_ONOFF), &propNew->suspensionOnoff, sizeof(propNew->suspensionOnoff));
	if (prop->driveMode != propNew->driveMode)
		hudi_persistentmem_kv_put(h, PROP_CAR_DRIVE_MODE, PropNameLen(PROP_CAR_DRIVE_MODE), &propNew->driveMode, sizeof(propNew->driveMode));
	if (prop->defaultPhonelinkType != propNew->defaultPhonelinkType)
		hudi_persistentmem_kv_put(h, PROP_CAR_DEFAULT_PHONELINK_TYPE, PropNameLen(PROP_CAR_DEFAULT_PHONELINK_TYPE), &propNew->defaultPhonelinkType, sizeof(propNew->defaultPhonelinkType));
	if (prop->defaultAudioOutput != propNew->defaultAudioOutput)
		hudi_persistentmem_kv_put(h, PROP_CAR_DEFAULT_AUDIO_OUTPUT, PropNameLen(PROP_CAR_DEFAULT_AUDIO_OUTPUT), &propNew->defaultAudioOutput, sizeof(propNew->defaultAudioOutput));
	if (prop->fmtxFrequency != propNew->fmtxFrequency)
		hudi_persistentmem_kv_put(h, PROP_CAR_FMTX_FREQUENCY, PropNameLen(PROP_CAR_FMTX_FREQUENCY), &propNew->fmtxFrequency, sizeof(propNew->fmtxFrequency));
	if (prop->lastSceneId != propNew->lastSceneId)
		hudi_persistentmem_kv_put(h, PROP_CAR_LAST_SCENE_ID, PropNameLen(PROP_CAR_LAST_SCENE_ID), &propNew->lastSceneId, sizeof(propNew->lastSceneId));
	if (prop->reverseFlipMode != propNew->reverseFlipMode)
		hudi_persistentmem_kv_put(h, PROP_CAR_REVERSE_FLIP_MODE, PropNameLen(PROP_CAR_REVERSE_FLIP_MODE), &propNew->reverseFlipMode, sizeof(propNew->reverseFlipMode));
	if (memcmp(prop->wheelKeyMap, propNew->wheelKeyMap, sizeof(propNew->wheelKeyMap))) {
		int propNewEmpty = 1;
		int propHasData = 0;
		for (int i = 0; i < HSVC_WHEEL_KEY_MAP_MAX; i++) {
			if (propNew->wheelKeyMap[i].mv_center != 0 ||
			    propNew->wheelKeyMap[i].dts != 0)
				propNewEmpty = 0;
			if (prop->wheelKeyMap[i].mv_center != 0 ||
			    prop->wheelKeyMap[i].dts != 0)
				propHasData = 1;
		}
		if (propNewEmpty && propHasData) {
			memcpy(propNew->wheelKeyMap, prop->wheelKeyMap,
				sizeof(propNew->wheelKeyMap));
		} else {
			int wret = hudi_persistentmem_kv_put(h, PROP_WHEEL_KEY_MAP, PropNameLen(PROP_WHEEL_KEY_MAP),
				propNew->wheelKeyMap, sizeof(propNew->wheelKeyMap));
		}
	}
	*prop = *propNew;
}

static void SaveProperty(void)
{
	SaveAudioProperty();
	SaveDisplayProperty();
	SaveSystemProperty();
	SaveNetProperty();
	SaveCastProperty();
	SaveBtProperty();
	SaveAppProperty();
	SaveCarProperty();
	SaveMediaMemoryProperty();
}

//TRUE: has handled the message; FALSE: do not handle the memssage
static BOOL SystemPropMessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	SystemProperty *propNew = &g_prop->systemPropNew;
	BOOL handled = TRUE;

	HsvcPropertyEqBandInfo banInfo;
	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_SET_SYSTEM_LANGUAGE: {
		PROP_SET_VAR_PUBLISH(propNew->language);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_LANGUAGE: {
		PROP_GET_VAR_RESPONSE(propNew->language);
		break;
	}

	case HSVC_PROPERTY_MSG_SET_SYSTEM_TIMEFORMAT: {
		PROP_SET_VAR_PUBLISH(propNew->timeformat);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TIMEFORMAT: {
		PROP_GET_VAR_RESPONSE(propNew->timeformat);
		break;
	}

	case HSVC_PROPERTY_MSG_SET_SYSTEM_TIMEDATA: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&propNew->timedata, msg->data, sizeof(propNew->timedata));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TIMEDATA: {
		char *timedata = malloc(sizeof(propNew->timedata));
		if (!timedata)
			timedata = (void *)(-ENOMEM);
		else
			memcpy(timedata, &propNew->timedata, sizeof(propNew->timedata));
		Response response = { .data = (void *)timedata, .len = sizeof(propNew->timedata) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_PROPERTY_MSG_SET_SYSTEM_REVERSING_TRACK: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&propNew->reversingTrack, msg->data, sizeof(propNew->reversingTrack));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_REVERSING_TRACK: {
		char *reversingTrack = malloc(sizeof(propNew->reversingTrack));
		if (!reversingTrack)
			reversingTrack = (void *)(-ENOMEM);
		else
			memcpy(reversingTrack, &propNew->reversingTrack, sizeof(propNew->reversingTrack));
		Response response = { .data = (void *)reversingTrack, .len = sizeof(propNew->reversingTrack) };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_PROPERTY_MSG_SET_SYSTEM_FLIP_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->flipMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_FLIP_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->flipMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_UI_LAYOUT: {
		PROP_SET_VAR_PUBLISH(propNew->uiLayout);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_UI_LAYOUT: {
		PROP_GET_VAR_RESPONSE(propNew->uiLayout);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_LCD_PWM_BLIGHT: {
		PROP_SET_VAR_PUBLISH(propNew->lcdPwmBacklight);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_LCD_PWM_BLIGHT: {
		PROP_GET_VAR_RESPONSE(propNew->lcdPwmBacklight);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_LCD_VCOM: {
		PROP_SET_VAR_PUBLISH(propNew->lcdVcom);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_LCD_VCOM: {
		PROP_GET_VAR_RESPONSE(propNew->lcdVcom);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_TIME_AUTO_SLEEP: {
		PROP_SET_VAR_PUBLISH(propNew->timeAutoSleep);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TIME_AUTO_SLEEP: {
		PROP_GET_VAR_RESPONSE(propNew->timeAutoSleep);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_TIME_MENU_SHOW: {
		PROP_SET_VAR_PUBLISH(propNew->timeMenuShow);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TIME_MENU_SHOW: {
		PROP_GET_VAR_RESPONSE(propNew->timeMenuShow);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_SCALE_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&propNew->scaleParam, msg->data, sizeof(HsvcPropertyScaleParam));

		notify.msgType = msg->msgId;
		notify.scaleParam = propNew->scaleParam;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_SCALE_PARAM: {
		HsvcPropertyScaleParam *scaleParam = malloc(sizeof(HsvcPropertyScaleParam));
		if (!scaleParam)
			scaleParam = (void *)(-ENOMEM);
		else
			memcpy(scaleParam, &propNew->scaleParam, sizeof(HsvcPropertyScaleParam));
		Response response = { .data = (void *)scaleParam, .len = sizeof(HsvcPropertyScaleParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID: {
		char *product_id = malloc(sizeof(g_product_id));
		if (!product_id)
			product_id = (void *)(-ENOMEM);
		else
			memcpy(product_id, g_product_id, sizeof(g_product_id));
		Response response = { .data = (void *)product_id, .len = sizeof(g_product_id) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER: {
		Response response = { .data = (void *)g_firmware_version, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE: {
		PROP_GET_VAR_RESPONSE(propNew->tvType);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE: {
		propNew->tvType = (unsigned int)(msg->data);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_SYSTEM_AIRP2P_EN: {
		PROP_GET_VAR_RESPONSE(propNew->airP2pEn);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_SYSTEM_AIRP2P_EN: {
		propNew->airP2pEn = (unsigned int)(msg->data);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DEV_NAME: {
		char *devName = malloc(sizeof(propNew->devName));
		if (!devName)
			devName = (void *)(-ENOMEM);
		else
			memcpy(devName, &propNew->devName, sizeof(propNew->devName));
		Response response = { .data = (void *)devName, .len = sizeof(propNew->devName) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DEV_NAME: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&propNew->devName, msg->data, sizeof(propNew->devName));
		break;
	}
	default:
		handled = FALSE;
		break;
	}

	return handled;
}

static void MultiDisSrcToMultiScreenCfg(HsvcMultiDisSrc *multiSrc, HsvcMultiScreenCfg *multiScreen)
{
	if (HSVC_DIS_TYPE_UHD == multiSrc->disType)
		multiScreen->screen |= (1 << multiSrc->multiSrc);
	else
		multiScreen->screen &= ~(1 << multiSrc->multiSrc);

	if (HSVC_DIS_LAYER_AUXP == multiSrc->disLayer)
		multiScreen->layer |= (1 << multiSrc->multiSrc);
	else
		multiScreen->layer &= ~(1 << multiSrc->multiSrc);
}

static void MultiScreenCfgToMultiDisSrc(HsvcMultiScreenCfg *multiScreen, HsvcMultiDisSrc *multiSrc)
{
	if (multiScreen->screen & (1 << multiSrc->multiSrc))
		multiSrc->disType = HSVC_DIS_TYPE_UHD;
	else
		multiSrc->disType = HSVC_DIS_TYPE_HD;

	if (multiScreen->layer & (1 << multiSrc->multiSrc))
		multiSrc->disLayer = HSVC_DIS_LAYER_AUXP;
	else
		multiSrc->disLayer = HSVC_DIS_LAYER_MAIN;
}

//TRUE: has handled the message; FALSE: do not handle the memssage
static BOOL DisplayPropMessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	BOOL handled = TRUE;

	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_SET_DISPLAY_MODE: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.mode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_MODE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.mode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_CONTRAST: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.contrast);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_CONTRAST: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.contrast);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_BRIGHTNESS: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.brightness);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_BRIGHTNESS: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.brightness);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SHARPNESS: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.sharpness);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SHARPNESS: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.sharpness);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_COLOR: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.color);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.color);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_HUE: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.hue);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_HUE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.hue);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_COLOR_TEMP: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.colortemp);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR_TEMP: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.colortemp);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_GAIN: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.cvbsGain);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_GAIN: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.cvbsGain);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_DISTYPE: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.disType);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_DISTYPE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.disType);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_DISLAYER: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.disLayer);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_DISLAYER: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.disLayer);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SYSDISASPECT: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.sysDisAspect);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SYSDISASPECT: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.sysDisAspect);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SYSZOOMFACTOR: {
		g_prop->displayPropNew.sysZoomFactor = *(float *)&msg->data;
		notify.msgType = msg->msgId;
		notify.value = *(unsigned int *)&msg->data;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SYSZOOMFACTOR: {
		float sysZoomFactor = g_prop->displayPropNew.sysZoomFactor;
		Response response = { .data = (void *)*(uint32_t *)&sysZoomFactor, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_AVASPECT: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.avAspect);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_AVASPECT: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.avAspect);
		break;
	}
	case HSVC_PROPERTY_MSG_RESET_SYSTEM_SCALE: {
		g_prop->displayPropNew.sysDisAspect = DIS_TV_AUTO;
		g_prop->displayPropNew.sysZoomFactor = 1.0f;
		notify.msgType = msg->msgId;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_TOP: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.keystoneTopWidth);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_TOP: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.keystoneTopWidth);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_BOTTOM: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.keystoneBottomWidth);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_BOTTOM: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.keystoneBottomWidth);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_4P: {
		if (!msg->data) {
			printf("[Property] SET_KEYSTONE_4P: data is NULL\n");
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		HsvcKeystone4pProp *prop4p = (HsvcKeystone4pProp*)msg->data;
		memcpy(&g_prop->displayPropNew.keystone4p, msg->data, sizeof(HsvcKeystone4pProp));
		notify.msgType = msg->msgId;
		notify.keystone4p = g_prop->displayPropNew.keystone4p;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_4P_DRIVER: {
		if (!msg->data) {
			printf("[Property] SET_KEYSTONE_4P_DRIVER: data is NULL\n");
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_prop->displayPropNew.keystone4pDriver, msg->data, sizeof(HsvcKeystone4pDriverProp));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_4P: {
		HsvcKeystone4pProp *prop4p = malloc(sizeof(HsvcKeystone4pProp));
		if (!prop4p) {
			prop4p = (void *)(-ENOMEM);
			printf("[Property] GET_KEYSTONE_4P: malloc failed\n");
		} else {
			memcpy(prop4p, &g_prop->displayPropNew.keystone4p, sizeof(HsvcKeystone4pProp));
		}
		Response response = { .data = (void *)prop4p, .len = sizeof(HsvcKeystone4pProp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_4P_DRIVER: {
		HsvcKeystone4pDriverProp *driverProp = malloc(sizeof(HsvcKeystone4pDriverProp));
		if (!driverProp) {
			driverProp = (void *)(-ENOMEM);
			printf("[Property] GET_KEYSTONE_4P_DRIVER: malloc failed\n");
		} else {
			memcpy(driverProp, &g_prop->displayPropNew.keystone4pDriver, sizeof(HsvcKeystone4pDriverProp));
		}
		Response response = { .data = (void *)driverProp, .len = sizeof(HsvcKeystone4pDriverProp) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_TV_MODE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.tvMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_TV_MODE: {
		g_prop->displayPropNew.tvMode = (unsigned char)msg->data;
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_PQ_ONOFF: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.factoryParam.pqOnOff);
		printf("g_prop->displayPropNew.factoryParam.pqOnOff:%d\n", g_prop->displayPropNew.factoryParam.pqOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_PQ_ONOFF: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.pqOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_DYN_CONTRAST_ONOFF: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.factoryParam.dynContrastOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_DYN_CONTRAST_ONOFF: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.dynContrastOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_MODE: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].mode = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_MODE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].mode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_CONTRAST: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].contrast = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_CONTRAST: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].contrast);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_BRIGHTNESS: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].brightness = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_BRIGHTNESS: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].brightness);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_SHARPNESS: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].sharpness = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_SHARPNESS: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].sharpness);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_COLOR: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].color = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_COLOR: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].color);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_HUE: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		notify.msgType = msg->msgId;
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].hue = notify.factoryVideoParma.value;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_HUE: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].hue);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_COLOR_TEMP: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&notify.factoryVideoParma, msg->data, sizeof(HsvcPropertyDisFactoryParam));
		g_prop->displayPropNew.factoryParam.videoSet[notify.factoryVideoParma.channel].colortemp = notify.factoryVideoParma.value;
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_COLOR_TEMP: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.videoSet[(unsigned int)msg->data].colortemp);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_AEF: {
		PROP_SET_VAR_PUBLISH(g_prop->displayPropNew.factoryParam.cvbsAef);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_AEF: {
		PROP_GET_VAR_RESPONSE(g_prop->displayPropNew.factoryParam.cvbsAef);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_CONFIG: {
		//Set multi display config

		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		HsvcMultiDisCfg *disCfg = &g_prop->displayPropNew.multiDisCfg;
		memcpy(disCfg, msg->data, sizeof(HsvcMultiDisCfg));

		hsvc_log(HSVC_LL_NOTICE, "Set multi dis mode:%s, effect:%s",
			disCfg->disMode == HSVC_MULTIDIS_OFF ? "off" :
			disCfg->disMode == HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT ? "dual dec dual output" :
			disCfg->disMode == HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT ? "single dec dual output" :
			"dual dec single output",
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_ALL ? "all" :
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_PRIMARY ? "primary" :
			"second"
			);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG: {
		//Get multi display config

		int resLen = sizeof(HsvcMultiDisCfg);
		HsvcMultiDisCfg *disCfg = (HsvcMultiDisCfg*)malloc(resLen);
		memcpy(disCfg, &g_prop->displayPropNew.multiDisCfg, resLen);

		hsvc_log(HSVC_LL_NOTICE, "Get multi dis mode:%s, effect:%s",
			disCfg->disMode == HSVC_MULTIDIS_OFF ? "off" :
			disCfg->disMode == HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT ? "dual dec dual output" :
			disCfg->disMode == HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT ? "single dec dual output" :
			"dual dec single output",
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_ALL ? "all" :
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_PRIMARY ? "primary" :
			"second"
			);

		Response response = { .data = (void *)disCfg,
			.len = resLen };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_SCREEN: {
		//Set multi display screen source: media player, hdmi in, etc

		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		HsvcMultiDisSrc multiDisSrc = *((HsvcMultiDisSrc*)msg->data);
		MultiDisSrcToMultiScreenCfg(&multiDisSrc, &g_prop->displayPropNew.multiScreenCfg);

		hsvc_log(HSVC_LL_NOTICE, "Set multi dis Screen:%d, type:%s, layer:%s",
			multiDisSrc.multiSrc,
			multiDisSrc.disType == HSVC_DIS_TYPE_HD ? "HD" : "UHD",
			multiDisSrc.disLayer == HSVC_DIS_LAYER_MAIN ? "Main" : "Aux"
			);
		/*
		notify.msgType = msg->msgId;
		notify.disInfo.disCfg = g_prop->displayPropNew.multiDisCfg;
		notify.disInfo.disSrc = multiDisSrc;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		*/
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_SCREEN: {
		//Get multi display screen source: media player, hdmi in, etc

		HsvcPropertyMultiDisSrc multiSrc = (HsvcPropertyMultiDisSrc)msg->data;

		int resLen = sizeof(HsvcMultiDisSrc);
		HsvcMultiDisSrc *multiDisSrc = (HsvcMultiDisSrc*)malloc(resLen);
		multiDisSrc->multiSrc = multiSrc;

		MultiScreenCfgToMultiDisSrc(&g_prop->displayPropNew.multiScreenCfg, multiDisSrc);

		hsvc_log(HSVC_LL_NOTICE, "Get multi dis Screen:%d, type:%s, layer:%s",
			multiDisSrc->multiSrc,
			multiDisSrc->disType == HSVC_DIS_TYPE_HD ? "HD" : "UHD",
			multiDisSrc->disLayer == HSVC_DIS_LAYER_MAIN ? "Main" : "Aux"
			);

		Response response = {
			.data = (void *)multiDisSrc,
			.len = resLen };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_INFOR: {
		//Get multi display config and multi display screen source: media player, hdmi in, etc

		int resLen = sizeof(HsvcMultiDisInfo);
		HsvcMultiDisInfo *disInfo = (HsvcMultiDisInfo*)malloc(resLen);

		//Get multi display config
		memcpy(&disInfo->disCfg, &g_prop->displayPropNew.multiDisCfg, sizeof(HsvcMultiDisCfg));

		//Get mmulti display screen source: media player, hdmi in, etc
		disInfo->disSrc.multiSrc = (HsvcPropertyMultiDisSrc)msg->data;
		MultiScreenCfgToMultiDisSrc(&g_prop->displayPropNew.multiScreenCfg, &disInfo->disSrc);

		hsvc_log(HSVC_LL_NOTICE, "Get multi display infor: \n"
			"  mode:%s, effect:%s, source:%d, type:%s, layer:%s",
			disInfo->disCfg.disMode == HSVC_MULTIDIS_OFF ? "off" :
			disInfo->disCfg.disMode == HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT ? "dual dec dual output" :
			disInfo->disCfg.disMode == HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT ? "single dec dual output" :
			"dual dec single output",
			disInfo->disCfg.disRotateEffect == HSVC_DIS_ROTATE_EFFECT_ALL ? "all" :
			disInfo->disCfg.disRotateEffect == HSVC_DIS_ROTATE_EFFECT_PRIMARY ? "primary" :
			"second",
			disInfo->disSrc.multiSrc,
			disInfo->disSrc.disType == HSVC_DIS_TYPE_HD ? "HD" : "UHD",
			disInfo->disSrc.disLayer == HSVC_DIS_LAYER_MAIN ? "Main" : "Aux"
			);

		Response response = {
			.data = (void *)disInfo,
			.len = resLen };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default: {
		handled = FALSE;
		break;
	}
	}

	return handled;
}

//TRUE: has handled the message; FALSE: do not handle the memssage
static BOOL AudioPropMessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	BOOL handled = TRUE;

	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DEVICE: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.outputDevice);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.outputDevice);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_DIGITAL_OUTPUT_FORMAT: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.digitalOutputFormat);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.digitalOutputFormat);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME:
	case HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.volume);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.volume);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DUPLICATE_MODE: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.outputDuplicateMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DUPLICATE_MODE: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.outputDuplicateMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_ONOFF: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.lrBalanceOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_ONOFF: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.lrBalanceOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_PARAM: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.lrBalanceParam);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_PARAM: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.lrBalanceParam);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_ONOFF: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.eqOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_ONOFF: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.eqOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_MODE: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.eqMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_MODE: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.eqMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_prop->audioPropNew.eqParam, msg->data, sizeof(HsvcPropertyEqParam));
		notify.msgType = msg->msgId;
		notify.eqParam = g_prop->audioPropNew.eqParam;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_PARAM: {
		HsvcPropertyEqParam *eqParam = malloc(sizeof(*eqParam));
		if (!eqParam)
			eqParam = (void *)(-ENOMEM);
		else
			memcpy(eqParam, &g_prop->audioPropNew.eqParam, sizeof(HsvcPropertyEqParam));
		Response response = { .data = (void *)eqParam, .len = sizeof(*eqParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_DEFAULT_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_propDef->audioProp.eqParam, msg->data, sizeof(HsvcPropertyEqParam));
		int rc = hudi_persistentmem_kv_put(g_prop->hudiHandle, PROP_AUDIO_EQ_DEFAULT_PARAM,
			PropNameLen(PROP_AUDIO_EQ_DEFAULT_PARAM), &g_propDef->audioProp.eqParam,
			sizeof(g_propDef->audioProp.eqParam));
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_DEFAULT_PARAM: {
		HsvcPropertyEqParam *eqParam = malloc(sizeof(*eqParam));
		if (!eqParam)
			eqParam = (void *)(-ENOMEM);
		else
			memcpy(eqParam, &g_propDef->audioProp.eqParam, sizeof(HsvcPropertyEqParam));
		Response response = { .data = (void *)eqParam, .len = sizeof(*eqParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_ONOFF: {
		PROP_SET_VAR_PUBLISH(g_prop->audioPropNew.twoToneOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_ONOFF: {
		PROP_GET_VAR_RESPONSE(g_prop->audioPropNew.twoToneOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_prop->audioPropNew.twoToneParam, msg->data, sizeof(HsvcPropertyTwoToneParam));
		notify.msgType = msg->msgId;
		notify.twoToneParam = g_prop->audioPropNew.twoToneParam;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_PARAM: {
		HsvcPropertyTwoToneParam *twoToneParam = malloc(sizeof(*twoToneParam));
		if (!twoToneParam)
			twoToneParam = (void *)(-ENOMEM);
		else
			memcpy(twoToneParam, &g_prop->audioPropNew.twoToneParam, sizeof(HsvcPropertyTwoToneParam));
		Response response = { .data = (void *)twoToneParam, .len = sizeof(*twoToneParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default: {
		handled = FALSE;
		break;
	}
	}

	return handled;
}

//TRUE: has handled the message; FALSE: do not handle the memssage
static BOOL CastPropMessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	CastProperty *propNew = &g_prop->castPropNew;
	BOOL handled = TRUE;

	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_SET_CAST_AIRCAST_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->aircastMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->aircastMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_MIRROR_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->mirrorMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->mirrorMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE: {
		PROP_SET_VAR_PUBLISH(propNew->mirrorRotate);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE: {
		PROP_GET_VAR_RESPONSE(propNew->mirrorRotate);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE: {
		PROP_SET_VAR_PUBLISH(propNew->mirrorAutoRotate);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE: {
		PROP_GET_VAR_RESPONSE(propNew->mirrorAutoRotate);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN: {
		PROP_SET_VAR_PUBLISH(propNew->mirrorFullScreen);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN: {
		PROP_GET_VAR_RESPONSE(propNew->mirrorFullScreen);
		break;
	}
	// case HSVC_PROPERTY_MSG_SET_AIRP2P_PIN: {
	// 	PROP_SET_VAR_PUBLISH(propNew->pin);
	// 	break;
	// }
	case HSVC_PROPERTY_MSG_GET_AIRP2P_PIN: {
		PROP_GET_VAR_RESPONSE(propNew->pin);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AIRP2P_CHANNEL: {
		PROP_SET_VAR_PUBLISH(propNew->channel);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL: {
		PROP_GET_VAR_RESPONSE(propNew->channel);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_AIRP2P_SWITCH_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->airP2pSwitchMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_AIRP2P_SWITCH_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->airP2pSwitchMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_BROWSER_LANGUAGE: {
		PROP_SET_VAR_PUBLISH(propNew->browserLang);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_BROWSER_LANGUAGE: {
		PROP_GET_VAR_RESPONSE(propNew->browserLang);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_HID_CTRL_DEVICE: {
		PROP_SET_VAR_PUBLISH(propNew->ctrlDevice);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE: {
		PROP_GET_VAR_RESPONSE(propNew->ctrlDevice);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAST_HID_CTRL_CHANNEL: {
		PROP_SET_VAR_PUBLISH(propNew->ctrlChannel);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL: {
		PROP_GET_VAR_RESPONSE(propNew->ctrlChannel);
		break;
	}

	default:
		handled = FALSE;
		break;
	}

	return handled;
}

//TRUE: has handled the message; FALSE: do not handle the memssage
static BOOL CarPropMessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	CarProperty *propNew = &g_prop->carPropNew;
	BOOL handled = TRUE;

	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_SET_CAR_CUR_BG_LOGO_ID: {
		PROP_SET_VAR_PUBLISH(propNew->curBgLogoId);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_CUR_BG_LOGO_ID: {
		PROP_GET_VAR_RESPONSE(propNew->curBgLogoId);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_REVERSE_CAR_TRACK_LINE_ONOFF: {
		PROP_SET_VAR_PUBLISH(propNew->reverseCarTrackLineOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_REVERSE_CAR_TRACK_LINE_ONOFF: {
		PROP_GET_VAR_RESPONSE(propNew->reverseCarTrackLineOnOff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_SUSPENSION_ONOFF: {
		PROP_SET_VAR_PUBLISH(propNew->suspensionOnoff);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_SUSPENSION_ONOFF: {
		PROP_GET_VAR_RESPONSE(propNew->suspensionOnoff);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_DRIVE_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->driveMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_DRIVE_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->driveMode);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_DEFAULT_PHONELINK_TYPE: {
		PROP_SET_VAR_PUBLISH(propNew->defaultPhonelinkType);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_DEFAULT_PHONELINK_TYPE: {
		PROP_GET_VAR_RESPONSE(propNew->defaultPhonelinkType);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_DEFAULT_AUDIO_OUTPUT: {
		PROP_SET_VAR_PUBLISH(propNew->defaultAudioOutput);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_DEFAULT_AUDIO_OUTPUT: {
		PROP_GET_VAR_RESPONSE(propNew->defaultAudioOutput);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_FMTX_FREQUENCY: {
		PROP_SET_VAR_PUBLISH(propNew->fmtxFrequency);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_FMTX_FREQUENCY: {
		PROP_GET_VAR_RESPONSE(propNew->fmtxFrequency);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_LAST_SCENE: {
		PROP_SET_VAR_PUBLISH(propNew->lastSceneId);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_LAST_SCENE: {
		PROP_GET_VAR_RESPONSE(propNew->lastSceneId);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_CAR_REVERSE_FLIP_MODE: {
		PROP_SET_VAR_PUBLISH(propNew->reverseFlipMode);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_CAR_REVERSE_FLIP_MODE: {
		PROP_GET_VAR_RESPONSE(propNew->reverseFlipMode);
		break;
	}
	default:
		handled = FALSE;
		break;
	}
	return handled;
}

static int PropertyGetDefBacklightLevel(uint8_t *brightnessLevel)
{
	int ret = -1;
	hudi_handle hdl = NULL;
	hudi_backlight_info_t bootDevInfo = {0};

	hudi_backlight_open(&hdl);
	if (!hdl) {
		printf ("open backlight failed\n");
		return ret;
	}

	if (hdl) {
		hudi_backlight_info_get(hdl, &bootDevInfo);
		*brightnessLevel = bootDevInfo.default_brightness_level;
		if (bootDevInfo.levels_count > 1)
			ret = 0;
		hudi_backlight_close(hdl);
	}

	return ret;
}

static void PropertyFactoryReset()
{
	//backup some system settings(bootloader also use)
	unsigned char filpModeBak = g_prop->systemPropNew.flipMode;
	unsigned char tvTypeBak = g_prop->systemPropNew.tvType;
	unsigned char touchUserCalibDoneBak = g_prop->systemPropNew.touchUserCalibDone;
	int touchXMinRawBak = g_prop->systemPropNew.touchXMinRaw;
	int touchXMaxRawBak = g_prop->systemPropNew.touchXMaxRaw;
	int touchYMinRawBak = g_prop->systemPropNew.touchYMinRaw;
	int touchYMaxRawBak = g_prop->systemPropNew.touchYMaxRaw;

	//reset application service settings
	g_prop->audioPropNew = g_propDef->audioProp;
	g_prop->displayPropNew = g_propDef->displayProp;
	g_prop->systemPropNew = g_propDef->systemProp;
	g_prop->netPropNew = g_propDef->netProp;
	g_prop->castPropNew = g_propDef->castProp;
	g_prop->btPropNew = g_propDef->btProp;
	g_prop->appPropNew = g_propDef->appProp;
	g_prop->carPropNew = g_propDef->carProp;
	g_prop->mediaMemoryPropNew = g_propDef->mediaMemoryProp;

	//g_prop->systemPropNew.flipMode = filpModeBak;

	//not reset these system settings(bootloader also use)
	g_prop->systemPropNew.tvType = tvTypeBak;
	g_prop->systemPropNew.touchUserCalibDone = touchUserCalibDoneBak;
	g_prop->systemPropNew.touchXMinRaw = touchXMinRawBak;
	g_prop->systemPropNew.touchXMaxRaw = touchXMaxRawBak;
	g_prop->systemPropNew.touchYMinRaw = touchYMinRawBak;
	g_prop->systemPropNew.touchYMaxRaw = touchYMaxRawBak;
	uint8_t bright_level = 0;
	if (PropertyGetDefBacklightLevel(&bright_level))
		bright_level = 100;
	g_prop->systemPropNew.lcdPwmBacklight = bright_level;
	g_prop->systemPropNew.lcdVcom = 0;
	SaveProperty();
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	HsvcPropertyNotifyTopic notify;
	if (SystemPropMessageHandle(service, msg))
		return TRUE;

	if (DisplayPropMessageHandle(service, msg)) {
		return TRUE;
	}

	if (AudioPropMessageHandle(service, msg))
		return TRUE;

	if (CastPropMessageHandle(service, msg))
		return TRUE;

	if (CarPropMessageHandle(service, msg))
		return TRUE;

	switch (msg->msgId) {
	case HSVC_PROPERTY_MSG_PUT: {
		int ret = PropertyPut((HsvcPropertyPutReq *)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET: {
		HsvcPropertyGetResp *resp = PropertyGet((HsvcPropertyGetReq *)msg->data);
		if (resp == NULL)
			break;
		Response response = { .data = (void *)resp, .len = sizeof(HsvcPropertyGetResp) + resp->valueLen };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SAVE: {
		SaveProperty();
		break;
	}
	case HSVC_PROPERTY_MSG_FACTORY_RESET: {
		PropertyFactoryReset();
		Response response = { .data = (void *)0, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_GET_WIFI_PARAM: {
		HsvcPropertyWifiParam *wifiParam = malloc(sizeof(*wifiParam));
		if (!wifiParam)
			wifiParam= (void *)(-ENOMEM);
		else
			memcpy(wifiParam, &g_prop->netPropNew.wifiParam, sizeof(*wifiParam));
		Response response = { .data = (void *)wifiParam, .len = sizeof(*wifiParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_WIFI_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_prop->netPropNew.wifiParam, msg->data, sizeof(HsvcPropertyWifiParam));
		notify.msgType = msg->msgId;
		notify.wifiParam = g_prop->netPropNew.wifiParam;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_WIFI_ONOFF: {
		unsigned int wifiOnOff = g_prop->netPropNew.wifiOnOff;
		Response response = { .data = (void *)wifiOnOff, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_WIFI_ONOFF: {
		g_prop->netPropNew.wifiOnOff = (unsigned int)msg->data;
		notify.msgType = msg->msgId;
		notify.value = (unsigned int)msg->data;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_BT_PARAM: {
		HsvcPropertyBtParam *btParam = malloc(sizeof(*btParam));
		if (!btParam)
			btParam= (void *)(-ENOMEM);
		else
			memcpy(btParam, &g_prop->btPropNew.btParam, sizeof(*btParam));
		Response response = { .data = (void *)btParam, .len = sizeof(*btParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_BT_PARAM: {
		if (!msg->data) {
			Response response = { .data = (void *)(-EINVAL), .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}
		memcpy(&g_prop->btPropNew.btParam, msg->data, sizeof(HsvcPropertyBtParam));
		break;
	}
	case HSVC_PROPERTY_MSG_GET_BT_ONOFF: {
		unsigned int btOnOff = g_prop->btPropNew.btOnOff;
		Response response = { .data = (void *)btOnOff, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_BT_ONOFF: {
		g_prop->btPropNew.btOnOff = (unsigned int)msg->data;
		break;
	}
	case HSVC_PROPERTY_MSG_GET_BT_VIDEO_DELAY: {
		unsigned int DelayMs = g_prop->btPropNew.videoDelay;
		Response response = { .data = (void *)DelayMs, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_BT_VIDEO_DELAY: {
		g_prop->btPropNew.videoDelay = (unsigned int)msg->data;
		notify.msgType = msg->msgId;
		notify.value = (unsigned int)msg->data;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_SET_APP_SCREEN_ID: {
		g_prop->appPropNew.screenId = (int)msg->data;
		break;
	}
	case HSVC_PROPERTY_MSG_GET_APP_SCREEN_ID: {
		int screenId = g_prop->appPropNew.screenId;
		Response response = { .data = (void *)screenId, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_APP_HDMI_PORT: {
		g_prop->appPropNew.hdmiRxPort = (int)msg->data;
		break;
	}
	case HSVC_PROPERTY_MSG_GET_APP_HDMI_PORT: {
		int port = g_prop->appPropNew.hdmiRxPort;
		Response response = { .data = (void *)port, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default: {
		Response response = { .data = (void *)-1, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	}

	return TRUE;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_PROPERTY_SERVICE;
}

static void SetDefaultAudioProperty(void)
{
	AudioProperty *prop = &g_prop->audioProp;
	AudioProperty *propNew = &g_prop->audioPropNew;
	prop->outputDevice = HSVC_PROPERTY_AUDIO_OUTPUT_DEVICE_I2S;
	prop->digitalOutputFormat = HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_RAW;
	prop->volume = 50;
	prop->outputDuplicateMode = HSVC_PROPERTY_AUDIO_OUTPUT_DUPLICATE_STEREO;
	int eqGains[HSVC_PROPERTY_AUDIO_MAX_EQ_MODE][HSVC_PROPERTY_AUDIO_MAX_EQ_BAND] = {
		{24, 0, 0, 0, 0, 0, 0, 0, 0, 24},//normal
		{40, 36, 32, 24, 8, -8, 8, 24, 32, 40},//rock
		{-8, 0, 16, 24, 32, 40, 24, 8, 0, -16},//pop
		{32, 24, 16, 8, 0, -16, 0, 16, 32, 42},//jazz
		{40, 32, 24, 8, -16, 8, 24, 32, 32, 40},//classic
		{0, -16, -12, -8, 8, 32, 28, 24, 20, 16},//vocal
		{0, 0, 0, 0, 0, 0, 0, 0, 0, 0}//custom
	};
	int eqCutoff[HSVC_PROPERTY_AUDIO_MAX_EQ_BAND] = {32,64,128,250,500,1000,2000,4000,8000,16000};
	for (int i = 0; i < HSVC_PROPERTY_AUDIO_MAX_EQ_MODE; i++) {
		for (int j = 0; j < HSVC_PROPERTY_AUDIO_MAX_EQ_BAND; j++) {
			prop->eqParam.bandInfo[i][j].gain = eqGains[i][j];
			prop->eqParam.bandInfo[i][j].cutoff = eqCutoff[j];
		}
	}
	*propNew = *prop;
	g_propDef->audioProp = *prop;
}

static void SetDefMultiDisConfig(DisplayProperty *prop)
{
	uint32_t disMode = 0;
	uint32_t disRotateEffect = 0;
	uint32_t screen = 0;
	uint32_t layer = 0;

#ifdef __HCRTOS__
	int np = fdt_node_probe_by_path("/hcrtos/multi_dis");

	if (np >= 0) {
		fdt_get_property_u_32_index(np, "dis_mode", 0, &disMode);
		fdt_get_property_u_32_index(np, "dis_effect", 0, &disRotateEffect);
		fdt_get_property_u_32_index(np, "dis_screen", 0, &screen);
		fdt_get_property_u_32_index(np, "dis_layer", 0, &layer);
	} else {
		return;
	}
#else
	char status[16] = {0};

	GetDtsString("/proc/device-tree/hcrtos/multi_dis/status", status, sizeof(status));
	if (!strcmp(status, "okay")) {
		disMode = (uint32_t)GetDtsInt32("/proc/device-tree/hcrtos/multi_dis/dis_mode");
		disRotateEffect = (uint32_t)GetDtsInt32("/proc/device-tree/hcrtos/multi_dis/dis_effect");
		screen = (uint32_t)GetDtsInt32("/proc/device-tree/hcrtos/multi_dis/dis_screen");
		layer = (uint32_t)GetDtsInt32("/proc/device-tree/hcrtos/multi_dis/dis_layer");
	} else {
		return;
	}
#endif

	prop->multiDisCfg.disMode = (HsvcMultiDisMode)disMode;
	prop->multiDisCfg.disRotateEffect = (HsvcRotateEffect)disRotateEffect;
	prop->multiScreenCfg.screen = screen;
	prop->multiScreenCfg.layer = layer;
}

static void SetDefaultDisplayProperty(void)
{
	DisplayProperty *prop = &g_prop->displayProp;
	DisplayProperty *propNew = &g_prop->displayPropNew;
	int sharpness = 5; //5 means no sharpness for H15/H16 serials
	if (HSVC_CHIP_ID_HC17XX == HsvcGetChipId())
		sharpness = 0; //0 means no sharpness for H17 serials

	prop->mode = 0;
	prop->contrast = 50;
	prop->brightness = 50;
	prop->sharpness = sharpness;
	prop->color = 50;
	prop->hue = 50;
	prop->colortemp = 1;
	prop->cvbsGain = 50;
	prop->disType = DIS_TYPE_HD;
	prop->disLayer = DIS_LAYER_MAIN;
	prop->sysDisAspect = DIS_TV_AUTO;
	prop->tvMode = 0;
	prop->factoryParam.pqOnOff = 1;
	prop->factoryParam.dynContrastOnOff = 1;
	for (int i = 0; i < 3; i++) {
		prop->factoryParam.videoSet[i].mode = 0;
		prop->factoryParam.videoSet[i].contrast = 50;
		prop->factoryParam.videoSet[i].brightness = 50;
		prop->factoryParam.videoSet[i].sharpness = sharpness;
		prop->factoryParam.videoSet[i].color = 50;
		prop->factoryParam.videoSet[i].hue = 50;
		prop->factoryParam.videoSet[i].colortemp = 1;
		prop->factoryParam.videoSet[i].noiseRedu = 0;
	}
	prop->factoryParam.cvbsAef = 128;
	dis_area_t screenInfo;

	hudi_handle handle;
	hudi_display_open(&handle);
	hudi_display_screen_info_get(handle, prop->disType, &screenInfo);
	hudi_display_close(handle);
	prop->keystoneTopWidth = prop->keystoneBottomWidth = screenInfo.w;
	prop->sysZoomFactor = 1.0f;
	prop->avAspect = DIS_TV_AUTO;

	//Get Multi dis setting from DTS
	SetDefMultiDisConfig(prop);

	*propNew = *prop;
	g_propDef->displayProp = *prop;
}

static void SetDefaultSystemProperty(void)
{
	SystemProperty *prop = &g_prop->systemProp;
	SystemProperty *propNew = &g_prop->systemPropNew;
	prop->lcdPwmBacklight = 100;
	prop->lcdVcom = 0;
	prop->language = 1;//0: english; 1: chinese
	prop->timeformat = 0;
	snprintf(prop->timedata, sizeof(prop->timedata), "%s", "27-04-2026:12:00");
	snprintf(prop->reversingTrack, sizeof(prop->reversingTrack), "%s", "320,180,704,180,200,320,824,320");

	prop->flipMode = 0;
	prop->uiLayout = HSVC_PROPERTY_UI_LAYOUT_LANDSCAPE; // Default to landscape
	prop->timeAutoSleep = 0;
	prop->timeMenuShow = 0;
	prop->scaleParam.dis_x = 0;
	prop->scaleParam.dis_y = 0;
	prop->scaleParam.dis_w = HSVC_PROPERTY_DISPLAY_WIDTH;
	prop->scaleParam.dis_h = HSVC_PROPERTY_DISPLAY_HEIGHT;
	prop->scaleParam.aspectMode = DIS_TV_AUTO;
	prop->scaleParam.zoomCount = 0;
	prop->devName[0] = '\0';
	prop->airP2pEn = 1;
	prop->touchXMinRaw = TOUCH_DEFAULT_X_MIN_RAW;
	prop->touchXMaxRaw = TOUCH_DEFAULT_X_MAX_RAW;
	prop->touchYMinRaw = TOUCH_DEFAULT_Y_MIN_RAW;
	prop->touchYMaxRaw = TOUCH_DEFAULT_Y_MAX_RAW;
	prop->touchUserCalibDone = 0;
	*propNew = *prop;
	g_propDef->systemProp = *prop;
}

static void SetDefaultNetProperty(void)
{
	/* nothing to do, just keep zeros at the moment */
	NetProperty *prop = &g_prop->netProp;
	NetProperty *propNew = &g_prop->netPropNew;
	prop->wifiParam.hostapInfo.wifiMode = CONFIG_HSVC_NETMGR_AP_MODE;
#ifdef BR2_PACKAGE_HSVC_NETMGR_AP_5G_CH
	prop->wifiParam.hostapInfo.channel5G = CONFIG_HSVC_NETMGR_AP_5G_CH;
#endif
#ifdef BR2_PACKAGE_HSVC_NETMGR_AP_24G_CH
	prop->wifiParam.hostapInfo.channel24G = CONFIG_HSVC_NETMGR_AP_24G_CH;
#endif
	*propNew = *prop;
	g_propDef->netProp = *prop;
}

static void SetDefaultCastProperty(void)
{
	CastProperty *prop = &g_prop->castProp;
	CastProperty *propNew = &g_prop->castPropNew;
	prop->aircastMode = HSVC_PROPERTY_CAST_AIRCAST_AUTO;
	prop->mirrorMode = HSVC_PROPERTY_CAST_MIRROR_QUICK;
	prop->mirrorRotate = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;
	prop->browserLang = HSVC_PROPERTY_CAST_BROWSERLANG_CHN;
	prop->ctrlDevice = HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP;
	prop->ctrlChannel = HSVC_PROPERTY_CAST_HID_CTRL_CH_AUTO;
	prop->mirrorAutoRotate = true;
	prop->mirrorFullScreen = true;
	snprintf(prop->pin, sizeof(prop->pin), CONFIG_HSVC_CAST_AIRP2P_PIN);
	prop->channel = CONFIG_HSVC_CAST_AIRP2P_CH;
	prop->airP2pSwitchMode = HSVC_PROPERTY_CAST_AIRP2P_SWITCH_MODE_MANUAL;
	*propNew = *prop;
	g_propDef->castProp = *prop;
}

static void SetDefaultBtProperty(void)
{
	BtProperty *prop = &g_prop->btProp;
	BtProperty *propNew = &g_prop->btPropNew;
	prop->videoDelay = 500;
	*propNew = *prop;
	g_propDef->btProp = *prop;
}

static void SetDefaultAppProperty(void)
{
	AppProperty *prop = &g_prop->appProp;
	AppProperty *propNew = &g_prop->appPropNew;
	prop->screenId = 2;  //main:2, mp:4, avin:11, hdin:12
	*propNew = *prop;
	g_propDef->appProp = *prop;
}

static void setDefaultCarProperty(void)
{
	CarProperty *prop = &g_prop->carProp;
	CarProperty *propNew = &g_prop->carPropNew;
	prop->curBgLogoId = 0;
	prop->reverseCarTrackLineOnOff = 1;
	prop->suspensionOnoff = 1;
	prop->driveMode = HSVC_PROPERTY_CAR_DRIVE_MODE_LEFT;
	prop->defaultPhonelinkType = HSVC_PROPERTY_CAR_DEFAULT_PHONELINK_TYPE_CARPLAY;
	prop->defaultAudioOutput = HSVC_PROPERTY_CAR_DEFAULT_AUDIO_OUTPUT_LOCAL_HORN;
	prop->fmtxFrequency = 875;
	prop->lastSceneId = 0;
	prop->reverseFlipMode = 0;
	*propNew = *prop;
	g_propDef->carProp = *prop;
}

static void SetDefaultMediaMemoryProperty(void)
{
	MediaMemoryProperty *prop = &g_prop->mediaMemoryProp;
	MediaMemoryProperty *propNew = &g_prop->mediaMemoryPropNew;
	memset(prop, 0, sizeof(*prop));
	*propNew = *prop;
	g_propDef->mediaMemoryProp = *prop;
}
static void SetDefaultProperty(void)
{
	SetDefaultAudioProperty();
	SetDefaultDisplayProperty();
	SetDefaultSystemProperty();
	SetDefaultNetProperty();
	SetDefaultCastProperty();
	SetDefaultBtProperty();
	SetDefaultAppProperty();
	setDefaultCarProperty();
	SetDefaultMediaMemoryProperty();
}

static void GetAudioProperty(void)
{
	AudioProperty *prop = &g_prop->audioProp;
	AudioProperty *propNew = &g_prop->audioPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_AUDIO_OUTPUTDEVICE, outputDevice, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_DIGITALFORMAT, digitalOutputFormat, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_DUPLICATEMODE, outputDuplicateMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_LRBALANCE_ONOFF, lrBalanceOnOff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_LRBALANCE_PARAM, lrBalanceParam, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_EQ_ONOFF, eqOnOff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_EQ_MODE, eqMode, prop, propNew);
	LoadAudioEqDefaultParam();
	GET_PROPERTY_VALUE(h, PROP_AUDIO_EQ_PARAM, eqParam, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_TWOTONE_ONOFF, twoToneOnOff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AUDIO_TWOTONE_PARAM, twoToneParam, prop, propNew);

	unsigned char volume;
	uint16_t valueLen = sizeof(volume);
	int rc = hudi_persistentmem_kv_get(h, PROP_AUDIO_VOLUME, PropNameLen(PROP_AUDIO_VOLUME), &volume, &valueLen);
	if (rc) {
		volume = prop->volume;
		hudi_persistentmem_kv_put(h, PROP_AUDIO_VOLUME, PropNameLen(PROP_AUDIO_VOLUME), &volume, sizeof(volume));
	} else {
		if (volume > 100) {
			volume = 100;
			hudi_persistentmem_kv_put(h, PROP_AUDIO_VOLUME, PropNameLen(PROP_AUDIO_VOLUME), &volume, sizeof(volume));
		}
		prop->volume = propNew->volume = volume;
	}
}

#define GET_PROPERTY_FACTORY_VALUE(keyHandle, keyStr, keyNode, propOri, propNew, idx) do {			\
	int rc;																							\
	uint16_t valueLen;																				\
	HsvcPropertyFactoryVideoParam picParam;														\
	valueLen = sizeof(picParam);																	\
	rc = hudi_persistentmem_kv_get(keyHandle, keyStr, PropNameLen(keyStr), &picParam, &valueLen);	\
	if (rc) {																						\
		/* No need to save the default wifi params */												\
	} else {																						\
		propOri->keyNode = propNew->keyNode = picParam;												\
	}																							    \
} while (0)

static void GetDisplayProperty(void)
{
	DisplayProperty *prop = &g_prop->displayProp;
	DisplayProperty *propNew = &g_prop->displayPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_DISPLAY_MODE, mode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_CONTRAST, contrast, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_BRIGHTNESS, brightness, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_SHARPNESS, sharpness, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_COLOR, color, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_HUE, hue, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_COLOR_TEMP, colortemp, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_CVBS_GAIN, cvbsGain, prop, propNew);

	GET_PROPERTY_VALUE(h, PROP_DISPLAY_DISTYPE, disType, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_DISLAYER, disLayer, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_SYSDISASPECT, sysDisAspect, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_AVASPECT, avAspect, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_SYSZOOMFACTOR, sysZoomFactor, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_KEYSTONE_TOP_W, keystoneTopWidth, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_KEYSTONE_BOTTOM_W, keystoneBottomWidth, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_KEYSTONE_4P, keystone4p, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_KEYSTONE_4P_DRIVER, keystone4pDriver, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_TV_MODE, tvMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_FACTORY_PQ_ONOFF, factoryParam.pqOnOff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_FACTORY_DYN_CONTRAST_ONOFF, factoryParam.dynContrastOnOff, prop, propNew);
	GET_PROPERTY_FACTORY_VALUE(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_CVBS, factoryParam.videoSet[0], prop, propNew, 0);
	GET_PROPERTY_FACTORY_VALUE(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_HDMI, factoryParam.videoSet[1], prop, propNew, 1);
	GET_PROPERTY_FACTORY_VALUE(h, PROP_DISPLAY_FACTORY_PICTURE_PARAM_MP, factoryParam.videoSet[2], prop, propNew, 2);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_FACTORY_CVBS_AEF, factoryParam.cvbsAef, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_MULTI_DIS_CONFIG, multiDisCfg, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_DISPLAY_MULTI_DIS_SCREEN, multiScreenCfg, prop, propNew);
}

static void GetSystemProperty(void)
{
	SystemProperty *prop = &g_prop->systemProp;
	SystemProperty *propNew = &g_prop->systemPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_SYSTEM_LANGUAGE, language, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_TIMEFORMAT, timeformat, prop, propNew);

	GET_PROPERTY_VALUE(h, PROP_SYSTEM_FLIP_MODE, flipMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_UI_LAYOUT, uiLayout, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_TIME_AUTO_SLEEP, timeAutoSleep, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_TIME_MENU_SHOW, timeMenuShow, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_DIS_MODE, scaleParam.aspectMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_ZOOM_COUNT, scaleParam.aspectMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_X, scaleParam.dis_x, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_Y, scaleParam.dis_y, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_W, scaleParam.dis_w, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_SCALE_H, scaleParam.dis_h, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_LCD_PWM_BLIGHT, lcdPwmBacklight, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_LCD_VCOM, lcdVcom, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_TV_TYPE, tvType, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_SYSTEM_AIRP2P_EN, airP2pEn, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_TOUCH_X_MIN_RAW, touchXMinRaw, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_TOUCH_X_MAX_RAW, touchXMaxRaw, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_TOUCH_Y_MIN_RAW, touchYMinRaw, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_TOUCH_Y_MAX_RAW, touchYMaxRaw, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_TOUCH_USER_CALIB_DONE, touchUserCalibDone, prop, propNew);
	prop->touchUserCalibDone = propNew->touchUserCalibDone = prop->touchUserCalibDone ? 1 : 0;
	if (prop->touchXMinRaw == 0 && prop->touchXMaxRaw == 0 && 
	    prop->touchYMinRaw == 0 && prop->touchYMaxRaw == 0) {
		printf("[TOUCH_CALIB_DBG] All zeros -> use default values\n");
		prop->touchXMinRaw = propNew->touchXMinRaw = TOUCH_DEFAULT_X_MIN_RAW;
		prop->touchXMaxRaw = propNew->touchXMaxRaw = TOUCH_DEFAULT_X_MAX_RAW;
		prop->touchYMinRaw = propNew->touchYMinRaw = TOUCH_DEFAULT_Y_MIN_RAW;
		prop->touchYMaxRaw = propNew->touchYMaxRaw = TOUCH_DEFAULT_Y_MAX_RAW;
	}
	int x_range = prop->touchXMaxRaw - prop->touchXMinRaw;
	int y_range = prop->touchYMaxRaw - prop->touchYMinRaw;
	int calibration_valid = 1;
	if (prop->touchXMinRaw >= prop->touchXMaxRaw ||
	    prop->touchYMinRaw >= prop->touchYMaxRaw) {
		calibration_valid = 0;
		printf("[TOUCH_CALIB_DBG] Invalid: min >= max\n");
		hsvc_log(HSVC_LL_WARNING, "Touch calibration invalid: min >= max");
	}
	if (x_range < 50 || y_range < 50) {
		calibration_valid = 0;
	}
	if (prop->touchXMinRaw < -TOUCH_RAW_ABS_SANITY || prop->touchXMinRaw > TOUCH_RAW_ABS_SANITY ||
	    prop->touchXMaxRaw < -TOUCH_RAW_ABS_SANITY || prop->touchXMaxRaw > TOUCH_RAW_ABS_SANITY ||
	    prop->touchYMinRaw < -TOUCH_RAW_ABS_SANITY || prop->touchYMinRaw > TOUCH_RAW_ABS_SANITY ||
	    prop->touchYMaxRaw < -TOUCH_RAW_ABS_SANITY || prop->touchYMaxRaw > TOUCH_RAW_ABS_SANITY) {
		calibration_valid = 0;
	}
	if (!calibration_valid) {
		prop->touchXMinRaw = propNew->touchXMinRaw = TOUCH_DEFAULT_X_MIN_RAW;
		prop->touchXMaxRaw = propNew->touchXMaxRaw = TOUCH_DEFAULT_X_MAX_RAW;
		prop->touchYMinRaw = propNew->touchYMinRaw = TOUCH_DEFAULT_Y_MIN_RAW;
		prop->touchYMaxRaw = propNew->touchYMaxRaw = TOUCH_DEFAULT_Y_MAX_RAW;
		hudi_persistentmem_kv_put(h, PROP_TOUCH_X_MIN_RAW, PropNameLen(PROP_TOUCH_X_MIN_RAW),
			&propNew->touchXMinRaw, sizeof(propNew->touchXMinRaw));
		hudi_persistentmem_kv_put(h, PROP_TOUCH_X_MAX_RAW, PropNameLen(PROP_TOUCH_X_MAX_RAW),
					  &propNew->touchXMaxRaw, sizeof(propNew->touchXMaxRaw));
		hudi_persistentmem_kv_put(h, PROP_TOUCH_Y_MIN_RAW, PropNameLen(PROP_TOUCH_Y_MIN_RAW),
					  &propNew->touchYMinRaw, sizeof(propNew->touchYMinRaw));
		hudi_persistentmem_kv_put(h, PROP_TOUCH_Y_MAX_RAW, PropNameLen(PROP_TOUCH_Y_MAX_RAW),
					  &propNew->touchYMaxRaw, sizeof(propNew->touchYMaxRaw));
	}

	int valueLen = sizeof(g_product_id);
	hudi_persistentmem_kv_get(h, PROP_SYSTEM_PRODUCT_ID, PropNameLen(PROP_SYSTEM_PRODUCT_ID), g_product_id,
				  (uint16_t *)&valueLen);
	valueLen = sizeof(g_firmware_version);
	hudi_persistentmem_kv_get(h, PROP_SYSTEM_FIRMWARE_VER, PropNameLen(PROP_SYSTEM_FIRMWARE_VER),
				  &g_firmware_version, (uint16_t *)&valueLen);
	valueLen = sizeof(prop->devName);
	hudi_persistentmem_kv_get(h, PROP_SYSTEM_DEVNAME, PropNameLen(PROP_SYSTEM_DEVNAME), prop->devName,
				  (uint16_t *)&valueLen);
	memcpy(propNew->devName, prop->devName, sizeof(prop->devName));

	valueLen = sizeof(prop->timedata);
	hudi_persistentmem_kv_get(h, PROP_SYSTEM_TIMEDATA, PropNameLen(PROP_SYSTEM_TIMEDATA), prop->timedata,
				  (uint16_t *)&valueLen);
	memcpy(propNew->timedata, prop->timedata, sizeof(prop->timedata));

	valueLen = sizeof(prop->reversingTrack);
	hudi_persistentmem_kv_get(h, PROP_SYSTEM_REVERSING_TRACK, PropNameLen(PROP_SYSTEM_REVERSING_TRACK),
				  prop->reversingTrack, (uint16_t *)&valueLen);
	memcpy(propNew->reversingTrack, prop->reversingTrack, sizeof(prop->reversingTrack));

	printf("\nline:%d. ver: %s-%lu  time = %s Track = %s Vcom = %d\n", __LINE__,
	       g_product_id, g_firmware_version, prop->timedata, prop->reversingTrack, prop->lcdVcom);
}

static void GetNetProperty(void)
{
	int rc;
	uint16_t valueLen;
	NetProperty *prop = &g_prop->netProp;
	NetProperty *propNew = &g_prop->netPropNew;
	hudi_handle h = g_prop->hudiHandle;

	unsigned char wifiOnOff;
	valueLen = sizeof(wifiOnOff);
	rc = hudi_persistentmem_kv_get(h, PROP_NET_WIFI_ONOFF, PropNameLen(PROP_NET_WIFI_ONOFF), &wifiOnOff, &valueLen);
	if (rc) {
		/* No need to save the default wifi OnOff */
	} else {
		prop->wifiOnOff = propNew->wifiOnOff = wifiOnOff;
	}

	HsvcPropertyWifiParam wifiParam;
	valueLen = sizeof(wifiParam);
	rc = hudi_persistentmem_kv_get(h, PROP_NET_WIFI_PARAM, PropNameLen(PROP_NET_WIFI_PARAM), &wifiParam, &valueLen);
	if (rc) {
		/* No need to save the default wifi params */
	} else {
		prop->wifiParam = propNew->wifiParam = wifiParam;
	}
}

static void GetCastProperty(void)
{
	CastProperty *prop = &g_prop->castProp;
	CastProperty *propNew = &g_prop->castPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_CAST_AIRCAST_MODE, aircastMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_MIRROR_MODE, mirrorMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_MIRROR_ROTATE, mirrorRotate, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_MIRROR_AUTO_ROTATE, mirrorAutoRotate, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_MIRROR_FULL_SCREEN, mirrorFullScreen, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_BROWSER_LANGUAGE, browserLang, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AIRP2P_CHANNEL, channel, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_AIRP2P_SWITCH_MODE, airP2pSwitchMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_HID_CTRL_DEVICE, ctrlDevice, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAST_HID_CTRL_CHANNEL, ctrlChannel, prop, propNew);
}

static void GetBtProperty(void)
{
	int rc;
	uint16_t valueLen;
	BtProperty *prop = &g_prop->btProp;
	BtProperty *propNew = &g_prop->btPropNew;
	hudi_handle h = g_prop->hudiHandle;

	unsigned char btOnOff;
	valueLen = sizeof(btOnOff);
	rc = hudi_persistentmem_kv_get(h, PROP_BT_ONOFF, PropNameLen(PROP_BT_ONOFF), &btOnOff, &valueLen);
	if (rc) {
		/* No need to save the default bt OnOff */
	} else {
		prop->btOnOff = propNew->btOnOff = btOnOff;
	}

	HsvcPropertyBtParam btParam;
	valueLen = sizeof(btParam);
	rc = hudi_persistentmem_kv_get(h, PROP_BT_PARAM, PropNameLen(PROP_BT_PARAM), &btParam, &valueLen);
	if (rc) {
		/* No need to save the default bt params */
	} else {
		prop->btParam = propNew->btParam = btParam;
	}
	GET_PROPERTY_VALUE(h, PROP_BT_VIDEO_DELAY, videoDelay, prop, propNew);
}

static void GetAppProperty(void)
{
	AppProperty *prop = &g_prop->appProp;
	AppProperty *propNew = &g_prop->appPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_APP_SCREEN_ID, screenId, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_APP_HDMI_RX_PORT, hdmiRxPort, prop, propNew);
}

static void GetWheelKeyMapProperty(CarProperty *prop, CarProperty *propNew)
{
	hudi_handle h = g_prop->hudiHandle;
	uint16_t valueLen = sizeof(prop->wheelKeyMap);
	int rc;
	memset(prop->wheelKeyMap, 0, sizeof(prop->wheelKeyMap));
	rc = hudi_persistentmem_kv_get(h, PROP_WHEEL_KEY_MAP, PropNameLen(PROP_WHEEL_KEY_MAP),
		prop->wheelKeyMap, &valueLen);
	if (rc || valueLen == 0)
		goto out;

	if (valueLen < sizeof(prop->wheelKeyMap[0]) * HSVC_WHEEL_KEY_MAP_MAX) {
		uint16_t legacy[HSVC_WHEEL_KEY_MAP_MAX];
		size_t i, n;
		memset(legacy, 0, sizeof(legacy));
		valueLen = sizeof(legacy);
		rc = hudi_persistentmem_kv_get(h, PROP_WHEEL_KEY_MAP, PropNameLen(PROP_WHEEL_KEY_MAP),
			legacy, &valueLen);
		if (rc || valueLen == 0) {
			memset(prop->wheelKeyMap, 0, sizeof(prop->wheelKeyMap));
			goto out;
		}
		memset(prop->wheelKeyMap, 0, sizeof(prop->wheelKeyMap));
		n = valueLen / sizeof(uint16_t);
		if (n > HSVC_WHEEL_KEY_MAP_MAX)
			n = HSVC_WHEEL_KEY_MAP_MAX;
		for (i = 0; i < n; i++)
			prop->wheelKeyMap[i].mv_center = legacy[i];
	}
out:
	memcpy(propNew->wheelKeyMap, prop->wheelKeyMap, sizeof(prop->wheelKeyMap));

}
static void GetCarProperty(void)
{
	CarProperty *prop = &g_prop->carProp;
	CarProperty *propNew = &g_prop->carPropNew;
	hudi_handle h = g_prop->hudiHandle;

	GET_PROPERTY_VALUE(h, PROP_CAR_CUR_BG_LOGO_ID, curBgLogoId, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_REVERSE_CAR_TRACK_LINE_ONOFF, reverseCarTrackLineOnOff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_SUSPENSION_ONOFF, suspensionOnoff, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_DRIVE_MODE, driveMode, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_DEFAULT_PHONELINK_TYPE, defaultPhonelinkType, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_DEFAULT_AUDIO_OUTPUT, defaultAudioOutput, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_FMTX_FREQUENCY, fmtxFrequency, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_LAST_SCENE_ID, lastSceneId, prop, propNew);
	GET_PROPERTY_VALUE(h, PROP_CAR_REVERSE_FLIP_MODE, reverseFlipMode, prop, propNew);
	GetWheelKeyMapProperty(prop, propNew);
}

static void GetMediaMemoryProperty(void)
{
	MediaMemoryProperty *prop = &g_prop->mediaMemoryProp;
	MediaMemoryProperty *propNew = &g_prop->mediaMemoryPropNew;
	hudi_handle h = g_prop->hudiHandle;
	uint16_t valueLen = sizeof(*prop);
	int rc;
	memset(prop, 0, sizeof(*prop));
	rc = hudi_persistentmem_kv_get(h, PROP_APP_MEDIA_MEMORY, PropNameLen(PROP_APP_MEDIA_MEMORY),
		prop, &valueLen);
	if (rc || valueLen != sizeof(*prop)) {
		memset(prop, 0, sizeof(*prop));
		hudi_persistentmem_kv_put(h, PROP_APP_MEDIA_MEMORY, PropNameLen(PROP_APP_MEDIA_MEMORY),
			prop, sizeof(*prop));
	}
	*propNew = *prop;
}
static void GetProperty(void)
{
	GetAudioProperty();
	GetDisplayProperty();
	GetSystemProperty();
	GetNetProperty();
	GetCastProperty();
	GetBtProperty();
	GetAppProperty();
	GetCarProperty();
	GetMediaMemoryProperty();
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	SAMGR_AddTopic(&topic);
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 100, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_propertyService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	hudi_handle handle;

	if (hudi_persistentmem_open(&handle))
		return;

	g_prop = malloc(sizeof(*g_prop));
	if (!g_prop)
		return;
	memset(g_prop, 0, sizeof(*g_prop));

	g_propDef = malloc(sizeof(*g_propDef));
	if (!g_propDef) {
		free(g_prop);
		return;
	}
	memset(g_propDef, 0, sizeof(*g_propDef));

	g_prop->hudiHandle = handle;
	SetDefaultProperty();
	GetProperty();

	SAMGR_GetInstance()->RegisterService(&g_propertyService);
	hsvc_log(HSVC_LL_INFO, "Register Property Service");
}

SYS_SERVICE_INIT(Init);

#if 0
#include <kernel/lib/console.h>
static int TestPropertyPut(int argc, char *argv[])
{
	int value = 0;
	int valueLen = 0;

	if (argc < 2)
		return -1;
	if (argc == 3) {
		value = atoi(argv[2]);
		valueLen = sizeof(value);
	}

	HsvcPropertyPutReq *req = malloc(sizeof(*req) + valueLen);
	memset(req, 0, sizeof(*req) + valueLen);
	strncat(req->name, argv[1], sizeof(req->name));
	req->nameLen = strlen(req->name) + 1;
	req->valueLen = valueLen;
	if (req->valueLen > 0)
		memcpy(req->value, &value, valueLen);

	Request request = {
		.msgId = HSVC_PROPERTY_MSG_PUT,
		.len = sizeof(*req) + valueLen,
		.data = req,
	};

	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	SAMGR_SendRequest((const Identity*)&id, &request, NULL);
	return 0;
}

static void PropertyGetRequestReceived(const Request *request, const Response *response)
{
	HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
	HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)request->data;
	if (resp == NULL) {
		printf("[PropertyGet failed]\r\n");
		return;
	}

	if (resp->valueLen > 4) {
		printf("[PropertyGet %s : %s]\r\n", req->name, (char *)resp->value);
	} else if (resp->valueLen == 1) {
		printf("[PropertyGet %s : %u]\r\n", req->name, (unsigned char)resp->value[0]);
	} else if (resp->valueLen == 2) {
		printf("[PropertyGet %s : %u]\r\n", req->name, *(unsigned short *)resp->value);
	} else if (resp->valueLen == 4) {
		printf("[PropertyGet %s : %u]\r\n", req->name, *(unsigned int *)resp->value);
	} else if (resp->valueLen == 0) {
		printf("[PropertyGet %s : (no value)]\r\n", req->name);
	} else {
		printf("[PropertyGet %s : failed]\r\n", req->name);
	}
}

static int TestPropertyGet(int argc, char *argv[])
{
	if (argc < 2)
		return -1;

	HsvcPropertyGetReq *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));
	strncat(req->name, argv[1], sizeof(req->name));
	req->nameLen = strlen(req->name) + 1;

	Request request = {
		.msgId = HSVC_PROPERTY_MSG_GET,
		.len = sizeof(*req),
		.data = req,
	};

	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	SAMGR_SendRequest((const Identity*)&id, &request, PropertyGetRequestReceived);
	return 0;
}

CONSOLE_CMD(property, NULL, NULL, CONSOLE_CMD_MODE_SELF, "property entry")
CONSOLE_CMD(propertyput, "property", TestPropertyPut, CONSOLE_CMD_MODE_SELF, "property put test")
CONSOLE_CMD(propertyget, "property", TestPropertyGet, CONSOLE_CMD_MODE_SELF, "property get test")
#endif
