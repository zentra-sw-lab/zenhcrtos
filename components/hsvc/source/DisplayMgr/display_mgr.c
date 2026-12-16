#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#include <linux/fb.h>
#else
#include <linux/ctype.h>
#include <kernel/fb.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <time.h>
#include <log_inner.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <hcuapi/dis.h>
#include <hcuapi/fb.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_screen.h>
#include <hudi/hudi_io.h>
#include <hsvc_display_mgr.h>
#include <hsvc_hdmitx.h>
#include <hsvc_av.h>
#include "display_flip.c"
#include <hsvc_bt.h>
#include "display_struct_converter.c"
#include "display_calculate.c"
#include <hsvc_com_inner.h>
#include <hcuapi/pwm.h>
#define DISPLAY_DEV_FB                  "/dev/fb0"

// Enable keystone 4-point coordinate transformation based on flip mode.
// Property keeps logical coordinates; DisplayMgr transforms them to driver coordinates.
#ifndef ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
#define ENABLE_KEYSTONE_4P_FLIP_TRANSFORM  1
#endif

/*
 * Some HC17XX driver versions only expose the final 4-point coordinates on the
 * next interrupt after angle/auto keystone is applied. Keep the async debounce
 * path as the default workaround, and allow a macro switch back to immediate
 * readout once the driver can return final points synchronously.
 * 1: use a single background debounce thread to read driver points later
 * 0: read driver points immediately after setting angle keystone
 */
#define ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC  1
#define KEYSTONE_4P_DRIVER_SYNC_DELAY_MS      100

typedef enum {
	USE_PUBLISH = 0,
	USE_DE = 1,
} engine_method_e;

typedef struct {
	dis_tv_mode_e aspect;
	float zoomFactor;
	float ratio;
	float xOffsetFactor;
	float yOffsetFactor;
	bool ratioCustom;
	/*
	 * Once an auto-aspect video has been zoomed with a real media ratio,
	 * keep later player zooms in NORMAL_SCALE. This avoids returning to
	 * PILLBOX + full destination rect at zoom 1.0, which can flash stretched
	 * portrait video when zooming again.
	 */
	bool autoNormalScaleReady;
} AvParam;

typedef struct {
	uint16_t bottomWidth;
	uint16_t topWidth;
	uint16_t bottomWidthBk;
	uint16_t topWidthBk;
} KeystoneParam;

typedef struct {
	uint16_t maxWidth;
	uint16_t maxHeight;
} OsdParam;

typedef struct {
	dis_area_t srcRectOri;
	dis_area_t srcRect;
	dis_area_t dstRect;
	dis_area_t dstRectLogical;
	dis_tv_mode_e aspect;
	float zoomFactor;
} DisParam;

typedef struct {
	dis_type_e disType;
	dis_layer_e disLayer;
	rotate_type_e initRotate;
	dis_area_t area;
} ScreenParam;

typedef struct {
	int32_t upRange;
	int32_t downRange;
	int32_t leftRange;
	int32_t rightRange;
} AreaRange;

typedef struct {
	int32_t moveStep;
	AreaRange zoomArea;
	dis_area_t src;
	dis_area_t dst;
	uint16_t w;
	uint16_t h; 
} ZoomMove;

typedef struct {
	unsigned char contrast;
	unsigned char brightness;
	unsigned char sharpness;
	unsigned char color;
	unsigned char hue;
	unsigned char noiseRedu;
} FactoryVideoParam;

typedef struct {
	int pqOnOff;
	FactoryVideoParam videoParam[3];
} FactoryParam;

typedef struct {
	unsigned char contrast;
	unsigned char brightness;
	unsigned char color;
	unsigned char sharpness;
	unsigned char hue;
	unsigned char lastBacklightValue;
	HsvcDisplayMgrFlipParam flipParam; //for 2k de
	HsvcDisplayMgrFlipParam flipParam2; //for 4K de

	HsvcDisPresetMode presetMode;
	ScreenParam scr;
	DisParam sysDis;
	AvParam av;
	OsdParam osd;
	KeystoneParam keystone;
	struct {
		float points[4][2];           // Current 4-point coordinates [index][x/y]
		float originalPoints[4][2];   // Original screen corner coordinates
		int steps[4][2];              // Adjustment steps from original position [index][x/y]
		uint16_t screenWidth;         // Screen width
		uint16_t screenHeight;        // Screen height
		HsvcKeystone4pMode mode;      // Current mode
		HsvcKeystoneAngle angle;      // Angle parameters (yaw, pitch, roll)
	} keystone4p;
	ZoomMove zoomMove;
	FactoryParam factoryParam;
	HsvcMultiDisSetting disSetting;
	HsvcDisType pqDisType;
} DisProperty;

typedef struct {
	uint32_t colorValue;
	uint8_t y;
	uint8_t cb;
	uint8_t cr;
	char    name[8];
} FullColor;

typedef struct{
	int8_t inited;
	uint32_t dw00;
	uint32_t dw80;
} FullColorInit;

/*
 The formula of ARGB(0x00GGBBRR) to ycbcr:
Y = 0.183R + 0.614G + 0.062B + 16     
Cb = -0.101R - 0.338G + 0.439B + 128  
Cr = 0.439R - 0.399G - 0.040B + 128   
*/
static FullColor g_fullColor[]={
	{0xffabcdef, 0x10, 0x80, 0x80, "OFF"},
	{0x0000ff,   0x3F, 0x66, 0xF1, "Red"},
	{0xff0000,   0xAD, 0x29, 0x1A, "Green"},
	{0x00ff00,   0x20, 0xF1, 0x76, "Blue"},
	{0x000000,   0x10, 0x80, 0x80, "Black"},
	{0xffffff,   0xF1, 0x80, 0x80, "White"},
	{0xff00ff,   0xDB, 0x0E, 0x8A, "Yellow"},
	{0xffff00,   0xBD, 0x9A, 0x0F, "Cyan"},
	{0x00ffff,   0x4E, 0xD6, 0xE6, "Magenta"},
};
#define FULL_COLOR_NUM_MAX  (sizeof(g_fullColor)/sizeof(g_fullColor[0]))

#define ZOOM_MOVE_STEP (20)
#define HW_BASE1 0xb8808000 //2K DE
#define HW_BASE2 0xb883a000 //4K DE

static DisProperty *g_disProp;
static Identity g_propId = INVALID_IDENTITY;
#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
static pthread_t g_keystone4pSyncThread;
static pthread_mutex_t g_keystone4pSyncMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_keystone4pSyncCond = PTHREAD_COND_INITIALIZER;
static uint32_t g_keystone4pSyncRequestSeq;
static bool g_keystone4pSyncThreadStarted;
#endif
static void DisplayPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);
static void DisplayAvNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request);
static void GetInverseTransformedKeystone4pPoints(float transformedPoints[4][2], float originalPoints[4][2]);
static int InitDisplayProperty(void);
static void SetDisplayScale(void);
static int SetDisplaySharpnessIndex(HsvcPqIndex *pqIndex);
static FullColorInit g_fullColorInit;
static uint32_t g_deBaseAddr = HW_BASE1;
static HsvcFbScaleParam g_fbScaleParam;

// Helper functions for keystone 4p steps calculation (avoid using math library)
static inline float AbsFloat(float value)
{
	return value >= 0 ? value : -value;
}

static inline int RoundPositiveFloatToInt(float value)
{
	return (int)(value + 0.5f);
}

static void HwFullScreenColorOpen(void)
{
	if (g_fullColorInit.inited == 1)
		return;
	uint32_t reg_value = REG32_READ(HW_BASE1);   
	if (reg_value & (1 << 0)) {
		g_deBaseAddr = HW_BASE1;
	} else {
		g_deBaseAddr = HW_BASE2;
	}
	g_fullColorInit.dw80 = REG32_READ(g_deBaseAddr + 0x80);
	g_fullColorInit.dw00 = REG32_READ(g_deBaseAddr + 0x00);
	REG32_SET_FIELD2(g_deBaseAddr + 0x80, 21, 1, 1);
	REG32_SET_FIELD2(g_deBaseAddr + 0x80, 20, 1, 0);
	REG32_SET_FIELD2(g_deBaseAddr + 0x80, 16, 1, 0);
	REG32_SET_FIELD2(g_deBaseAddr + 0x00, 2, 1, 0);
	REG32_SET_FIELD2(g_deBaseAddr + 0x00, 2, 1, 1);
	g_fullColorInit.inited = 1;
}

static void HwFullScreenColorClose(void)
{
	if (g_fullColorInit.inited != 1)
		return;
	REG32_WRITE(g_deBaseAddr + 0x80, g_fullColorInit.dw80);
	REG32_WRITE(g_deBaseAddr+0x00, g_fullColorInit.dw00);
	REG32_SET_FIELD2(g_deBaseAddr + 0x00, 2, 1, 0);
	REG32_SET_FIELD2(g_deBaseAddr + 0x00, 2, 1, 1);
	g_fullColorInit.inited = 0;
}

static void ChangeScreenColor(uint32_t color)
{
	if (g_fullColorInit.inited == 1) {
		REG32_SET_FIELD2(g_deBaseAddr + 0x88, 0, 24, color);
	}
}

//show background color for H17, 
static int ShowBgColor(int idx)
{
	hudi_handle handle;
	dis_bg_color_t bgColor = { 0 };
	FullColor *color = NULL;

	if (idx < 0 || idx >= (int)FULL_COLOR_NUM_MAX)
		return -ENODEV;

	color = &g_fullColor[idx];

	if (hudi_display_open(&handle))
		return -ENODEV;

	bgColor.ycbcr.y = color->y;
	bgColor.ycbcr.cb = color->cb;
	bgColor.ycbcr.cr = color->cr;

	bgColor.distype = DIS_TYPE_HD;
	hudi_display_bg_color_set(handle, DIS_TYPE_HD, &bgColor);
	bgColor.distype = DIS_TYPE_UHD;
	hudi_display_bg_color_set(handle, DIS_TYPE_UHD, &bgColor);

	hudi_display_close(handle);
	return 0;
}

static void FullScreencolorChange(int idx)
{
	if (idx < 0 || idx >= (int)FULL_COLOR_NUM_MAX) {
		return;
	}
	
	printf("Change to color: %s\n", g_fullColor[idx].name);
	if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
		ShowBgColor(idx);
	} else {
		if (idx == 0) {
			HwFullScreenColorClose();
		}
		else {
			HwFullScreenColorOpen();
			ChangeScreenColor(g_fullColor[idx].colorValue);
		}
	}
}

static int SetDisplayPqEnable(bool en)
{
	int rc = -1;	
	hudi_handle handle = NULL;

	do {
		if (hudi_pq_open(&handle)) {
				rc = -ENODEV;	
				break;
		}
		if (en) 
			rc = hudi_pq_start(handle);
		else
			rc = hudi_pq_stop(handle);
			
	} while(0);

	if (handle)
		hudi_pq_close(handle);

	return rc;
}

static int SetDynContrastEnable(bool en)
{
	int rc = -1;
	hudi_handle handle = NULL;

	do {
		if (hudi_display_open(&handle)) {
			rc = -ENODEV;	
			break;
		}
		if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode ||
			HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode) {
			//Set all displays
			rc = hudi_display_dynamic_enhance_set(handle, DIS_TYPE_HD, en);
			rc |= hudi_display_dynamic_enhance_set(handle, DIS_TYPE_UHD, en);
		} else {
			rc = hudi_display_dynamic_enhance_set(handle, DIS_TYPE_HD, en);
		}

	} while(0);

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static int SetFactoryVenhance(dis_video_enhance_e enhanceType, unsigned int value)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;
	
	struct dis_video_enhance vhance = { 0 };
	vhance.distype = DIS_TYPE_HD;
	vhance.enhance.enhance_type = enhanceType | DIS_VIDEO_EHNANCE_FACTORY;
	vhance.enhance.grade = (uint16_t)value;
	vhance.enhance.enable= true;

	int rc = -1;
	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode ||
		HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode) {
		//Set all displays
		vhance.distype = DIS_TYPE_HD;
		rc = hudi_display_enhance_set(handle, &vhance);
		vhance.distype = DIS_TYPE_UHD;
		rc |= hudi_display_enhance_set(handle, &vhance);
	} else {
		vhance.distype = DIS_TYPE_HD;
		rc = hudi_display_enhance_set(handle, &vhance);
	}

	hudi_display_close(handle);
	return rc;

}

static void ZoomMoveInit(DisProperty* prop, const dis_zoom_t* zoomInfo)
{
	ZoomMove* move = &prop->zoomMove;
	move->src = zoomInfo->src_area;
	move->dst = zoomInfo->dst_area;
	move->w = move->src.w;
	move->h = move->src.h;
	move->moveStep = ZOOM_MOVE_STEP;
	move->zoomArea.upRange = move->src.y;
	move->zoomArea.downRange = prop->sysDis.srcRectOri.h - move->zoomArea.upRange - move->h;
	move->zoomArea.leftRange = move->src.x;
	move->zoomArea.rightRange = prop->sysDis.srcRectOri.w - (move->zoomArea.leftRange + move->w);
}

static dis_area_t ComputeMoveParam(DisProperty* prop, HsvcDisZoomMoveDirect dir)
{
	ZoomMove* zoom_move = &prop->zoomMove;
	dis_area_t dst_area_aftermove = {0};
	switch (dir) {
	case HSVC_DIS_ZOOM_MOVE_UP:
		if (zoom_move->zoomArea.upRange > 0 && zoom_move->zoomArea.upRange < zoom_move->moveStep) {
			zoom_move->moveStep = zoom_move->zoomArea.upRange;
		} else {
			zoom_move->moveStep = ZOOM_MOVE_STEP;
			if (zoom_move->zoomArea.upRange == 0)
				break;
		}
		zoom_move->zoomArea.upRange = zoom_move->zoomArea.upRange - zoom_move->moveStep;
		zoom_move->zoomArea.downRange = zoom_move->zoomArea.downRange + zoom_move->moveStep;
		break;
	case HSVC_DIS_ZOOM_MOVE_DOWN:
		if (zoom_move->zoomArea.downRange > 0 && zoom_move->zoomArea.downRange < zoom_move->moveStep) {
			zoom_move->moveStep = zoom_move->zoomArea.downRange;
		} else {
			zoom_move->moveStep = ZOOM_MOVE_STEP;
			if (zoom_move->zoomArea.downRange == 0)
				break;
		}
		zoom_move->zoomArea.downRange = zoom_move->zoomArea.downRange - zoom_move->moveStep;
		zoom_move->zoomArea.upRange = zoom_move->zoomArea.upRange + zoom_move->moveStep;
		break;
	case HSVC_DIS_ZOOM_MOVE_LEFT:
		if (zoom_move->zoomArea.leftRange > 0 && zoom_move->zoomArea.leftRange < zoom_move->moveStep) {
			zoom_move->moveStep = zoom_move->zoomArea.leftRange;
		} else {
			zoom_move->moveStep = ZOOM_MOVE_STEP;
			if (zoom_move->zoomArea.leftRange == 0)
				break;
		}
		zoom_move->zoomArea.leftRange = zoom_move->zoomArea.leftRange - zoom_move->moveStep;
		zoom_move->zoomArea.rightRange = zoom_move->zoomArea.rightRange + zoom_move->moveStep;
		break;
	case HSVC_DIS_ZOOM_MOVE_RIGHT:
		if (zoom_move->zoomArea.rightRange > 0 && zoom_move->zoomArea.rightRange < zoom_move->moveStep) {
			zoom_move->moveStep = zoom_move->zoomArea.rightRange;
		} else {
			zoom_move->moveStep = ZOOM_MOVE_STEP;
			if (zoom_move->zoomArea.rightRange == 0)
				break;
		}
		zoom_move->zoomArea.rightRange = zoom_move->zoomArea.rightRange - zoom_move->moveStep;
		zoom_move->zoomArea.leftRange = zoom_move->zoomArea.leftRange + zoom_move->moveStep;
		break;
	default:
		break;
	}
	dst_area_aftermove.x = zoom_move->zoomArea.leftRange;
	dst_area_aftermove.y = zoom_move->zoomArea.upRange;
	dst_area_aftermove.w = zoom_move->w;
	dst_area_aftermove.h = zoom_move->h;

	return dst_area_aftermove;
}

static int ExecuteSetDisplayOnoff(dis_type_e disType, dis_layer_e disLayer, unsigned int on)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	int rc = -1;
	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode ||
		HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode) {
		//OnOff all displays
		rc = hudi_display_onoff_set(handle, DIS_TYPE_HD, DIS_LAYER_MAIN, on);
		rc |= hudi_display_onoff_set(handle, DIS_TYPE_HD, DIS_LAYER_AUXP, on);
		rc |= hudi_display_onoff_set(handle, DIS_TYPE_UHD, DIS_LAYER_MAIN, on);
		rc |= hudi_display_onoff_set(handle, DIS_TYPE_UHD, DIS_LAYER_AUXP, on);

	} else {
		rc = hudi_display_onoff_set(handle, disType, disLayer, on);
	}

	if (rc != 0)
		printf("%s:%d: execute set display onoff failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static int ExecuteSetDisplayLayerOnoff(HsvcDisType disType, HsvcDisLayer disLayer, unsigned int on)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	int rc = -1;
	dis_type_e type = DIS_TYPE_HD;
	dis_layer_e layer = DIS_LAYER_MAIN;
	
	if (disType == HSVC_DIS_TYPE_UHD) {
		type = DIS_TYPE_UHD;
	}

	if (disLayer == HSVC_DIS_LAYER_AUXP) {
		layer = DIS_LAYER_AUXP;
	}

	rc = hudi_display_onoff_set(handle, type, layer, on);
	if (rc != 0)
		printf("%s:%d: execute set display onoff failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static int ExecuteSetOsdOnoff(unsigned int on)
{
	int fd = open("/dev/fb0", O_RDWR);
	if(fd == -1)
		return -ENODEV;

	uint32_t blank_mode;
	if (on)
		blank_mode = FB_BLANK_UNBLANK;
	else
		blank_mode = FB_BLANK_NORMAL;

	ioctl(fd, FBIOBLANK, blank_mode);
	close(fd);

	return 0;
}

static int ExecuteGetDisplayInfo(dis_type_e disType, dis_layer_e disLayer, dis_display_info_t *displayInfo)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;
	int rc = hudi_display_info_get(handle, disType, disLayer, displayInfo);
	if (rc != 0)
		printf("%s:%d: execute get display info failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static int ExecuteGetDisplayArea(dis_type_e disType, dis_area_t *area)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;
	int rc = hudi_display_area_info_get(handle, disType, area);
	if (rc != 0)
		printf("%s:%d: execute get display area failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static int ExecuteFbViewportScale(const hcfb_scale_t *fbScale, const hcfb_viewport_t *viewPort)
{
	if (fbScale == NULL || viewPort == NULL)
		return -EINVAL;

	g_fbScaleParam.left = viewPort->x;
	g_fbScaleParam.top = viewPort->y;
	g_fbScaleParam.hDiv = fbScale->h_div;
	g_fbScaleParam.vDiv = fbScale->v_div;
	g_fbScaleParam.hMul = viewPort->width;
	g_fbScaleParam.vMul = viewPort->height;

	int fd = open(DISPLAY_DEV_FB , O_RDWR);
	if (fd < 0) {
		printf("%s:%d: open device: %s error!\r\n", 
			__func__, __LINE__, DISPLAY_DEV_FB);
		close(fd);
		return -ENODEV;
	}

	int rc = ioctl(fd, HCFBIOSET_SCALE, fbScale);
	if (rc != 0)
		printf("%s:%d: fb io set scale failed\n", __func__, __LINE__);

	rc = ioctl(fd, HCFBIOSET_SET_VIEWPORT, viewPort);
	if (rc != 0)
		printf("%s:%d: fb io set viewport failed\n", __func__, __LINE__);

	close(fd);
	return 0;
}

static int ExecuteSetKeystoneParam(const dis_keystone_param_t *keystone)
{
	if (keystone == NULL)
		return -EINVAL;
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_keystone_param_t *param = (dis_keystone_param_t *)keystone;
	int rc = hudi_display_keystone_set(handle, param->distype, param);
	if (rc != 0)
		printf("%s:%d: execute set keystone param failed\r\n", __func__, __LINE__);
		
	hudi_display_close(handle);
	return rc;
}

static int GetScreenInfo(dis_type_e disType, const dis_area_t *screenRect)
{
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_area_t *rect = (dis_area_t*)screenRect;
	int rc = hudi_display_screen_info_get(handle, disType, rect);
	if (rc != 0)
		printf("%s:%d: get screen rect failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static int GetDstrectOfKeystone(const dis_keystone_rect_t *keystoneRect)
{
	if (keystoneRect == NULL)
		return -EINVAL;
	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_keystone_rect_t *rect = (dis_keystone_rect_t*)keystoneRect;
	int rc = hudi_display_dst_rect_of_keystone_get(handle, rect->distype, rect);
	if (rc != 0)
		printf("%s:%d: get keystone rect failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	return rc;
}

static void GetDtsFbParam(OsdParam *initOsd)
{
	if (initOsd == NULL)
		return ;
	static volatile int initFlag = 1;
	static int xres, yres;
	if (initFlag) {
#ifdef __HCRTOS__
		int np;
		np = fdt_node_probe_by_path("/hcrtos/fb0");
		if (np >= 0) {
			fdt_get_property_u_32_index(np, "xres", 0, &xres);
			fdt_get_property_u_32_index(np, "yres", 0, &yres);
		}
#else
		char status[16] = { 0 };
		// TODO: fb0 path is not fixed, needs to be resolve
		GetDtsString("/proc/device-tree/soc/fb0@18808000/status", status, sizeof(status));
		if (!strcmp(status, "okay")) {
			xres = GetDtsInt32("/proc/device-tree/soc/fb0@18808000/xres");
			yres = GetDtsInt32("/proc/device-tree/soc/fb0@18808000/yres");
		}
#endif
		initFlag = 0;
	}
	initOsd->maxWidth = xres;
	initOsd->maxHeight = yres;
}

static bool ScreenIsVertical(const DisProperty *prop)
{
	return prop->scr.area.w < prop->scr.area.h;
}

static float GetMpRatio(const DisProperty *prop)
{
	dis_display_info_t info;
	ExecuteGetDisplayInfo(prop->scr.disType, prop->scr.disLayer, &info);
	if (info.info.use_de_rotate && (info.info.rotate_mode == ROTATE_TYPE_90 || info.info.rotate_mode == ROTATE_TYPE_270)) {
		uint32_t tmp = info.info.pic_width;
		info.info.pic_width = info.info.pic_height;
		info.info.pic_height = tmp;
	}
	printf("[%s: ] %lu, %lu\n", __func__, info.info.pic_width, info.info.pic_height);
	float ratio = ScreenIsVertical(prop)
		? (info.info.pic_height / (float)info.info.pic_width)
		: (info.info.pic_width / (float)info.info.pic_height);
	return ratio;
}

static void SaveSystemScaleParam(const DisParam *param)
{
	HsvcPropertyScaleParam *scaleParam = malloc(sizeof(HsvcPropertyScaleParam));
	scaleParam->aspectMode = param->aspect;
	scaleParam->zoomCount = 100 * param->zoomFactor;
	scaleParam->dis_x = param->dstRect.x;
	scaleParam->dis_y = param->dstRect.y;
	scaleParam->dis_w = param->dstRect.w;
	scaleParam->dis_h =	 param->dstRect.h;
	Request request = {
		.len = sizeof(HsvcPropertyScaleParam),
		.data = (void *)scaleParam,
		.msgId = HSVC_PROPERTY_MSG_SET_SYSTEM_SCALE_PARAM,
	};
	SAMGR_SendRequest((const Identity *)&g_propId, &request, NULL);
	request.len = 0;
	request.data = NULL;
	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	SAMGR_SendRequest((const Identity *)&g_propId, &request, NULL);
}

static int SetFbViewportScale(const DisProperty *prop)
{
	if (prop == NULL)
		return -EINVAL;

	float ratio = DisTvModeToRatio(prop->sysDis.aspect);
	float zoomFactor = prop->sysDis.zoomFactor;
	dis_area_t srcRect = prop->sysDis.srcRectOri;
	dis_area_t dstRect = prop->scr.area;
	if (ScreenIsVertical(prop))
		Swap(&dstRect.w, &dstRect.h);
	dis_area_t scrMaxRect = dstRect;
	int rc = CalculateZoomArea(&srcRect, &dstRect, zoomFactor, ratio);
	if (rc == CAL_PARAM_ERROR) {
		printf("[%s:%d: warning] width or height should not be 0.\r\n", __func__, __LINE__);
		return -1;
	}
	SetRectAlign(&dstRect, scrMaxRect, ALIGN_CENTER_OFFSET_FACTOR, ALIGN_CENTER_OFFSET_FACTOR);
	if (ScreenIsVertical(prop)) {
		Swap(&dstRect.w, &dstRect.h);
		Swap(&dstRect.x, &dstRect.y);
	}

	dis_keystone_rect_t keystoneRect = { 0 };
	keystoneRect.distype = prop->scr.disType;
	keystoneRect.ori_area = dstRect;
	keystoneRect.dst_area = dstRect;
	
	GetDstrectOfKeystone(&keystoneRect);
	hcfb_viewport_t viewPort = { 0 };
	viewPort.x = keystoneRect.dst_area.x;
	viewPort.y = keystoneRect.dst_area.y;
	viewPort.width = keystoneRect.dst_area.w;
	viewPort.height = keystoneRect.dst_area.h;
	viewPort.apply_now = true;
	viewPort.enable = true;

	hcfb_scale_t fbScale = {
		.h_div = prop->osd.maxWidth,
		.v_div = prop->osd.maxHeight,
		.h_mul = viewPort.width,
		.v_mul = viewPort.height
	};
	if (ScreenIsVertical(prop))
		Swap(&fbScale.h_div, &fbScale.v_div);
	return ExecuteFbViewportScale(&fbScale, &viewPort);
}

static void SaveKeystoneParam(uint16_t topW, uint16_t bottomW)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_TOP;
	request.data = (void *)topW;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
	request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_BOTTOM;
	request.data = (void *)bottomW;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
}

// Callback for loading keystone 4p parameters
static void LoadKeystone4pPropertyCallback(const Request *request, const Response *response)
{
	
	uint16_t msgId = request->msgId;
	switch (msgId) {
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_4P: {
		if (response->data && (intptr_t)response->data != -ENOMEM) {
			HsvcKeystone4pProp *prop4p = (HsvcKeystone4pProp*)response->data;
			g_disProp->keystone4p.mode = prop4p->mode;
			g_disProp->keystone4p.points[0][0] = prop4p->points.x0;
			g_disProp->keystone4p.points[0][1] = prop4p->points.y0;
			g_disProp->keystone4p.points[1][0] = prop4p->points.x1;
			g_disProp->keystone4p.points[1][1] = prop4p->points.y1;
			g_disProp->keystone4p.points[2][0] = prop4p->points.x2;
			g_disProp->keystone4p.points[2][1] = prop4p->points.y2;
			g_disProp->keystone4p.points[3][0] = prop4p->points.x3;
			g_disProp->keystone4p.points[3][1] = prop4p->points.y3;
			g_disProp->keystone4p.angle = prop4p->angle;
			/*
			printf("Load keystone 4p: mode=%u, angle=(%.1f,%.1f,%.1f);\n  points=(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)\n",
					g_disProp->keystone4p.mode, g_disProp->keystone4p.angle.yaw, g_disProp->keystone4p.angle.pitch, g_disProp->keystone4p.angle.roll,
					g_disProp->keystone4p.points[0][0], g_disProp->keystone4p.points[0][1], 
					g_disProp->keystone4p.points[1][0], g_disProp->keystone4p.points[1][1],
					g_disProp->keystone4p.points[2][0], g_disProp->keystone4p.points[2][1], 
					g_disProp->keystone4p.points[3][0], g_disProp->keystone4p.points[3][1]);
			*/
		}		
		break;
	}
	default:
		break;
	}

}

// Load 4p keystone parameters from Property service
static void LoadKeystone4pParamFromProperty(DisProperty *prop)
{
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_4P;
	SAMGR_SendRequestSync((const Identity*)&g_propId, &request, LoadKeystone4pPropertyCallback);
}

// Update Property service with current 4p parameters (without saving)
static void UpdateKeystone4pParamToProperty(DisProperty *prop)
{
	HsvcKeystone4pProp *prop4p = malloc(sizeof(HsvcKeystone4pProp));
	if (!prop4p) {
		printf("[Keystone4p] Failed to malloc prop4p\n");
		return;
	}
	
	prop4p->mode = prop->keystone4p.mode;
	prop4p->points.x0 = prop->keystone4p.points[0][0];
	prop4p->points.y0 = prop->keystone4p.points[0][1];
	prop4p->points.x1 = prop->keystone4p.points[1][0];
	prop4p->points.y1 = prop->keystone4p.points[1][1];
	prop4p->points.x2 = prop->keystone4p.points[2][0];
	prop4p->points.y2 = prop->keystone4p.points[2][1];
	prop4p->points.x3 = prop->keystone4p.points[3][0];
	prop4p->points.y3 = prop->keystone4p.points[3][1];
	prop4p->angle = prop->keystone4p.angle;
	
	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_4P;
	request.data = (void *)prop4p;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
}

static void UpdateKeystone4pDriverToProperty(float pointRect[4][2])
{
	HsvcKeystone4pDriverProp *driverProp = malloc(sizeof(HsvcKeystone4pDriverProp));
	if (!driverProp) {
		printf("[Keystone4p] Failed to malloc driverProp\n");
		return;
	}

	for (int i = 0; i < 4; i++) {
		driverProp->point_rect[i][0] = pointRect[i][0];
		driverProp->point_rect[i][1] = pointRect[i][1];
	}

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_SET_DISPLAY_KEYSTONE_4P_DRIVER;
	request.data = (void *)driverProp;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, NULL);
}

static void UpdateZeroKeystone4pDriverToProperty(void)
{
	float zeroPoints[4][2] = { 0 };

	UpdateKeystone4pDriverToProperty(zeroPoints);
}

// Initialize screen original coordinates
static void InitKeystone4pScreenInfo(DisProperty *prop)
{
	hudi_handle disHdl = NULL;
	dis_area_t screenInfo = {0};
	
	if (hudi_display_open(&disHdl) != 0) {
		printf("[Keystone4p] Failed to open display for init\n");
		return;
	}
	
	// Get screen information
	if (hudi_display_screen_info_get(disHdl, prop->scr.disType, &screenInfo) == 0) {
		prop->keystone4p.screenWidth = screenInfo.w;
		prop->keystone4p.screenHeight = screenInfo.h;
		
		// Set original 4-point coordinates (counter-clockwise: TL, BL, BR, TR)
		// Top-left (x0, y0)
		prop->keystone4p.originalPoints[0][0] = 0;
		prop->keystone4p.originalPoints[0][1] = 0;
		// Bottom-left (x1, y1)
		prop->keystone4p.originalPoints[1][0] = 0;
		prop->keystone4p.originalPoints[1][1] = screenInfo.h;
		// Bottom-right (x2, y2)
		prop->keystone4p.originalPoints[2][0] = screenInfo.w;
		prop->keystone4p.originalPoints[2][1] = screenInfo.h;
		// Top-right (x3, y3)
		prop->keystone4p.originalPoints[3][0] = screenInfo.w;
		prop->keystone4p.originalPoints[3][1] = 0;
	} else {
		printf("[Keystone4p] Failed to get screen info\n");
	}
	
	hudi_display_close(disHdl);
}

//Get keystone 4 point from driver(keystone angle or keystone auto), to fine turn keystone
static int ReGetKeystone4pFromDriver(DisProperty *prop)
{
	hudi_handle disHdl = NULL;
	if (0 == hudi_display_open(&disHdl)) {
		dis_4p_keystone_info_t keystone4p = { .distype = g_disProp->scr.disType, };
		if (0 == hudi_display_keystone_4p_get(disHdl, &keystone4p)) {
			bool allZero = true;
			for (int i = 0; i < 4; i++) {
				if (keystone4p.point_info.point_rect[i][0] != 0 || keystone4p.point_info.point_rect[i][1] != 0) {
					allZero = false;
					break;
				}
			}

			if (!allZero) {
#if ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
				// Determine which flip parameter to use
				int dis_idx = (g_disProp->scr.disType == DIS_TYPE_HD) ? 0 : 1;
				int rotateType = dis_idx == 0 ? 
					g_disProp->flipParam.disRotateMode : 
					g_disProp->flipParam2.disRotateMode;
				int hMirror = dis_idx == 0 ? 
					g_disProp->flipParam.horizontalMirror : 
					g_disProp->flipParam2.horizontalMirror;
				
				// If any transformation is applied, need to inverse transform
				if (rotateType != 0 || hMirror != 0) {
					// Rotation or mirror applied, inverse transform needed
					GetInverseTransformedKeystone4pPoints(
						keystone4p.point_info.point_rect, 
						prop->keystone4p.points);
					printf("[Keystone4p] Inverse transformed coordinates from driver\n");
				} else {
					// No transformation (rotate=0, hMirror=0), use driver coordinates directly
					for (int i = 0; i < 4; i++) {
						prop->keystone4p.points[i][0] = keystone4p.point_info.point_rect[i][0];
						prop->keystone4p.points[i][1] = keystone4p.point_info.point_rect[i][1];
					}
				}
#else
				// Transform feature disabled, keep original logic
				for (int i = 0; i < 4; i++) {
					prop->keystone4p.points[i][0] = keystone4p.point_info.point_rect[i][0];
					prop->keystone4p.points[i][1] = keystone4p.point_info.point_rect[i][1];
				}
#endif
			}

		}

		hudi_display_close(disHdl);
	}

	return 0;
}

//keystone 4p
//  (x0,y0) ---------------- (x3,y3)
//     |                         |
//     |                         |
//     |                         |
//     |                         |
//     |                         |
//  (x1,y1) ---------------- (x2,y2)

/**
 * Get transformed keystone 4-point coordinates based on current display parameters
 *
 * This function reads display transformation parameters from g_disProp (disRotateMode,
 * horizontalMirror) which already combine DTS configuration and projection mode settings,
 * then applies the appropriate coordinate transformation.
 *
 * Supports all rotation angles (0°/90°/180°/270°) and horizontal mirror.
 * Properly handles LCD screens with any default orientation (normal/inverted/vertical).
 *
 * @param inputPoints: Input 4-point coordinates [4][2] in user/physical coordinate system (ABCD)
 * @param outputPoints: Output transformed coordinates [4][2] for driver (x0y0~x3y3)
 *
 * Data flow: inputPoints -> TransformKeystone4pByDisplayParams -> outputPoints -> Driver
 */
static void GetTransformedKeystone4pPoints(float inputPoints[4][2], float outputPoints[4][2])
{
#if ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
	// Determine which flip parameter to use based on display type
	int dis_idx = 0;
	if (g_disProp->scr.disType == DIS_TYPE_HD) {
		dis_idx = 0; // Use flipParam
	} else if (g_disProp->scr.disType == DIS_TYPE_UHD) {
		dis_idx = 1; // Use flipParam2
	}

	// Get display transformation parameters (already calculated by ConvertSystemFlipMode)
	int rotateType = dis_idx == 0 ?
		g_disProp->flipParam.disRotateMode :
		g_disProp->flipParam2.disRotateMode;
	int hMirror = dis_idx == 0 ?
		g_disProp->flipParam.horizontalMirror :
		g_disProp->flipParam2.horizontalMirror;

	// Transform coordinates based on display parameters
	TransformKeystone4pByDisplayParams(
		rotateType,
		hMirror,
		inputPoints,
		outputPoints,
		g_disProp->keystone4p.screenWidth,
		g_disProp->keystone4p.screenHeight
	);

	// Debug log
	printf("[Keystone4p] Rotate=%d HMirror=%d, Original: A(%.0f,%.0f) B(%.0f,%.0f) C(%.0f,%.0f) D(%.0f,%.0f)\n",
		rotateType, hMirror,
		inputPoints[0][0], inputPoints[0][1],
		inputPoints[1][0], inputPoints[1][1],
		inputPoints[2][0], inputPoints[2][1],
		inputPoints[3][0], inputPoints[3][1]);

	printf("[Keystone4p] Transformed: (x0,y0)(%.0f,%.0f) (x1,y1)(%.0f,%.0f) (x2,y2)(%.0f,%.0f) (x3,y3)(%.0f,%.0f)\n",
		outputPoints[0][0], outputPoints[0][1],
		outputPoints[1][0], outputPoints[1][1],
		outputPoints[2][0], outputPoints[2][1],
		outputPoints[3][0], outputPoints[3][1]);
#else
	// If transformation is disabled, directly copy input to output
	for (int i = 0; i < 4; i++) {
		outputPoints[i][0] = inputPoints[i][0];
		outputPoints[i][1] = inputPoints[i][1];
	}
#endif
}

/**
 * Get transformed keystone angle based on current display parameters
 *
 * This function reads display transformation parameters from g_disProp (disRotateMode,
 * horizontalMirror) and applies the appropriate angle transformation.
 *
 * Supports all rotation angles (0°/90°/180°/270°) and horizontal mirror.
 * Properly handles the interaction between rotation and Euler angles (yaw/pitch/roll).
 *
 * @param inputYaw: Input yaw angle (left/right tilt in user's view)
 * @param inputPitch: Input pitch angle (up/down tilt in user's view)
 * @param inputRoll: Input roll angle (screen rotation in user's view)
 * @param outputYaw: Output transformed yaw angle (for driver)
 * @param outputPitch: Output transformed pitch angle (for driver)
 * @param outputRoll: Output transformed roll angle (for driver)
 *
 * Data flow: input angles -> TransformKeystoneAngleByDisplayParams -> output angles -> Driver
 */
static void GetTransformedKeystoneAngle(
	float inputYaw,
	float inputPitch,
	float inputRoll,
	float *outputYaw,
	float *outputPitch,
	float *outputRoll)
{
#if ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
	// Determine which flip parameter to use based on display type
	int dis_idx = 0;
	if (g_disProp->scr.disType == DIS_TYPE_HD) {
		dis_idx = 0; // Use flipParam
	} else if (g_disProp->scr.disType == DIS_TYPE_UHD) {
		dis_idx = 1; // Use flipParam2
	}

	// Get display transformation parameters (already calculated by ConvertSystemFlipMode)
	int rotateType = dis_idx == 0 ? 
		g_disProp->flipParam.disRotateMode : 
		g_disProp->flipParam2.disRotateMode;
	int hMirror = dis_idx == 0 ? 
		g_disProp->flipParam.horizontalMirror : 
		g_disProp->flipParam2.horizontalMirror;

	// Transform angles based on display parameters
	TransformKeystoneAngleByDisplayParams(
		rotateType,
		hMirror,
		inputYaw, inputPitch, inputRoll,
		outputYaw, outputPitch, outputRoll
	);

	// Debug log
	printf("[KeystoneAngle] Rotate=%d HMirror=%d, Original: yaw=%.1f pitch=%.1f roll=%.1f\n",
		rotateType, hMirror, inputYaw, inputPitch, inputRoll);

	printf("[KeystoneAngle] Transformed: yaw=%.1f pitch=%.1f roll=%.1f\n",
		*outputYaw, *outputPitch, *outputRoll);
#else
	// If transformation is disabled, directly copy input to output
	*outputYaw = inputYaw;
	*outputPitch = inputPitch;
	*outputRoll = inputRoll;
#endif
}

/**
 * Get inverse transformed keystone 4-point coordinates (driver -> user perspective)
 *
 * This function reads display transformation parameters from g_disProp and applies
 * the inverse transformation to convert driver coordinates back to user's physical
 * coordinate system.
 *
 * Supports all rotation angles (0°/90°/180°/270°) and horizontal mirror.
 *
 * Use case: When reading coordinates from driver (e.g., after angle mode or auto mode
 * calculates 4-point coordinates), the returned coordinates are in driver's transformed
 * coordinate system. We need to inverse-transform them back to user's perspective
 * for proper storage and further adjustment.
 *
 * @param transformedPoints: Input transformed coordinates [4][2] (from driver, in driver's coord system)
 * @param originalPoints: Output original coordinates [4][2] (user perspective, in physical coord system)
 *
 * Data flow: Driver -> transformedPoints -> InverseTransform -> originalPoints -> keystone4p.points
 */
static void GetInverseTransformedKeystone4pPoints(float transformedPoints[4][2], float originalPoints[4][2])
{
#if ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
	// Determine which flip parameter to use based on display type
	int dis_idx = 0;
	if (g_disProp->scr.disType == DIS_TYPE_HD) {
		dis_idx = 0; // Use flipParam
	} else if (g_disProp->scr.disType == DIS_TYPE_UHD) {
		dis_idx = 1; // Use flipParam2
	}

	// Get display transformation parameters
	int rotateType = dis_idx == 0 ?
		g_disProp->flipParam.disRotateMode :
		g_disProp->flipParam2.disRotateMode;
	int hMirror = dis_idx == 0 ?
		g_disProp->flipParam.horizontalMirror :
		g_disProp->flipParam2.horizontalMirror;

	// Inverse transform coordinates based on display parameters
	InverseTransformKeystone4pByDisplayParams(
		rotateType,
		hMirror,
		transformedPoints,
		originalPoints,
		g_disProp->keystone4p.screenWidth,
		g_disProp->keystone4p.screenHeight
	);

	// Debug log
	printf("[Keystone4p] Inverse transform Rotate=%d HMirror=%d, w=%d, h=%d\n",
		rotateType, hMirror, g_disProp->keystone4p.screenWidth, g_disProp->keystone4p.screenHeight);
	printf("[Keystone4p] Driver coords: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f)\n",
		transformedPoints[0][0], transformedPoints[0][1],
		transformedPoints[1][0], transformedPoints[1][1],
		transformedPoints[2][0], transformedPoints[2][1],
		transformedPoints[3][0], transformedPoints[3][1]);

	printf("[Keystone4p] User coords: A(%.0f,%.0f) B(%.0f,%.0f) C(%.0f,%.0f) D(%.0f,%.0f)\n",
		originalPoints[0][0], originalPoints[0][1],
		originalPoints[1][0], originalPoints[1][1],
		originalPoints[2][0], originalPoints[2][1],
		originalPoints[3][0], originalPoints[3][1]);
#else
	// If transformation is disabled, directly copy input to output
	for (int i = 0; i < 4; i++) {
		originalPoints[i][0] = transformedPoints[i][0];
		originalPoints[i][1] = transformedPoints[i][1];
	}
#endif
}

static int GetKeystone4pDriverPoints(hudi_handle disHdl, dis_type_e disType, float pointRect[4][2])
{
	dis_4p_keystone_info_t keystone4p = { 0 };

	keystone4p.distype = disType;
	if (hudi_display_keystone_4p_get(disHdl, &keystone4p) != 0) {
		printf("[Keystone4p] hudi_display_keystone_4p_get failed\n");
		return -1;
	}

	for (int i = 0; i < 4; i++) {
		pointRect[i][0] = keystone4p.point_info.point_rect[i][0];
		pointRect[i][1] = keystone4p.point_info.point_rect[i][1];
	}

	return 0;
}

static int SyncKeystone4pDriverFromDriver(void)
{
	hudi_handle disHdl = NULL;
	float driverPoints[4][2];
	int ret = -1;

	if (!g_disProp)
		return -EINVAL;

	if (g_disProp->keystone4p.mode == HSVC_KEYSTONE_4P_MODE_POINT)
		return 0;

	if (g_disProp->keystone4p.angle.yaw == 0.0f &&
		g_disProp->keystone4p.angle.pitch == 0.0f &&
		g_disProp->keystone4p.angle.roll == 0.0f) {
		UpdateZeroKeystone4pDriverToProperty();
		return 0;
	}

	if (hudi_display_open(&disHdl) != 0) {
		printf("[Keystone4p] Failed to open display for delayed driver sync\n");
		return -ENODEV;
	}

	if (GetKeystone4pDriverPoints(disHdl, g_disProp->scr.disType, driverPoints) == 0) {
		UpdateKeystone4pDriverToProperty(driverPoints);
		ret = 0;
	}

	hudi_display_close(disHdl);
	return ret;
}

#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
static void Keystone4pDriverSyncGetWakeTime(struct timespec *ts, int delayMs)
{
	clock_gettime(CLOCK_REALTIME, ts);
	ts->tv_sec += delayMs / 1000;
	ts->tv_nsec += (delayMs % 1000) * 1000000L;
	if (ts->tv_nsec >= 1000000000L) {
		ts->tv_sec++;
		ts->tv_nsec -= 1000000000L;
	}
}

static void *Keystone4pDriverSyncThreadProc(void *arg)
{
	(void)arg;

	pthread_mutex_lock(&g_keystone4pSyncMutex);
	for (;;) {
		uint32_t waitSeq;

		while (g_keystone4pSyncRequestSeq == 0)
			pthread_cond_wait(&g_keystone4pSyncCond, &g_keystone4pSyncMutex);

		waitSeq = g_keystone4pSyncRequestSeq;
		for (;;) {
			struct timespec wakeTime;
			int rc;

			Keystone4pDriverSyncGetWakeTime(&wakeTime, KEYSTONE_4P_DRIVER_SYNC_DELAY_MS);
			rc = pthread_cond_timedwait(&g_keystone4pSyncCond, &g_keystone4pSyncMutex, &wakeTime);
			if (g_keystone4pSyncRequestSeq != waitSeq) {
				waitSeq = g_keystone4pSyncRequestSeq;
				continue;
			}
			if (rc == ETIMEDOUT)
				break;
		}

		pthread_mutex_unlock(&g_keystone4pSyncMutex);
		SyncKeystone4pDriverFromDriver();
		pthread_mutex_lock(&g_keystone4pSyncMutex);

		if (g_keystone4pSyncRequestSeq == waitSeq)
			g_keystone4pSyncRequestSeq = 0;
	}
}

static void StartKeystone4pDriverSyncThread(void)
{
	pthread_attr_t attr;

	if (g_keystone4pSyncThreadStarted)
		return;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&g_keystone4pSyncThread, &attr, Keystone4pDriverSyncThreadProc, NULL)) {
		printf("[Keystone4p] Failed to create debounce sync thread\n");
		pthread_attr_destroy(&attr);
		return;
	}
	pthread_attr_destroy(&attr);
	g_keystone4pSyncThreadStarted = true;
}

//Because the display engine may can not get keystone 4p parameters at once 
//after set keystone angle, so we create a task to get keysonte 4p parameters later(100ms)
static void ScheduleKeystone4pDriverSync(void)
{
	if (!g_keystone4pSyncThreadStarted)
		StartKeystone4pDriverSyncThread();

	pthread_mutex_lock(&g_keystone4pSyncMutex);
	if (g_keystone4pSyncRequestSeq == UINT32_MAX)
		g_keystone4pSyncRequestSeq = 1;
	else
		g_keystone4pSyncRequestSeq++;
	pthread_cond_signal(&g_keystone4pSyncCond);
	pthread_mutex_unlock(&g_keystone4pSyncMutex);
}
#endif

// Execute 4-point keystone correction
static int ExecuteSetKeystone4p(DisProperty *prop)
{
	// Check chip support
	if (HsvcGetChipId() != HSVC_CHIP_ID_HC17XX) {
		printf("[Keystone4p] Only supported on H17 series\n");
		return -ENOTSUP;
	}

	hudi_handle disHdl = NULL;
	dis_4p_keystone_info_t keystone4p = {0};
	int ret = 0;

	if (hudi_display_open(&disHdl) != 0) {
		printf("[Keystone4p] Failed to open display\n");
		return -ENODEV;
	}

	// Fill parameters
	keystone4p.distype = prop->scr.disType;
	keystone4p.enable[0] = 1;  // vcp0
	keystone4p.enable[1] = 1;  // vcp1
	keystone4p.enable[2] = 1;  // bg
	keystone4p.angle_mode = 0; // 4-point mode

	// Get transformed coordinates based on current flip mode
	float transformedPoints[4][2];
	GetTransformedKeystone4pPoints(prop->keystone4p.points, transformedPoints);

	// Set transformed 4-point coordinates
	for (int i = 0; i < 4; i++) {
		keystone4p.point_info.point_rect[i][0] = transformedPoints[i][0];
		keystone4p.point_info.point_rect[i][1] = transformedPoints[i][1];
	}

	// Call hudi interface
	ret = hudi_display_keystone_4p_set(disHdl, &keystone4p);
	if (ret != 0) {
		printf("[Keystone4p] hudi_display_keystone_4p_set failed: %d\n", ret);
	} else {
		UpdateKeystone4pDriverToProperty(transformedPoints);
	}

	hudi_display_close(disHdl);

	prop->keystone4p.mode = HSVC_KEYSTONE_4P_MODE_POINT;

	return ret;
}

// Execute angle-based keystone correction
static int ExecuteSetKeystoneAngle(DisProperty *prop)
{
	// Check chip support
	if (HsvcGetChipId() != HSVC_CHIP_ID_HC17XX) {
		printf("[Keystone4p] Angle only supported on H17 series\n");
		return -ENOTSUP;
	}

	hudi_handle disHdl = NULL;
	dis_4p_keystone_info_t keystoneAngle = {0};
	int ret = 0;

	if (hudi_display_open(&disHdl) != 0) {
		printf("[Keystone4p] Failed to open display\n");
		return -ENODEV;
	}

	// Fill parameters
	keystoneAngle.distype = prop->scr.disType;
	keystoneAngle.enable[0] = 1;
	keystoneAngle.enable[1] = 1;
	keystoneAngle.enable[2] = 1;
	keystoneAngle.angle_mode = 1;  // Angle mode

	// Get transformed angles based on current flip mode
	float transformedYaw, transformedPitch, transformedRoll;
	GetTransformedKeystoneAngle(
		prop->keystone4p.angle.yaw,
		prop->keystone4p.angle.pitch,
		prop->keystone4p.angle.roll,
		&transformedYaw,
		&transformedPitch,
		&transformedRoll
	);

	// Set transformed angle parameters
	keystoneAngle.angle_info.yaw = transformedYaw;
	keystoneAngle.angle_info.pitch = transformedPitch;
	keystoneAngle.angle_info.roll = transformedRoll;

	// Call hudi interface
	ret = hudi_display_keystone_angle_set(disHdl, &keystoneAngle);
	if (ret != 0) {
		printf("[Keystone4p] hudi_display_keystone_angle_set failed: %d\n", ret);
	} else if (prop->keystone4p.angle.yaw == 0.0f &&
		   prop->keystone4p.angle.pitch == 0.0f &&
		   prop->keystone4p.angle.roll == 0.0f) {
		UpdateZeroKeystone4pDriverToProperty();
#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
	} else {
		hudi_display_close(disHdl);
		ScheduleKeystone4pDriverSync();
	}
#else
	} else {
		float driverPoints[4][2];

		if (GetKeystone4pDriverPoints(disHdl, prop->scr.disType, driverPoints) == 0)
			UpdateKeystone4pDriverToProperty(driverPoints);
	}
	hudi_display_close(disHdl);
#endif
	
	prop->keystone4p.mode = HSVC_KEYSTONE_4P_MODE_ANGLE;

	return ret;
}

#define KEYSTONE4P_ADJUST_NO_CHANGE 1

// Adjust 4-point coordinates
static int AdjustKeystone4pPoint(DisProperty *prop, HsvcKeystone4pPoint point, HsvcKeystone4pDir direction)
{
	if (0.0 == prop->keystone4p.points[1][1] ||
		0.0 == prop->keystone4p.points[2][0] ||
		0.0 == prop->keystone4p.points[2][1] ||
		0.0 == prop->keystone4p.points[3][0] ) {
		printf("%s(), line:%d. keystone point parameter is wrong!\n", __func__, __LINE__);
		return -1;
	}

	float oldPoints[4][2];
	for (int i = 0; i < 4; i++) {
		oldPoints[i][0] = prop->keystone4p.points[i][0];
		oldPoints[i][1] = prop->keystone4p.points[i][1];
	}

	float *x = &prop->keystone4p.points[point][0];
	float *y = &prop->keystone4p.points[point][1];

	// Calculate adjustment step (integer percentage)
	float stepX;
	float stepY;
	if (0 == HSVC_KEYSTONE_4P_ADJUST_UINT) {
		stepX = prop->keystone4p.screenWidth * HSVC_KEYSTONE_4P_ADJUST_STEP / 100.0f;
		stepY = prop->keystone4p.screenHeight * HSVC_KEYSTONE_4P_ADJUST_STEP / 100.0f;
	} else {
		stepX = HSVC_KEYSTONE_4P_ADJUST_STEP;
		stepY = HSVC_KEYSTONE_4P_ADJUST_STEP;
	}

	// Calculate boundaries (minimum scale between adjacent points)
	float minScale = HSVC_KEYSTONE_4P_MIN_SCALE / 100.0f;
	float minWidth = prop->keystone4p.screenWidth * minScale;
	float minHeight = prop->keystone4p.screenHeight * minScale;

	// Adjust based on direction
	switch (direction) {
	case HSVC_KEYSTONE_DIR_UP:
		*y -= stepY;
		break;
	case HSVC_KEYSTONE_DIR_DOWN:
		*y += stepY;
		break;
	case HSVC_KEYSTONE_DIR_LEFT:
		*x -= stepX;
		break;
	case HSVC_KEYSTONE_DIR_RIGHT:
		*x += stepX;
		break;
	}

	// Boundary check (different for each corner point)
	switch (point) {
	case HSVC_KEYSTONE_POINT_TOP_LEFT:  // Top-left corner
		if (*x < 0) *x = 0;
		if (*x > prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_RIGHT][0] - minWidth)
			*x = prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_RIGHT][0] - minWidth;
		if (*y < 0) *y = 0;
		if (*y > prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_LEFT][1] - minHeight)
			*y = prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_LEFT][1] - minHeight;
		if (*x < 0) *x = 0;
		if (*y < 0) *y = 0;
		break;

	case HSVC_KEYSTONE_POINT_BOTTOM_LEFT:  // Bottom-left corner
		if (*x < 0) *x = 0;
		if (*x > prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_RIGHT][0] - minWidth)
			*x = prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_RIGHT][0] - minWidth;
		if (*y < prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_LEFT][1] + minHeight)
			*y = prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_LEFT][1] + minHeight;
		if (*y > prop->keystone4p.screenHeight)
			*y = prop->keystone4p.screenHeight;
		if (*x < 0) *x = 0;
		break;

	case HSVC_KEYSTONE_POINT_BOTTOM_RIGHT:  // Bottom-right corner
		if (*x < prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_LEFT][0] + minWidth)
			*x = prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_LEFT][0] + minWidth;
		if (*x > prop->keystone4p.screenWidth)
			*x = prop->keystone4p.screenWidth;
		if (*y < prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_RIGHT][1] + minHeight)
			*y = prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_RIGHT][1] + minHeight;
		if (*y > prop->keystone4p.screenHeight)
			*y = prop->keystone4p.screenHeight;
		break;

	case HSVC_KEYSTONE_POINT_TOP_RIGHT:  // Top-right corner
		if (*x < prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_LEFT][0] + minWidth)
			*x = prop->keystone4p.points[HSVC_KEYSTONE_POINT_TOP_LEFT][0] + minWidth;
		if (*x > prop->keystone4p.screenWidth)
			*x = prop->keystone4p.screenWidth;
		if (*y < 0) *y = 0;
		if (*y > prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_RIGHT][1] - minHeight)
			*y = prop->keystone4p.points[HSVC_KEYSTONE_POINT_BOTTOM_RIGHT][1] - minHeight;
		if (*y < 0) *y = 0;
		break;
	}

	for (int i = 0; i < 4; i++) {
		if (oldPoints[i][0] != prop->keystone4p.points[i][0] ||
			oldPoints[i][1] != prop->keystone4p.points[i][1]) {
			return 0;
		}
	}

	return KEYSTONE4P_ADJUST_NO_CHANGE;
}

// Calculate keystone 4p steps from current coordinates
static void CalculateKeystone4pSteps(DisProperty *prop)
{
	if (!prop || prop->keystone4p.screenWidth == 0 || prop->keystone4p.screenHeight == 0) {
		return;
	}

	float stepX = prop->keystone4p.screenWidth * HSVC_KEYSTONE_4P_ADJUST_STEP / 100.0f;
	float stepY = prop->keystone4p.screenHeight * HSVC_KEYSTONE_4P_ADJUST_STEP / 100.0f;

	if (stepX == 0 || stepY == 0) {
		return;
	}

	for (int i = 0; i < 4; i++) {
		float deltaX = prop->keystone4p.points[i][0] - prop->keystone4p.originalPoints[i][0];
		float deltaY = prop->keystone4p.points[i][1] - prop->keystone4p.originalPoints[i][1];

		// Calculate deviation steps (always >= 0)
		float stepsX = AbsFloat(deltaX) / stepX;
		float stepsY = AbsFloat(deltaY) / stepY;

		// Round to integer
		prop->keystone4p.steps[i][0] = RoundPositiveFloatToInt(stepsX);
		prop->keystone4p.steps[i][1] = RoundPositiveFloatToInt(stepsY);
	}
}

// Update steps after adjusting a specific point
static void UpdateStepsAfterAdjust(DisProperty *prop, HsvcKeystone4pPoint point, HsvcKeystone4pDir direction)
{
	if (!prop) {
		return;
	}

	// Update steps based on point position and direction
	switch (point) {
		case HSVC_KEYSTONE_POINT_TOP_LEFT: // Point A(0): right/down increases steps
			if (direction == HSVC_KEYSTONE_DIR_RIGHT)
				prop->keystone4p.steps[point][0]++;
			else if (direction == HSVC_KEYSTONE_DIR_LEFT && prop->keystone4p.steps[point][0] > 0)
				prop->keystone4p.steps[point][0]--;
			else if (direction == HSVC_KEYSTONE_DIR_DOWN)
				prop->keystone4p.steps[point][1]++;
			else if (direction == HSVC_KEYSTONE_DIR_UP && prop->keystone4p.steps[point][1] > 0)
				prop->keystone4p.steps[point][1]--;
			break;

		case HSVC_KEYSTONE_POINT_BOTTOM_LEFT: // Point B(1): right/up increases steps
			if (direction == HSVC_KEYSTONE_DIR_RIGHT)
				prop->keystone4p.steps[point][0]++;
			else if (direction == HSVC_KEYSTONE_DIR_LEFT && prop->keystone4p.steps[point][0] > 0)
				prop->keystone4p.steps[point][0]--;
			else if (direction == HSVC_KEYSTONE_DIR_UP)
				prop->keystone4p.steps[point][1]++;
			else if (direction == HSVC_KEYSTONE_DIR_DOWN && prop->keystone4p.steps[point][1] > 0)
				prop->keystone4p.steps[point][1]--;
			break;

		case HSVC_KEYSTONE_POINT_BOTTOM_RIGHT: // Point C(2): left/up increases steps
			if (direction == HSVC_KEYSTONE_DIR_LEFT)
				prop->keystone4p.steps[point][0]++;
			else if (direction == HSVC_KEYSTONE_DIR_RIGHT && prop->keystone4p.steps[point][0] > 0)
				prop->keystone4p.steps[point][0]--;
			else if (direction == HSVC_KEYSTONE_DIR_UP)
				prop->keystone4p.steps[point][1]++;
			else if (direction == HSVC_KEYSTONE_DIR_DOWN && prop->keystone4p.steps[point][1] > 0)
				prop->keystone4p.steps[point][1]--;
			break;

		case HSVC_KEYSTONE_POINT_TOP_RIGHT: // Point D(3): left/down increases steps
			if (direction == HSVC_KEYSTONE_DIR_LEFT)
				prop->keystone4p.steps[point][0]++;
			else if (direction == HSVC_KEYSTONE_DIR_RIGHT && prop->keystone4p.steps[point][0] > 0)
				prop->keystone4p.steps[point][0]--;
			else if (direction == HSVC_KEYSTONE_DIR_DOWN)
				prop->keystone4p.steps[point][1]++;
			else if (direction == HSVC_KEYSTONE_DIR_UP && prop->keystone4p.steps[point][1] > 0)
				prop->keystone4p.steps[point][1]--;
			break;
	}
}

// Publish keystone 4p steps to notify topic
static void PublishKeystone4pSteps(DisProperty *prop)
{
	if (!prop) {
		return;
	}

	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	HsvcDisplayMgrNotifyTopic notify = { 0 };
	notify.msgType = HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_4P;

	// Copy steps data
	for (int i = 0; i < 4; i++) {
		notify.keystoneSteps.steps[i][0] = prop->keystone4p.steps[i][0];
		notify.keystoneSteps.steps[i][1] = prop->keystone4p.steps[i][1];
	}

	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

// Keep current driver 4p result after flip changes, and refresh logical
// coordinates so boot restore can transform back to the same driver result.
static void SyncKeystone4pAfterFlip(DisProperty *prop)
{
#if ENABLE_KEYSTONE_4P_FLIP_TRANSFORM
	if (!prop || HsvcGetChipId() != HSVC_CHIP_ID_HC17XX)
		return;

	if (prop->keystone4p.mode != HSVC_KEYSTONE_4P_MODE_POINT &&
		prop->keystone4p.mode != HSVC_KEYSTONE_4P_MODE_ANGLE)
		return;
		
  #if 1 //The keystone 4p display is unaffected by flipping
	ReGetKeystone4pFromDriver(prop);
	CalculateKeystone4pSteps(prop);
	prop->keystone4p.mode = HSVC_KEYSTONE_4P_MODE_POINT;
	UpdateKeystone4pParamToProperty(prop);
	PublishKeystone4pSteps(prop);
	printf("[Keystone4p] Synced logical coordinates after flip mode change\n");
  #else
    //The keystone 4p display refreshed by flipping
	if (prop->keystone4p.mode == HSVC_KEYSTONE_4P_MODE_POINT) {
		ExecuteSetKeystone4p(prop);
		printf("[Keystone4p] Re-applied after flip mode change\n");
	} else if (prop->keystone4p.mode == HSVC_KEYSTONE_4P_MODE_ANGLE) {
		ExecuteSetKeystoneAngle(prop);
		printf("[KeystoneAngle] Re-applied after flip mode change\n");
	}
  #endif
#endif
}

// Publish keystone angle to notify topic (convert float to int)
static void PublishKeystoneAngle(DisProperty *prop)
{
	if (!prop) {
		return;
	}

	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	HsvcDisplayMgrNotifyTopic notify = { 0 };
	notify.msgType = HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_ANGLE;

	// Convert float angles to integers (multiply by 100)
	notify.keystoneAngle.yaw = (int)(prop->keystone4p.angle.yaw * 100);
	notify.keystoneAngle.pitch = (int)(prop->keystone4p.angle.pitch * 100);
	notify.keystoneAngle.roll = (int)(prop->keystone4p.angle.roll * 100);

	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

// Reset 4-point keystone correction
static int ResetKeystone4p(DisProperty *prop)
{
	// Restore to original screen coordinates
	for (int i = 0; i < 4; i++) {
		prop->keystone4p.points[i][0] = prop->keystone4p.originalPoints[i][0];
		prop->keystone4p.points[i][1] = prop->keystone4p.originalPoints[i][1];
		// Reset steps to 0
		prop->keystone4p.steps[i][0] = 0;
		prop->keystone4p.steps[i][1] = 0;
	}

	//reset keystone angle
	prop->keystone4p.angle.yaw = 0;
	prop->keystone4p.angle.pitch = 0;
	prop->keystone4p.angle.roll = 0;

	int ret = ExecuteSetKeystone4p(prop);

	// Publish reset steps
	if (ret == 0) {
		PublishKeystone4pSteps(prop);
		UpdateZeroKeystone4pDriverToProperty();
	}

	return ret;
}

// Initialize 4p/angle keystone correction (called on boot)
static void InitKeystone4pOnBoot(DisProperty *prop)
{
	// Initialize screen information
	InitKeystone4pScreenInfo(prop);

	// Load parameters from Property
	LoadKeystone4pParamFromProperty(prop);

#if 0
	bool allZero = true;
	for (int i = 0; i < 4; i++) {
		if (prop->keystone4p.points[i][0] != 0 || prop->keystone4p.points[i][1] != 0) {
			allZero = false;
			break;
		}
	}

	if (!allZero) {
		ExecuteSetKeystone4p(prop);
	} else {
		// Initialize to original coordinates
		for (int i = 0; i < 4; i++) {
			prop->keystone4p.points[i][0] = prop->keystone4p.originalPoints[i][0];
			prop->keystone4p.points[i][1] = prop->keystone4p.originalPoints[i][1];
		}
	}

#else
	// Initialize based on mode
	switch (prop->keystone4p.mode) {
	case HSVC_KEYSTONE_4P_MODE_POINT: {
		// Check if all coordinates are zero
		bool allZero = true;
		for (int i = 0; i < 4; i++) {
			if (prop->keystone4p.points[i][0] != 0 || prop->keystone4p.points[i][1] != 0) {
				allZero = false;
				break;
			}
		}

		if (!allZero) {
			printf("Init keystone 4p from property\n");
			// Calculate steps from saved coordinates
			CalculateKeystone4pSteps(prop);
			ExecuteSetKeystone4p(prop);
		} else {
			printf("Keystone 4p all zero, skip initialization\n");
			// Initialize to original coordinates
			for (int i = 0; i < 4; i++) {
				prop->keystone4p.points[i][0] = prop->keystone4p.originalPoints[i][0];
				prop->keystone4p.points[i][1] = prop->keystone4p.originalPoints[i][1];
				prop->keystone4p.steps[i][0] = 0;
				prop->keystone4p.steps[i][1] = 0;
			}
		}
		break;
	}

	case HSVC_KEYSTONE_4P_MODE_ANGLE:
	case HSVC_KEYSTONE_4P_MODE_AUTO: {
		// Check if all angles are zero
		if (prop->keystone4p.angle.yaw != 0 ||
		    prop->keystone4p.angle.pitch != 0 ||
		    prop->keystone4p.angle.roll != 0) {
			printf("Init keystone angle from property: yaw=%.1f, pitch=%.1f, roll=%.1f\n",
			       prop->keystone4p.angle.yaw,
			       prop->keystone4p.angle.pitch,
			       prop->keystone4p.angle.roll);
			ExecuteSetKeystoneAngle(prop);
		} else {
			printf("Keystone angle all zero, skip initialization\n");
		}
		break;
	}

	default:
		printf("Unknown keystone mode: %d, skip initialization\n", prop->keystone4p.mode);
		// Default to 4-point mode with original coordinates
		prop->keystone4p.mode = HSVC_KEYSTONE_4P_MODE_POINT;
		for (int i = 0; i < 4; i++) {
			prop->keystone4p.points[i][0] = prop->keystone4p.originalPoints[i][0];
			prop->keystone4p.points[i][1] = prop->keystone4p.originalPoints[i][1];
		}
		break;
	}
#endif

}

static int SetKeystone(DisProperty *prop)
{
	if (prop == NULL)
		return -EINVAL;
	struct dis_keystone_param keystone;
	memset(&keystone, 0, sizeof(keystone));
	keystone.distype = prop->scr.disType;
	keystone.info.enable = 1;
	keystone.info.bg_enable = 0;
	keystone.info.width_up = prop->keystone.topWidth;
	keystone.info.width_down = prop->keystone.bottomWidth;

	int setDisFirst = 1;
	if ((int16_t)prop->keystone.topWidthBk != -1) {
		if (prop->keystone.topWidth > prop->keystone.topWidthBk ||
			prop->keystone.bottomWidth > prop->keystone.bottomWidthBk)
			setDisFirst = 0;
	}
	if (setDisFirst) {
		ExecuteSetKeystoneParam(&keystone);
		//wait for DIS keystone takes effect
		usleep(60*1000);

		SetFbViewportScale(prop);
	} else {
		//Get keystone parameters(height) for OSD(UI)
		keystone.info.enable = 0;
		ExecuteSetKeystoneParam(&keystone);

		SetFbViewportScale(prop);

		//DE keystone takes effect
		keystone.info.enable = 1;
		ExecuteSetKeystoneParam(&keystone);
	}
	prop->keystone.topWidthBk = prop->keystone.topWidth;
	prop->keystone.bottomWidthBk = prop->keystone.bottomWidth;

	return 0;
}

static int PublishAspectZoomInfo(const dis_zoom_t *zoomInfo, const HsvcAspectInfo *aspectMode)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	HsvcDisplayMgrNotifyTopic notify = { 0 };
	notify.msgType = HSVC_DISPLAYMGR_MSG_SET_PLAYER_ZOOM;
	dis_zoom_t_to_HsvcZoomInfo(zoomInfo, &notify.zoomInfo);
	notify.aspectMode = *aspectMode;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int RequestAvSetRect(const dis_zoom_t *zoomInfo, const HsvcAspectInfo *aspectMode)
{
	Request request = { 0 };
	request.msgId = HSVC_AV_MSG_SET_RECT;
	request.data = (void *)zoomInfo;
	Identity avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
	return SAMGR_SendRequestSync((const Identity *)&avId, &request, NULL);
}

static int ExecuteSetAspectZoom(const dis_zoom_t *zoomInfo, const HsvcAspectInfo *aspectMode)
{
	ExecuteSetAspect(aspectMode);
	ExecuteSetDisZoom(zoomInfo);
}

static int SetPlayerZoom(DisProperty *prop, int (*executeMethod)(const dis_zoom_t *zoomInfo, const HsvcAspectInfo *aspectMode))
{
	if (prop == NULL)
		return -EINVAL;
	if (prop->presetMode == HSVC_DIS_PRESET_MODE_CAST_PLAYER)
		return 0;
	float ratio = prop->av.ratio;
	float zoomFactor = prop->av.zoomFactor;
	bool autoAspect = !prop->av.ratioCustom && prop->av.aspect == DIS_TV_AUTO;
	HsvcAspectInfo aspectInfo = {
		.disType = prop->scr.disType == DIS_TYPE_UHD ? HSVC_DIS_TYPE_UHD : HSVC_DIS_TYPE_HD,
		.disLayer = prop->scr.disLayer == DIS_LAYER_AUXP ? HSVC_DIS_LAYER_AUXP : HSVC_DIS_LAYER_MAIN,
		.tvMode = prop->av.aspect == DIS_TV_AUTO ? DIS_TV_16_9 : prop->av.aspect,
		/*
		 * PILLBOX is safe before the real media ratio is known because the
		 * display engine keeps the whole picture and adds bars. After a real
		 * non-screen media ratio is detected, stay in NORMAL_SCALE so that
		 * src/dst rectangles drive zooming explicitly.
		 */
		.disMode = autoAspect && zoomFactor <= 1.0f && !prop->av.autoNormalScaleReady
			? DIS_PILLBOX : DIS_NORMAL_SCALE,
		.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY,
	};

	dis_zoom_t zoomInfo = {
		.distype = prop->scr.disType,
		.layer = prop->scr.disLayer,
		.active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY,
		.src_area = prop->sysDis.srcRect,
		.dst_area = prop->sysDis.dstRect
	};
	if (autoAspect && (!isApproximatelyTarget(zoomFactor, 1.0f) || prop->av.autoNormalScaleReady)) {
		ratio = GetMpRatio(prop);
		if (prop->sysDis.dstRect.w != 0 && prop->sysDis.dstRect.h != 0) {
			float curRatio = prop->sysDis.dstRect.w / (float)prop->sysDis.dstRect.h;
			if (ratio > 0.0f && AbsFloat(ratio - curRatio) >= 0.01f && !prop->av.autoNormalScaleReady)
				prop->av.autoNormalScaleReady = true;
		}
	}

	int rc = CalculateZoomArea(&zoomInfo.src_area, &zoomInfo.dst_area, zoomFactor, ratio);
	if (rc == CAL_PARAM_ERROR) {
		printf("[%s:%d: warning] width or height should not be 0.\r\n", __func__, __LINE__);
		return -1;
	}
	if (prop->av.ratioCustom && prop->sysDis.aspect == DIS_TV_4_3)
		zoomInfo.dst_area.w = zoomInfo.dst_area.w * 3 / 4;
	SetRectAlign(&zoomInfo.src_area, prop->sysDis.srcRectOri, ALIGN_CENTER_OFFSET_FACTOR, ALIGN_CENTER_OFFSET_FACTOR);
	SetRectAlign(&zoomInfo.dst_area, prop->sysDis.dstRect, prop->av.xOffsetFactor, prop->av.yOffsetFactor);
	if (prop->sysDis.aspect != DIS_TV_AUTO) {
		float screenRatio = ScreenIsVertical(prop) ? prop->scr.area.h / (float)prop->scr.area.w : prop->scr.area.w / (float)prop->scr.area.h;
		float sysRatio = DisTvModeToRatio(prop->sysDis.aspect);
		ConvertRealAreaToLogicalArea(&zoomInfo.dst_area, screenRatio, sysRatio, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h);
	}
	if (ScreenIsVertical(prop)) {
		ConvertVerticalDisArea(&zoomInfo.src_area, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h, prop->scr.initRotate);
		ConvertVerticalDisArea(&zoomInfo.dst_area, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h, prop->scr.initRotate);
	}

	ZoomMoveInit(prop, &zoomInfo);
	if (executeMethod) {
		amend_dis_area(&zoomInfo.dst_area);
		executeMethod(&zoomInfo, &aspectInfo);
	}
	return 0;
}

static int SetSystemZoom(DisProperty *prop, int (*executeMethod)(const dis_zoom_t *zoomInfo))
{
	if (prop == NULL)
		return -EINVAL;
	prop->sysDis.srcRect = prop->sysDis.srcRectOri;
	prop->sysDis.dstRect = prop->sysDis.srcRectOri;

	float zoomFactor = prop->sysDis.zoomFactor;
	float ratio = DisTvModeToRatio(prop->sysDis.aspect);

	int rc = CalculateZoomArea(&prop->sysDis.srcRect, &prop->sysDis.dstRect, zoomFactor, ratio);
	if (rc == CAL_PARAM_ERROR) {
		printf("[%s:%d: warning] width or height should not be 0.\r\n", __func__, __LINE__);
		return -1;
	}
	SetRectAlign(&prop->sysDis.srcRect, prop->sysDis.srcRectOri, ALIGN_CENTER_OFFSET_FACTOR, ALIGN_CENTER_OFFSET_FACTOR);
	SetRectAlign(&prop->sysDis.dstRect, prop->sysDis.srcRectOri, ALIGN_CENTER_OFFSET_FACTOR, ALIGN_CENTER_OFFSET_FACTOR);
	prop->sysDis.dstRectLogical = prop->sysDis.dstRect;
	if (prop->sysDis.aspect != DIS_TV_AUTO) {
		float screenRatio = ScreenIsVertical(prop) ? prop->scr.area.h / (float)prop->scr.area.w : prop->scr.area.w / (float)prop->scr.area.h;
		float sysRatio = DisTvModeToRatio(prop->sysDis.aspect);
		ConvertRealAreaToLogicalArea(&prop->sysDis.dstRectLogical, screenRatio, sysRatio, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h);
	}
	SetFbViewportScale(prop);

	dis_zoom_t zoomInfo = {
		.distype = prop->scr.disType,
		.layer = prop->scr.disLayer,
		.active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY,
		.src_area = prop->sysDis.srcRect,
		.dst_area = prop->sysDis.dstRectLogical
	};
	if (ScreenIsVertical(prop)) {
		ConvertVerticalDisArea(&zoomInfo.src_area, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h, prop->scr.initRotate);
		ConvertVerticalDisArea(&zoomInfo.dst_area, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h, prop->scr.initRotate);
	}

	//Save the converted zoom parameters,
	//so that bootloader can show logo with it
	DisParam DisZoom = prop->sysDis;
	DisZoom.dstRect = zoomInfo.dst_area;
	SaveSystemScaleParam(&DisZoom);

	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	HsvcDisplayMgrNotifyTopic notify = { 0 };
	notify.msgType = HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM;
	dis_zoom_t_to_HsvcZoomInfo(&zoomInfo, &notify.zoomInfo);
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	if (executeMethod)
		executeMethod(&zoomInfo);
	return 0;
}

static int SetPlayerArea(DisProperty *prop, const HsvcDisAreaParam *param, dis_area_t *area)
{
	ConvertAreaToMetadata(&param->disArea, param->maxWidth, param->maxHeight,
		&prop->av.zoomFactor, &prop->av.ratio, &prop->av.xOffsetFactor, &prop->av.yOffsetFactor);

	dis_area_t srcRect = prop->sysDis.srcRect;
	dis_area_t dstRect = prop->sysDis.dstRect;
	float ratio = prop->av.ratio;
	float zoomFactor = prop->av.zoomFactor;
	int rc = CalculateZoomArea(&srcRect, &dstRect, zoomFactor, ratio);
	if (rc == CAL_PARAM_ERROR) {
		printf("[%s:%d: warning] width or height should not be 0.\r\n", __func__, __LINE__);
		return -1;
	}
	if (prop->sysDis.aspect == DIS_TV_4_3)
		dstRect.w = dstRect.w * 3 / 4;
	prop->av.ratioCustom = true;
	SetRectAlign(&dstRect, prop->sysDis.dstRect, prop->av.xOffsetFactor, prop->av.yOffsetFactor);
	if (prop->sysDis.aspect != DIS_TV_AUTO) {
		float screenRatio = ScreenIsVertical(prop) ? prop->scr.area.h / (float)prop->scr.area.w : prop->scr.area.w / (float)prop->scr.area.h;
		float sysRatio = DisTvModeToRatio(prop->sysDis.aspect);
		ConvertRealAreaToLogicalArea(&dstRect, screenRatio, sysRatio, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h);
	}
	if (ScreenIsVertical(prop))
		ConvertVerticalDisArea(&dstRect, prop->sysDis.srcRectOri.w, prop->sysDis.srcRectOri.h, prop->scr.initRotate);
	*area = dstRect;

	HsvcAspectInfo aspectInfo = {
		.disType = prop->scr.disType == DIS_TYPE_UHD ? HSVC_DIS_TYPE_UHD : HSVC_DIS_TYPE_HD,
		.disLayer = prop->scr.disLayer == DIS_LAYER_AUXP ? HSVC_DIS_LAYER_AUXP : HSVC_DIS_LAYER_MAIN,
		.tvMode = DIS_TV_16_9,
		.disMode = DIS_NORMAL_SCALE,
		.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY,
	};
	dis_zoom_t zoomInfo = {
		.distype = prop->scr.disType,
		.layer = prop->scr.disLayer,
		.active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY,
		.src_area = srcRect,
		.dst_area = dstRect,
	};
	PublishAspectZoomInfo(&zoomInfo, &aspectInfo);
	ExecuteSetAspect(&aspectInfo);
	return 0;
}

static int AdjustRectByFlipParam(DisProperty *prop, HsvcDisplayMgrFlipParam lastParam)
{
	bool isRotateChange180 = (prop->flipParam.disRotateMode - lastParam.disRotateMode + 4) % 4 == 2;
	bool isHorizontalMirrorChange = prop->flipParam.horizontalMirror ^ lastParam.horizontalMirror;
	dis_area_t disArea;

	ExecuteGetDisplayArea(prop->scr.disType, &disArea);
	uint16_t fullW = prop->scr.area.w;
	uint16_t fullH = prop->scr.area.h;
	if (ScreenIsVertical(prop)) {
		Swap(&fullW, &fullH);
		Swap(&disArea.w, &disArea.h);
	}
	// x非居中状态下，针对横屏：旋转180度或水平翻转二者仅生效其一，针对竖屏：旋转180度的情况，需调整x坐标
	if (!isApproximatelyTarget(prop->av.xOffsetFactor, ALIGN_CENTER_OFFSET_FACTOR)) {
		if (!ScreenIsVertical(prop) && (isRotateChange180 ^ isHorizontalMirrorChange)
			|| ScreenIsVertical(prop) && isRotateChange180)
			prop->av.xOffsetFactor = 1.0f - prop->av.xOffsetFactor - disArea.w / (float)fullW;
	}
	// y非居中状态下，针对横屏：旋转180度，针对竖屏：旋转180度或水平翻转二者仅生效其一的情况，需调整y坐标
	if (!isApproximatelyTarget(prop->av.yOffsetFactor, ALIGN_CENTER_OFFSET_FACTOR)) {
		if (!ScreenIsVertical(prop) && isRotateChange180
			|| ScreenIsVertical(prop) && (isRotateChange180 ^ isHorizontalMirrorChange))
			prop->av.yOffsetFactor = 1.0f - prop->av.yOffsetFactor - disArea.h / (float)fullH;
	}

	return SetPlayerZoom(g_disProp, RequestAvSetRect);
}

static int SetFbEnhance(dis_video_enhance_e enhanceType, unsigned int value)
{
	int fd = -1;
	int rc = 0;

	do {
		fd = open("/dev/fb0" , O_RDWR);
		if (fd < 0) {
			printf("open /dev/fb0 failed, ret=%d\n", fd);
			rc = -ENODEV;
			break;
	    }

		hcfb_enhance_t eh = {0};
		rc = ioctl(fd, HCFBIOGET_ENHANCE, &eh);
		if (rc) {
			printf("%s:%d: warning: HCFBIOGET_ENHANCE failed\n", __func__, __LINE__);
			break;
		}

		switch (enhanceType) {
		case DIS_VIDEO_ENHANCE_CONTRAST:
			eh.contrast = (int)value;
			break;
		case DIS_VIDEO_ENHANCE_BRIGHTNESS:
			eh.brightness = (int)value;
			break;
		case DIS_VIDEO_ENHANCE_SATURATION:
			eh.saturation = (int)value;
			break;
		case DIS_VIDEO_ENHANCE_SHARPNESS:
			eh.sharpness = (int)value;
			break;
		case DIS_VIDEO_ENHANCE_HUE:
			eh.hue = (int)value;
			break;
		default:
			rc = -1;
			break;
		}
		if (rc)
			break;

		rc = ioctl(fd, HCFBIOSET_ENHANCE, &eh);
		if (rc) {
			printf("%s:%d: warning: HCFBIOSET_ENHANCE failed\n", __func__, __LINE__);
			break;
		}
	} while (0);

	if (fd > 0)
		close(fd);

	return rc;
}

static int SetDisplayEnhance(dis_video_enhance_e enhanceType, unsigned int value)
{
	hudi_handle handle;
	SetFbEnhance(enhanceType, value);

	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_video_enhance_t enhance_args = {0,};
	enhance_args.distype = DIS_TYPE_HD;
	enhance_args.enhance.enhance_type = enhanceType;
	enhance_args.enhance.grade = (uint16_t)value;

	int rc = -1;
	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode ||
		HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_disProp->disSetting.disMode) {
		//Set all displays
		enhance_args.distype = DIS_TYPE_HD;
		rc = hudi_display_enhance_set(handle, &enhance_args);
		enhance_args.distype = DIS_TYPE_UHD;
		rc |= hudi_display_enhance_set(handle, &enhance_args);
	} else {
		enhance_args.distype = DIS_TYPE_HD;
		rc = hudi_display_enhance_set(handle, &enhance_args);
	}

	hudi_display_close(handle);
	return rc;
}

static int SetDisplayBacklight(unsigned int value)
{
	int lvds_fd;
	int ret = -1;
	hudi_handle handle = NULL;
	hudi_backlight_info_t bl_dev_info = {0};

	ret = hudi_backlight_open(&handle);
	if (!ret && handle) {
		hudi_backlight_info_get(handle, &bl_dev_info);
		bl_dev_info.brightness_value = value;
		hudi_backlight_info_set(handle, &bl_dev_info);
		hudi_backlight_close(handle);
	}

	ret = hudi_lvds_open(&handle);
	if (!ret && handle) {
		hudi_lvds_pwm_backlight_set(handle, value);
		hudi_lvds_gpio_backlight_set(handle, value);
		hudi_lvds_close(handle);
	}

	if (value != 0)
		g_disProp->lastBacklightValue = value;

	return ret;
}
static int SetDisplayVcom(unsigned int value)
{
	char path[64] = { 0 };
	int fd;
	int id = 5;
	uint32_t period_ns, duty_ns, polarity;
	struct pwm_info_s info = { 0 };

	// 1. 参数范围检查
	if (value > 100) {
		printf("VCOM value out of range, clamp to 100\n");
		value = 1;
	}
	period_ns = 1000000;
	duty_ns = 500000;
	polarity = 0;
	duty_ns = value * period_ns / 100;
	sprintf(path, "/dev/pwm%d", id);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", path);
		return 0;
	}

	info.polarity = polarity;
	info.period_ns = period_ns;
	info.duty_ns = duty_ns;
	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);

	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("PWM%d started, duty=%u%%\n", id, value); // 4. 改进打印信息

	return 0;
}
//1:on 0:off
static void SetDisplayBacklightOnOff(bool onoff)
{
	if (onoff)
		SetDisplayBacklight(g_disProp->lastBacklightValue);
	else
		SetDisplayBacklight(0);

	Identity btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_BT_MSG_SET_BACKLIGHT_ONOFF,
		.data = (void *)onoff,
	};
	SAMGR_SendRequest((const Identity *)&btId, &request, NULL);

}

//1:on 0:off
static void SetDisplaySetLcdPower(bool onoff)
{
	hudi_handle handle = NULL;
	int ret = -1;

	ret = hudi_lcd_open(&handle);
	if (!ret && handle) {
		hudi_lcd_gpio_power_set(handle, onoff);
		hudi_lcd_close(handle);
	}

	ret = hudi_lvds_open(&handle);
	if (!ret && handle) {
		hudi_lvds_gpio_power_set(handle, onoff);
		hudi_lvds_close(handle);
	}

}

static void EnterStandby(void *param)
{
	(void)param;

	SetDisplayBacklightOnOff(false);
	SetDisplaySetLcdPower(false);
	ExecuteSetOsdOnoff(0);
	ExecuteSetDisplayOnoff(g_disProp->scr.disType, g_disProp->scr.disLayer, 0);

	hudi_handle handle;
	if (0 == hudi_display_open(&handle)) {
		dis_type_e disType = g_disProp->scr.disType == HSVC_DIS_TYPE_HD ? DIS_TYPE_HD : DIS_TYPE_UHD;
		hudi_display_suspend(handle, disType);
		hudi_display_close(handle);
	}
}

static void SetDisplayLayerOrder(HsvcDisplayLayerOrder* order)
{
	if (!order) return -ENODEV;

	hudi_handle handle;

	if (hudi_display_open(&handle))
		return -ENODEV;

	dis_layer_blend_order_t layer_args;
	if (order->disType == HSVC_DIS_TYPE_HD) {
		layer_args.distype = DIS_TYPE_HD;
	} else if (order->disType == HSVC_DIS_TYPE_UHD) {
		layer_args.distype = DIS_TYPE_UHD;
	} else if (order->disType == HSVC_DIS_TYPE_SD) {
		layer_args.distype = DIS_TYPE_SD;
	}

	layer_args.main_layer = order->main_layer;
	layer_args.auxp_layer = order->auxp_layer;
	layer_args.gmas_layer = order->gmas_layer;
	layer_args.gmaf_layer = order->gmaf_layer;

	hudi_display_layer_order_set(handle, &layer_args);
}

static void GetDisplayPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	switch (msgId) {
	case HSVC_PROPERTY_MSG_GET_DISPLAY_CONTRAST:
		g_disProp->contrast = (unsigned int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_BRIGHTNESS:
		g_disProp->brightness = (unsigned int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR:
		g_disProp->color = (unsigned int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SHARPNESS:
		g_disProp->sharpness = (unsigned int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_HUE:
		g_disProp->hue = (unsigned int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_SYSTEM_FLIP_MODE:
		g_disProp->flipParam.flipMode = (int)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_DISTYPE:
		//use UI1 multi display setting
		//g_disProp->scr.disType = (dis_type_e)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_DISLAYER:
		//use UI1 multi display setting
		//g_disProp->scr.disLayer = (dis_type_e)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SYSDISASPECT:
		g_disProp->sysDis.aspect = (dis_tv_mode_e)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_SYSZOOMFACTOR:
		g_disProp->sysDis.zoomFactor = *(float *)&response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_AVASPECT:
		g_disProp->av.aspect = (dis_tv_mode_e)response->data;
		g_disProp->av.ratio = DisTvModeToRatio(g_disProp->av.aspect);
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_TOP:
		g_disProp->keystone.topWidth = (uint16_t)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_BOTTOM:
		g_disProp->keystone.bottomWidth = (uint16_t)response->data;
		break;
	case HSVC_PROPERTY_MSG_GET_DISPLAY_PQ_ONOFF:
		g_disProp->factoryParam.pqOnOff = (int)response->data;
		break;
	default:
		break;
	}
}

static void DisplayPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;

	int16 msgType = notify->msgType;
	switch (msgType) {
	case HSVC_PROPERTY_MSG_SET_DISPLAY_CONTRAST:
		SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)notify->value);
		g_disProp->contrast = (unsigned char)(notify->value);
		break;
	case HSVC_PROPERTY_MSG_SET_DISPLAY_BRIGHTNESS:
		SetDisplayEnhance(DIS_VIDEO_ENHANCE_BRIGHTNESS, (unsigned int)notify->value);
		g_disProp->brightness = (unsigned char)(notify->value);
		break;
	case HSVC_PROPERTY_MSG_SET_DISPLAY_COLOR:
		SetDisplayEnhance(DIS_VIDEO_ENHANCE_SATURATION, (unsigned int)notify->value);
		g_disProp->color = (unsigned char)(notify->value);
		break;
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SHARPNESS: {
		if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
			HsvcPqIndex pqIndex;
			pqIndex.disType = g_disProp->pqDisType;
			pqIndex.index = (uint32)notify->value;
			SetDisplaySharpnessIndex(&pqIndex);
		} else {
			SetDisplayEnhance(DIS_VIDEO_ENHANCE_SHARPNESS, (unsigned int)notify->value);
		}
		g_disProp->sharpness = (unsigned char)(notify->value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_HUE:
		SetDisplayEnhance(DIS_VIDEO_ENHANCE_HUE, (unsigned int)notify->value);
		g_disProp->hue = (unsigned char)(notify->value);
		break;
	case HSVC_PROPERTY_MSG_SET_SYSTEM_FLIP_MODE: {
		g_disProp->flipParam.flipMode = (int)(notify->value);
		HsvcDisplayMgrFlipParam lastFlipParam = g_disProp->flipParam;
		ConvertSystemFlipMode(&g_disProp->flipParam, 0);
		AdjustRectByFlipParam(g_disProp, lastFlipParam);

		g_disProp->flipParam2.flipMode = (int)(notify->value);
		ConvertSystemFlipMode(&g_disProp->flipParam2, 1);

		// Keep current driver keystone and refresh logical coordinates for boot restore.
		SyncKeystone4pAfterFlip(g_disProp);

		Topic disTopic = TOPIC_HSVC_DISPLAY_NOTIFY;
		HsvcDisplayMgrNotifyTopic notify;
		notify.msgType = HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM;
		notify.flipInfo.params[0] = g_disProp->flipParam;
		notify.flipInfo.params[1] = g_disProp->flipParam2;
		SAMGR_Publish(&disTopic, (uint8_t *)&notify, sizeof(notify));
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SYSDISASPECT: {
		g_disProp->sysDis.aspect = (dis_tv_mode_e)notify->value;
		SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_SYSZOOMFACTOR: {
		g_disProp->sysDis.zoomFactor = *(float *)&notify->value;
		SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_AVASPECT: {
		g_disProp->av.aspect = (dis_tv_mode_e)notify->value;
		g_disProp->av.ratio = DisTvModeToRatio(g_disProp->av.aspect);
		g_disProp->av.autoNormalScaleReady = false;
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		break;
	}
	case HSVC_PROPERTY_MSG_RESET_SYSTEM_SCALE: {
		g_disProp->sysDis.aspect = DIS_TV_AUTO;
		g_disProp->sysDis.zoomFactor = 1.0f;
		SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_PQ_ONOFF: {
		SetDisplayPqEnable(notify->value);
		g_disProp->factoryParam.pqOnOff = notify->value;
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_DYN_CONTRAST_ONOFF: {
		SetDynContrastEnable(notify->value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_CONTRAST: {
		SetFactoryVenhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)notify->factoryVideoParma.value);
		g_disProp->factoryParam.videoParam[notify->factoryVideoParma.channel].contrast = (unsigned char)(notify->factoryVideoParma.value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_BRIGHTNESS: {
		SetFactoryVenhance(DIS_VIDEO_ENHANCE_BRIGHTNESS, (unsigned int)notify->factoryVideoParma.value);
		g_disProp->factoryParam.videoParam[notify->factoryVideoParma.channel].brightness = (unsigned char)(notify->factoryVideoParma.value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_COLOR: {
		SetFactoryVenhance(DIS_VIDEO_ENHANCE_SATURATION, (unsigned int)notify->factoryVideoParma.value);
		g_disProp->factoryParam.videoParam[notify->factoryVideoParma.channel].color = (unsigned char)(notify->factoryVideoParma.value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_SHARPNESS: {
		SetFactoryVenhance(DIS_VIDEO_ENHANCE_SHARPNESS, (unsigned int)notify->factoryVideoParma.value);
		g_disProp->factoryParam.videoParam[notify->factoryVideoParma.channel].sharpness = (unsigned char)(notify->factoryVideoParma.value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_HUE: {
		SetFactoryVenhance(DIS_VIDEO_ENHANCE_HUE, (unsigned int)notify->factoryVideoParma.value);
		g_disProp->factoryParam.videoParam[notify->factoryVideoParma.channel].hue = (unsigned char)(notify->factoryVideoParma.value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_AEF: {
		REG32_SET_FIELD2(0xb8800180,8,8,(int)notify->value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_SCREEN: {
		break;
	}
	case HSVC_PROPERTY_MSG_SET_LCD_PWM_BLIGHT: {
		SetDisplayBacklight((unsigned int)notify->value);
		break;
	}
	case HSVC_PROPERTY_MSG_SET_LCD_VCOM: {
		SetDisplayVcom((unsigned int)notify->value);
		break;
	}
	default:
		break;
	}
}

static void DisplayAvNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{

}

static void HdmiTxNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcHdmiTxNotifyTopic *notify = (HsvcHdmiTxNotifyTopic *)request->data;

	if (notify->msgType == HSVC_HDMITX_MSG_SET_TV_MODE) {
		hudi_handle handle = NULL;
		if (hudi_display_open(&handle))
			return;

		dis_type_e disType = (dis_type_e)notify->value;
		dis_area_t disArea = { 0, };
		if (!hudi_display_screen_info_get(handle, disType, &disArea)) {
			if (disArea.w != g_disProp->scr.area.w) {
				g_disProp->keystone.topWidth = g_disProp->keystone.topWidth
					* disArea.w /g_disProp->scr.area.w;

				g_disProp->keystone.bottomWidth = g_disProp->keystone.bottomWidth
					* disArea.w /g_disProp->scr.area.w;

				// Only save for non-H17 series (H17 uses 4p keystone)
				if (HsvcGetChipId() != HSVC_CHIP_ID_HC17XX) {
					SaveKeystoneParam(g_disProp->keystone.topWidth, g_disProp->keystone.bottomWidth);
				}
			}
			SetDisplayScale();
		}

		hudi_display_close(handle);
	}
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_DISPLAYMGR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	g_propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	if (InitDisplayProperty())
		return FALSE;

	Topic disTopic = TOPIC_HSVC_DISPLAY_NOTIFY;
	SAMGR_AddTopic(&disTopic);

	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = DisplayPropertyNotifyCallback };
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	if (SAMGR_SubscribeTopic(&topic, &c1)) {
		printf("display_mgr.c: %s(), line:%d, SubscribeTopic fail!\n", __func__, __LINE__);
	}

	topic = TOPIC_HSVC_AV_NOTIFY;
	c1.Notify = DisplayAvNotifyCallback;
	SAMGR_SubscribeTopic(&topic, &c1);

	topic = TOPIC_HSVC_HDMITX_NOTIFY;
	c1.Notify = HdmiTxNotifyCallback;
	SAMGR_SubscribeTopic(&topic, &c1);

	// Use UI1 multi display setting for framebuffer zoom.
	// 2K/4k display use same 1920x1080 for zoom.
	GetMultiDisSetting(MULTI_DIS_UI1, &g_disProp->disSetting);
	g_disProp->scr.disType = g_disProp->disSetting.disType;
	g_disProp->scr.disLayer = g_disProp->disSetting.disLayer;

#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
	if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX)
		StartKeystone4pDriverSyncThread();
#endif

	return TRUE;
}

static void InitAvParam(AvParam *param)
{
	g_disProp->av.zoomFactor = 1.0f;
	g_disProp->av.ratio = DisTvModeToRatio(g_disProp->av.aspect);
	g_disProp->av.ratioCustom = false;
	g_disProp->av.autoNormalScaleReady = false;
	g_disProp->av.xOffsetFactor = ALIGN_CENTER_OFFSET_FACTOR;
	g_disProp->av.yOffsetFactor = ALIGN_CENTER_OFFSET_FACTOR;
}

static void SetDisplayScale(void)
{
	GetScreenInfo(g_disProp->scr.disType, &g_disProp->scr.area);

	GetDtsFbParam(&g_disProp->osd);
	if (ScreenIsVertical(g_disProp))
		Swap(&g_disProp->osd.maxWidth, &g_disProp->osd.maxHeight);
	InitAvParam(&g_disProp->av);
	g_disProp->keystone.bottomWidthBk = g_disProp->keystone.topWidthBk = -1;

	ConvertSystemFlipMode(&g_disProp->flipParam, 0);
	ConvertSystemFlipMode(&g_disProp->flipParam2, 1);
	SetSystemZoom(g_disProp, ExecuteSetDisZoom);

	// Initialize keystone correction based on chip type
	if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
		// H17 series: use 4p/angle keystone correction
		InitKeystone4pOnBoot(g_disProp);
	} else {
		// Other series: use traditional keystone correction
		SetKeystone(g_disProp);
	}
}

static void SetDisplayPropertyToDevice(const Request *request, const Response *response)
{
	(void)request;
	(void)response;

	SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)g_disProp->contrast);
	SetDisplayEnhance(DIS_VIDEO_ENHANCE_BRIGHTNESS, (unsigned int)g_disProp->brightness);
	SetDisplayEnhance(DIS_VIDEO_ENHANCE_SATURATION, (unsigned int)g_disProp->color);
	SetDisplayEnhance(DIS_VIDEO_ENHANCE_SHARPNESS, (unsigned int)g_disProp->sharpness);
	SetDisplayEnhance(DIS_VIDEO_ENHANCE_HUE, (unsigned int)g_disProp->hue);

	hudi_handle handle = NULL;
	hudi_backlight_info_t bl_dev_info = {0};
	hudi_backlight_open(&handle);
	if (handle)
	{
		hudi_backlight_info_get(handle, &bl_dev_info);
		g_disProp->lastBacklightValue = bl_dev_info.brightness_value;
		hudi_backlight_close(handle);
	}

	RotateParam initRotate = {0};
	int dis_idx = 0;
	if (g_disProp->scr.disType == DIS_TYPE_HD) {
		dis_idx = 0;
	} else if (g_disProp->scr.disType == DIS_TYPE_UHD) {
		dis_idx = 1;
	}
	GetDtsFlipParam(&initRotate, dis_idx);
	if (initRotate.rotate == 90)
		g_disProp->scr.initRotate = ROTATE_TYPE_90;
	else if (initRotate.rotate == 270)
		g_disProp->scr.initRotate = ROTATE_TYPE_270;
	else
		g_disProp->scr.initRotate = ROTATE_TYPE_0;

	g_disProp->sysDis.srcRectOri.x = 0;
	g_disProp->sysDis.srcRectOri.y = 0;
	g_disProp->sysDis.srcRectOri.w = HSVC_PROPERTY_DISPLAY_WIDTH;
	g_disProp->sysDis.srcRectOri.h = HSVC_PROPERTY_DISPLAY_HEIGHT;
	g_disProp->presetMode = HSVC_DIS_PRESET_MODE_LOCAL_MEDIA;

	g_disProp->sysDis.dstRectLogical = g_disProp->sysDis.dstRect;
	SetDisplayScale();
}

static int InitDisplayProperty(void)
{
	g_disProp = malloc(sizeof(*g_disProp));
	if (!g_disProp)
		return -ENOMEM;
	Request request = { 0 };

	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_CONTRAST;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_BRIGHTNESS;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_SHARPNESS;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_HUE;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_FLIP_MODE;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_DISTYPE;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_DISLAYER;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_SYSDISASPECT;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_SYSZOOMFACTOR;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_AVASPECT;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_TOP;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_KEYSTONE_BOTTOM;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_PQ_ONOFF;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, GetDisplayPropertyCallback);
	request.msgId = -1;
	SAMGR_SendRequest((const Identity*)&g_propId, &request, SetDisplayPropertyToDevice);

	return 0;
}

__attribute__((weak)) int hudi_pq_open(hudi_handle *handle)
{
	(void)handle;
	return 0;
}

__attribute__((weak)) int hudi_pq_set(hudi_handle handle, struct pq_settings *pq_param)
{
	(void)handle;
	(void)pq_param;
	return 0;
}

__attribute__((weak)) int hudi_pq_start(hudi_handle handle)
{
	(void)handle;
	return 0;
}

__attribute__((weak)) int hudi_pq_stop(hudi_handle handle)
{
	(void)handle;
	return 0;
}

__attribute__((weak)) int hudi_pq_close(hudi_handle handle)
{
	(void)handle;
	return 0;
}

static int SetDisplayPQ(struct pq_settings *pq_set)
{
	int rc = -1;
	hudi_handle handle = NULL;

	do {
		if (0 == g_disProp->factoryParam.pqOnOff)
			break;

		if (hudi_pq_open(&handle)) {
			rc = -ENODEV;
			break;
		}

		rc = hudi_pq_set(handle, pq_set);
		if (rc)
			break;

		rc = hudi_pq_start(handle);
	} while (0);

	if (handle)
		hudi_pq_close(handle);

	return rc;
}

static dis_type_e HsvcDisTypeToDisType(HsvcDisType disType)
{
	if (disType == HSVC_DIS_TYPE_UHD)
		return DIS_TYPE_UHD;
	if (disType == HSVC_DIS_TYPE_SD)
		return DIS_TYPE_SD;

	return DIS_TYPE_HD;
}

static int SetDisplayGrmCfg(dis_grm_mat_t *grm_mat)
{
	int rc = -1;
	hudi_handle handle = NULL;
	struct dis_dev_grm3_config grm_cfg = { 0, };

	if (hudi_display_open(&handle))
		rc = -ENODEV;

	grm_cfg.enable = 1;
	grm_cfg.distype = DIS_TYPE_HD;
	grm_cfg.mode = DIS_DEV_GRM3_MODE_0;
	grm_cfg.param_valid = true;
	memcpy(&grm_cfg.mat[0], grm_mat, sizeof(dis_grm_mat_t));

	rc = hudi_display_grm_cfg_set(handle, &grm_cfg);

	if (handle)
		hudi_pq_close(handle);

	return rc;
}

static int SetDisplayGammaConfig(const HsvcDisplayMgrGammaParam *gammaParam)
{
	struct dis_pq_gam_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!gammaParam) {
		return -EINVAL;
	}

	if (gammaParam->paramValid && gammaParam->enable &&
	    gammaParam->valueLen != sizeof(param.value)) {
		hsvc_log(HSVC_LL_ERROR, "%s invalid gamma size %u, expected %u",
			__func__, gammaParam->valueLen, (unsigned int)sizeof(param.value));
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		hsvc_log(HSVC_LL_ERROR, "%s open %s failed: %s",
			__func__, disPath, strerror(errno));
		return -errno;
	}

	param.distype = gammaParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.enable = gammaParam->enable;
	param.param_valid = gammaParam->paramValid;
	if (gammaParam->paramValid) {
		memcpy(param.value, gammaParam->value, sizeof(param.value));
	}

	rc = ioctl(disFd, DIS_SET_GAM_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
		hsvc_log(HSVC_LL_ERROR, "%s DIS_SET_GAM_CONFIG failed: %s",
			__func__, strerror(errno));
	}

	close(disFd);
	return rc;
}

static int SetDisplayGrm3Config(const HsvcDisplayMgrGrm3ConfigParam *grm3Param)
{
	struct dis_dev_grm3_config param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!grm3Param) {
		return -EINVAL;
	}

	disFd = open(disPath, O_RDWR);
	if (disFd < 0) {
		hsvc_log(HSVC_LL_ERROR, "%s open %s failed: %s",
			__func__, disPath, strerror(errno));
		return -errno;
	}

	param.distype = grm3Param->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.enable = grm3Param->enable;
	param.param_valid = grm3Param->paramValid;
	if (grm3Param->paramValid) {
		param.mode = (enum DIS_DEV_GRM3_MODE)grm3Param->mode;
		memcpy(param.mat, grm3Param->mat, sizeof(param.mat));
		param.keypt1 = grm3Param->keypt1;
		param.keypt2 = grm3Param->keypt2;
		param.scale1.mant = grm3Param->scale1.mant;
		param.scale1.exp = grm3Param->scale1.exp;
		param.scale2.mant = grm3Param->scale2.mant;
		param.scale2.exp = grm3Param->scale2.exp;
	}

	rc = ioctl(disFd, DIS_SET_GRM3_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
		hsvc_log(HSVC_LL_ERROR, "%s DIS_SET_GRM3_CONFIG failed: %s",
			__func__, strerror(errno));
	}

	close(disFd);
	return rc;
}

static int SetDisplayGrmConfig(const HsvcDisplayMgrGrmParam *grmParam)
{
	struct dis_pq_grm_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!grmParam) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		hsvc_log(HSVC_LL_ERROR, "%s open %s failed: %s",
			__func__, disPath, strerror(errno));
		return -errno;
	}

	param.distype = grmParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.param_valid = grmParam->paramValid;
	memcpy(param.enable, grmParam->enable, sizeof(param.enable));
	memcpy(param.layer_use, grmParam->layerUse, sizeof(param.layer_use));
	if (grmParam->paramValid) {
		memcpy(&param.mat, &grmParam->mat, sizeof(param.mat));
	}

	rc = ioctl(disFd, DIS_SET_GRM_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
		hsvc_log(HSVC_LL_ERROR, "%s DIS_SET_GRM_CONFIG failed: %s",
			__func__, strerror(errno));
	}

	close(disFd);
	return rc;
}

static int SetDisplayL3dConfig(const HsvcDisplayMgrL3dParam *l3dParam)
{
	struct dis_pq_mp_l3d_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!l3dParam) {
		return -EINVAL;
	}

	if (l3dParam->paramValid && l3dParam->enable &&
	    l3dParam->valueLen != sizeof(param.value)) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = l3dParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.enable = l3dParam->enable;
	param.param_valid = l3dParam->paramValid;
	if (l3dParam->paramValid) {
		param.l3d_sca_r = l3dParam->l3dScaR;
		param.l3d_sca_g = l3dParam->l3dScaG;
		param.l3d_sca_b = l3dParam->l3dScaB;
		param.scale_pct = l3dParam->scalePct;
		memcpy(param.value, l3dParam->value, sizeof(param.value));
	}

	rc = ioctl(disFd, DIS_SET_L3D_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static int SetDisplayAuxpL3dConfig(const HsvcDisplayMgrAuxpL3dParam *l3dParam)
{
	struct dis_pq_auxp_l3d_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!l3dParam) {
		return -EINVAL;
	}

	if (l3dParam->paramValid && l3dParam->enable &&
	    l3dParam->valueLen != sizeof(param.value)) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = l3dParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.enable = l3dParam->enable;
	param.param_valid = l3dParam->paramValid;
	if (l3dParam->paramValid) {
		param.l3d_sca_r = l3dParam->l3dScaR;
		param.l3d_sca_g = l3dParam->l3dScaG;
		param.l3d_sca_b = l3dParam->l3dScaB;
		param.scale_pct = l3dParam->scalePct;
		memcpy(param.value, l3dParam->value, sizeof(param.value));
	}

	rc = ioctl(disFd, DIS_SET_AUXP_L3D_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static int SetDisplayL1dConfig(const HsvcDisplayMgrL1dParam *l1dParam)
{
	struct dis_pq_l1d_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!l1dParam) {
		return -EINVAL;
	}

	if (l1dParam->paramValid && l1dParam->valueLen != sizeof(param.value)) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = l1dParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.param_valid = l1dParam->paramValid;
	memcpy(param.layer_use, l1dParam->layerUse, sizeof(param.layer_use));
	memcpy(param.enable, l1dParam->enable, sizeof(param.enable));
	if (l1dParam->paramValid) {
		memcpy(param.value, l1dParam->value, sizeof(param.value));
	}

	rc = ioctl(disFd, DIS_SET_L1D_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static void ConvertDciDetail(const HsvcDisplayMgrDciDetailParam *src, struct dis_dci_param *dst)
{
	dst->black_shadow = src->blackShadow;
	dst->shadow_midtone = src->shadowMidtone;
	dst->midtone_highlight = src->midtoneHighlight;
	dst->highlight_white = src->highlightWhite;
	dst->blacks_boost = src->blacksBoost;
	dst->shadows_boost = src->shadowsBoost;
	dst->midtones_boost = src->midtonesBoost;
	dst->highlights_boost = src->highlightsBoost;
	dst->whites_boost = src->whitesBoost;
	dst->strength = src->strength;
	dst->dual_slope = src->dualSlope;
	dst->toe_strength = src->toeStrength;
	dst->shoulder_strength = src->shoulderStrength;
	dst->chroma_gain = src->chromaGain;
	dst->hist_temporal_weight = src->histTemporalWeight;
	dst->scene_change_threshold = src->sceneChangeThreshold;
	dst->peak_suppress_factor = src->peakSuppressFactor;
}

static int SetDisplayDciConfig(const HsvcDisplayMgrDciParam *dciParam)
{
	struct dis_pq_dci_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!dciParam) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = dciParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.param_valid = dciParam->paramValid;
	memcpy(param.layer_use, dciParam->layerUse, sizeof(param.layer_use));
	memcpy(param.enable, dciParam->enable, sizeof(param.enable));
	if (dciParam->paramValid) {
		ConvertDciDetail(&dciParam->dciParam, &param.dci_param);
	}

	rc = ioctl(disFd, DIS_SET_DCI_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static void ConvertS2dBand(const HsvcDisplayMgrS2dBandParam *src, dis_pq_s2d_band_param_t *dst)
{
	dst->en = src->en;
	dst->thr = src->thr;
	dst->thr2 = src->thr2;
	dst->yintcp = src->yintcp;
	dst->sh = src->sh;
	dst->gain = src->gain;
	dst->shift = src->shift;
}

static int SetDisplayS2dConfig(const HsvcDisplayMgrS2dParam *s2dParam)
{
	struct dis_pq_s2d_param param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!s2dParam) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = s2dParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.param_valid = s2dParam->paramValid;
	memcpy(param.enable, s2dParam->enable, sizeof(param.enable));
	memcpy(param.layer_use, s2dParam->layerUse, sizeof(param.layer_use));
	if (s2dParam->paramValid) {
		ConvertS2dBand(&s2dParam->hvhf, &param.hvhf);
		ConvertS2dBand(&s2dParam->dhf, &param.dhf);
		ConvertS2dBand(&s2dParam->mf, &param.mf);
		param.mf_mode = s2dParam->mfMode;
		ConvertS2dBand(&s2dParam->hvhfC, &param.hvhf_c);
		ConvertS2dBand(&s2dParam->dhfC, &param.dhf_c);
	}

	rc = ioctl(disFd, DIS_SET_S2D_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static int SetDisplay1dLutConfig(const HsvcDisplayMgr1dLutParam *lutParam)
{
	struct dis_pq_1d_lut param = { 0 };
	const char *disPath = "/dev/dis";
	int disFd;
	int rc;

	if (!lutParam) {
		return -EINVAL;
	}

	disFd = open(disPath, O_WRONLY);
	if (disFd < 0) {
		return -errno;
	}

	param.distype = lutParam->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
	param.param_valid = lutParam->paramValid;
	memcpy(param.layer_use, lutParam->layerUse, sizeof(param.layer_use));
	memcpy(param.enable, lutParam->enable, sizeof(param.enable));
	if (lutParam->paramValid) {
		memcpy(param.lut, lutParam->lut, sizeof(param.lut));
	}

	rc = ioctl(disFd, DIS_SET_1D_LUT_CONFIG, &param);
	if (rc < 0) {
		rc = -errno;
	}

	close(disFd);
	return rc;
}

static int SetDisplayPqBlob(HsvcPqBlobCfg *pqBlob)
{
	int rc = -1;
	hudi_handle handle = NULL;
	hudi_pq_blob_cfg blobCfg = { 0 };

	if (pqBlob == NULL || pqBlob->data == NULL || pqBlob->size == 0)
		return -EINVAL;

	if (hudi_display_open(&handle))
		return -ENODEV;
	
	g_disProp->pqDisType = pqBlob->disType;
	blobCfg.distype = HsvcDisTypeToDisType(pqBlob->disType);
	blobCfg.data = pqBlob->data;
	blobCfg.size = pqBlob->size;
	rc = hudi_display_pq_blob_set(handle, &blobCfg);

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static int SetDisplaySharpnessIndex(HsvcPqIndex *pqIndex)
{
	int rc = -1;
	hudi_handle handle = NULL;
	dis_pq_sharpness_index_t sharpnessIndex = { 0 };

	if (pqIndex == NULL)
		return -EINVAL;

	if (hudi_display_open(&handle))
		return -ENODEV;

	g_disProp->pqDisType = pqIndex->disType;
	sharpnessIndex.distype = HsvcDisTypeToDisType(pqIndex->disType);
	sharpnessIndex.index = pqIndex->index;
	rc = hudi_display_sharpness_index_set(handle, &sharpnessIndex);

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static int SetDisplayColorTempIndex(HsvcPqIndex *pqIndex)
{
	int rc = -1;
	hudi_handle handle = NULL;
	dis_pq_color_temp_index_t tempIndex = { 0 };

	if (pqIndex == NULL)
		return -EINVAL;

	if (hudi_display_open(&handle))
		return -ENODEV;

	g_disProp->pqDisType = pqIndex->disType;
	tempIndex.distype = HsvcDisTypeToDisType(pqIndex->disType);
	tempIndex.index = pqIndex->index;
	rc = hudi_display_color_temp_index_set(handle, &tempIndex);

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static int GetDisplaySharpnessCount(HsvcPqCount *pqCount)
{
	int rc = -1;
	hudi_handle handle = NULL;
	dis_pq_sharpness_count_t sharpnessCount = { 0 };

	if (pqCount == NULL)
		return -EINVAL;

	if (hudi_display_open(&handle))
		return -ENODEV;

	sharpnessCount.distype = HsvcDisTypeToDisType(pqCount->disType);
	rc = hudi_display_sharpness_count_get(handle, &sharpnessCount);
	if (rc == 0)
		pqCount->count = sharpnessCount.count;

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static int GetDisplayColorTempCount(HsvcPqCount *pqCount)
{
	int rc = -1;
	hudi_handle handle = NULL;
	dis_pq_color_temp_count_t tempCount = { 0 };

	if (pqCount == NULL)
		return -EINVAL;

	if (hudi_display_open(&handle))
		return -ENODEV;

	tempCount.distype = HsvcDisTypeToDisType(pqCount->disType);
	rc = hudi_display_color_temp_count_get(handle, &tempCount);
	if (rc == 0)
		pqCount->count = tempCount.count;

	if (handle)
		hudi_display_close(handle);

	return rc;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_DISPLAYMGR_MSG_OPEN_SESSION: {
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF: {
		int rc = ExecuteSetDisplayOnoff(g_disProp->scr.disType, g_disProp->scr.disLayer, (unsigned int)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DISPLAY_LAYER_ONOFF: {
		HsvcDisplayLayerOnoff *disLayerOnoff = (HsvcDisplayLayerOnoff *)msg->data;
		int rc = ExecuteSetDisplayLayerOnoff(disLayerOnoff->disType, disLayerOnoff->disLayer, disLayerOnoff->onoff);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_OSD_ONOFF: {
		int rc = ExecuteSetOsdOnoff((unsigned int)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_CONTRAST: {
		g_disProp->contrast = (unsigned int)msg->data;
		int rc = SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)g_disProp->contrast);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_BRIGHTNESS: {
		g_disProp->brightness = (unsigned int)msg->data;
		int rc = SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)g_disProp->brightness);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_COLOR: {
		g_disProp->color = (unsigned int)msg->data;
		int rc = SetDisplayEnhance(DIS_VIDEO_ENHANCE_SATURATION, (unsigned int)g_disProp->color);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SHARPNESS: {
		int rc;
		g_disProp->sharpness = (unsigned int)msg->data;

	#if 0
		if (HSVC_CHIP_ID_HC17XX == HsvcGetChipId()) {
			HsvcPqIndex pqIndex;
			pqIndex.disType = g_disProp->pqDisType;
			pqIndex.index = (uint32)g_disProp->sharpness;
			rc = SetDisplaySharpnessIndex(&pqIndex);
		} 
		else 
	#endif
		{
			rc = SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)g_disProp->sharpness);
		}
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);

		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_HUE: {
		g_disProp->hue = (unsigned int)msg->data;
		int rc = SetDisplayEnhance(DIS_VIDEO_ENHANCE_CONTRAST, (unsigned int)g_disProp->hue);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_COLOR_TEMP: {
		int rc = SetDisplayPQ((struct pq_settings *)msg->data);

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_PQ_BLOB: {
		int rc = SetDisplayPqBlob((HsvcPqBlobCfg *)msg->data);

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SHARPNESS_INDEX: {
		int rc = SetDisplaySharpnessIndex((HsvcPqIndex *)msg->data);

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DISP_COLOR_TEMP_INDEX: {
		int rc = SetDisplayColorTempIndex((HsvcPqIndex *)msg->data);

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SHARPNESS_COUNT: {
		HsvcPqCount *pqCount = (HsvcPqCount *)malloc(sizeof(HsvcPqCount));
		int rc = -ENOMEM;
		if (pqCount) {
			memcpy(pqCount, msg->data, sizeof(HsvcPqCount));
			rc = GetDisplaySharpnessCount(pqCount);
		}

		Response response = { .data = (void *)(rc == 0 ? pqCount : NULL),
			.len = rc == 0 ? sizeof(HsvcPqCount) : 0 };
		SAMGR_SendResponse(msg, &response);
		if (rc != 0 && pqCount)
			free(pqCount);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_DISP_COLOR_TEMP_COUNT: {
		HsvcPqCount *pqCount = (HsvcPqCount *)malloc(sizeof(HsvcPqCount));
		int rc = -ENOMEM;
		if (pqCount) {
			memcpy(pqCount, msg->data, sizeof(HsvcPqCount));
			rc = GetDisplayColorTempCount(pqCount);
		}

		Response response = { .data = (void *)(rc == 0 ? pqCount : NULL),
			.len = rc == 0 ? sizeof(HsvcPqCount) : 0 };
		SAMGR_SendResponse(msg, &response);
		if (rc != 0 && pqCount)
			free(pqCount);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_FLIP_MODE: {
		g_disProp->flipParam.flipMode = (int)(msg->data);
		ConvertSystemFlipMode(&g_disProp->flipParam, 0);

		g_disProp->flipParam2.flipMode = (int)(msg->data);
		ConvertSystemFlipMode(&g_disProp->flipParam2, 1);

		// Keep current driver keystone and refresh logical coordinates for boot restore.
		SyncKeystone4pAfterFlip(g_disProp);

		Topic disTopic = TOPIC_HSVC_DISPLAY_NOTIFY;
		HsvcDisplayMgrNotifyTopic notify;
		notify.msgType = HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM;
		notify.flipInfo.params[0] = g_disProp->flipParam;
		notify.flipInfo.params[1] = g_disProp->flipParam2;
		SAMGR_Publish(&disTopic, (uint8_t *)&notify, sizeof(notify));

		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM: {
		//return the converted flip praram according the projector mode.
		HsvcDisType disType = (HsvcDisType)msg->data;
		int resLen = sizeof(HsvcDisplayMgrFlipParam);

		HsvcDisplayMgrFlipParam *flip = (HsvcDisplayMgrFlipParam*)malloc(resLen);
		if (HSVC_DIS_TYPE_HD == disType)
			memcpy(flip, &g_disProp->flipParam, resLen);
		else
			memcpy(flip, &g_disProp->flipParam2, resLen);

		Response response = { .data = (void *)flip,
			.len = resLen };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		g_disProp->sysDis.zoomFactor = *(float *)&msg->data;
		int rc = SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM: {
		HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)malloc(sizeof(HsvcZoomInfo));

		dis_area_t_to_HsvcPropertyDisArea(&g_disProp->sysDis.srcRect, &zoomInfo->srcRect);
		dis_area_t_to_HsvcPropertyDisArea(&g_disProp->sysDis.dstRectLogical, &zoomInfo->dstRect);

		if (ScreenIsVertical(g_disProp)) {
			ConvertVerticalDisArea(&zoomInfo->srcRect, g_disProp->sysDis.srcRectOri.w, g_disProp->sysDis.srcRectOri.h, g_disProp->scr.initRotate);
			ConvertVerticalDisArea(&zoomInfo->dstRect, g_disProp->sysDis.srcRectOri.w, g_disProp->sysDis.srcRectOri.h, g_disProp->scr.initRotate);
		}

		Response response = { .data = (void *)zoomInfo, .len = sizeof(HsvcZoomInfo) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ASPECT: {
		g_disProp->sysDis.aspect = (HsvcAspectMode)msg->data;
		int rc = SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_RESET_SYSTEM_SCALE: {
		g_disProp->sysDis.zoomFactor = 1.0f;
		g_disProp->sysDis.aspect = DIS_TV_AUTO;
		int rc = SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_PLAYER_ZOOM: {
		g_disProp->av.zoomFactor = *(float *)&msg->data;
		int rc = SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_PLAYER_ASPECT:{
		Response response = { .data = (void *)g_disProp->av.aspect, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_PLAYER_ASPECT: {
		g_disProp->av.aspect = (int32_t)msg->data;
		g_disProp->av.ratio = DisTvModeToRatio(g_disProp->av.aspect);
		g_disProp->av.autoNormalScaleReady = false;
		int rc = SetPlayerZoom(g_disProp, PublishAspectZoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM: {
		InitAvParam(&g_disProp->av);
		SetSystemZoom(g_disProp, NULL);
		SetPlayerZoom(g_disProp, ExecuteSetAspectZoom);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_PLAYER_AREA: {
		dis_area_t dstArea = {0};
		int rc = SetPlayerArea(g_disProp, (HsvcDisAreaParam *)msg->data, &dstArea);
		HsvcPropertyDisArea *area = malloc(sizeof(dis_area_t));
		dis_area_t_to_HsvcPropertyDisArea(&dstArea, area);
		Response response = { .data = (void *)area, .len = sizeof(dis_area_t) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DIS_AREA: {
		dis_zoom_t zoomInfo;
		HsvcZoomInfo_to_dis_zoom_t((HsvcZoomInfo *)msg->data, &zoomInfo);
		int rc = ExecuteSetDisZoom(&zoomInfo);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DIS_PRESET_MODE: {
		g_disProp->presetMode = (HsvcDisPresetMode)msg->data;
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_KEYSTONE: {
		int rc = CalculateKeystoneParam(
			(HsvcKeystoneDir)msg->data,
			&g_disProp->keystone.topWidth,
			&g_disProp->keystone.bottomWidth,
			HSVC_KEYSTONE_STEP,
			g_disProp->scr.area.w * HSVC_KEYSTONE_MIN_WIDTH_PERCENTAGE);
		if (rc == CAL_REACH_LIMIT)
			break;
		rc = SetKeystone(g_disProp);
		SaveKeystoneParam(g_disProp->keystone.topWidth, g_disProp->keystone.bottomWidth);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE: {
		g_disProp->keystone.bottomWidth = g_disProp->keystone.topWidth = g_disProp->scr.area.w;
		int rc = SetKeystone(g_disProp);
		SaveKeystoneParam(g_disProp->keystone.topWidth, g_disProp->keystone.bottomWidth);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_4P: {
		HsvcKeystone4pParam *param = (HsvcKeystone4pParam *)msg->data;

		// Adjust coordinates
		int rc = AdjustKeystone4pPoint(g_disProp, param->point, param->direction);
		if (rc == KEYSTONE4P_ADJUST_NO_CHANGE) {
			rc = 0;
		} else if (rc == 0) {
			if (HSVC_KEYSTONE_4P_MODE_POINT != g_disProp->keystone4p.mode)
				ReGetKeystone4pFromDriver(g_disProp);

			// Update steps after adjustment
			UpdateStepsAfterAdjust(g_disProp, param->point, param->direction);

			printf("[Keystone 4p]: (%.1f %.1f), (%.1f %.1f), (%.1f %.1f), (%.1f %.1f)\n",
				g_disProp->keystone4p.points[0][0], g_disProp->keystone4p.points[0][1],
				g_disProp->keystone4p.points[1][0], g_disProp->keystone4p.points[1][1],
				g_disProp->keystone4p.points[2][0], g_disProp->keystone4p.points[2][1],
				g_disProp->keystone4p.points[3][0], g_disProp->keystone4p.points[3][1]);
			/*
			printf("[Keystone 4p Steps]: (%d,%d), (%d,%d), (%d,%d), (%d,%d)\n",
				g_disProp->keystone4p.steps[0][0], g_disProp->keystone4p.steps[0][1],
				g_disProp->keystone4p.steps[1][0], g_disProp->keystone4p.steps[1][1],
				g_disProp->keystone4p.steps[2][0], g_disProp->keystone4p.steps[2][1],
				g_disProp->keystone4p.steps[3][0], g_disProp->keystone4p.steps[3][1]);
			*/

			// Set 4-point keystone correction
			rc = ExecuteSetKeystone4p(g_disProp);

			// Publish steps to notify subscribers
			if (rc == 0) {
				PublishKeystone4pSteps(g_disProp);
			}

			// Update property (without saving, UI layer will save)
			UpdateKeystone4pParamToProperty(g_disProp);
		} else {
			printf("[Keystone4p] AdjustKeystone4pPoint failed: %d\n", rc);
		}

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE_4P: {
		int rc = ResetKeystone4p(g_disProp);

		// Update property (without saving, UI layer will save)
		UpdateKeystone4pParamToProperty(g_disProp);

		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_ANGLE: {
		HsvcKeystoneAngleAdjustParam *param = (HsvcKeystoneAngleAdjustParam *)msg->data;
		float *targetAngle = NULL;
		float minVal = 0, maxVal = 0;

		// Select target angle based on type
		switch (param->type) {
		case HSVC_KEYSTONE_ANGLE_YAW:
			targetAngle = &g_disProp->keystone4p.angle.yaw;
			minVal = HSVC_KEYSTONE_ANGLE_YAW_MIN;
			maxVal = HSVC_KEYSTONE_ANGLE_YAW_MAX;
			break;
		case HSVC_KEYSTONE_ANGLE_PITCH:
			targetAngle = &g_disProp->keystone4p.angle.pitch;
			minVal = HSVC_KEYSTONE_ANGLE_PITCH_MIN;
			maxVal = HSVC_KEYSTONE_ANGLE_PITCH_MAX;
			break;
		case HSVC_KEYSTONE_ANGLE_ROLL:
			targetAngle = &g_disProp->keystone4p.angle.roll;
			minVal = HSVC_KEYSTONE_ANGLE_ROLL_MIN;
			maxVal = HSVC_KEYSTONE_ANGLE_ROLL_MAX;
			break;
		default:
			printf("[Keystone Angle] Invalid angle type: %d\n", param->type);
			Response response = { .data = (void *)-1, .len = 0 };
			SAMGR_SendResponse(msg, &response);
			break;
		}

		if (targetAngle) {
			// Adjust angle based on direction
			switch (param->dir) {
			case HSVC_KEYSTONE_ANGLE_UP:
				*targetAngle += HSVC_KEYSTONE_ANGLE_STEP;
				break;
			case HSVC_KEYSTONE_ANGLE_DOWN:
				*targetAngle -= HSVC_KEYSTONE_ANGLE_STEP;
				break;
			case HSVC_KEYSTONE_ANGLE_RESET:
				*targetAngle = 0.0f;
				break;
			}

			// Clamp to valid range
			if (*targetAngle > maxVal) *targetAngle = maxVal;
			if (*targetAngle < minVal) *targetAngle = minVal;

			printf("[Keystone Angle(y/p/r)] %.1f, %.1f, %.1f\n",
			       g_disProp->keystone4p.angle.yaw,
			       g_disProp->keystone4p.angle.pitch,
			       g_disProp->keystone4p.angle.roll);

			// Execute angle keystone correction
			int rc = ExecuteSetKeystoneAngle(g_disProp);

			// Publish angle to notify subscribers
			if (rc == 0) {
				PublishKeystoneAngle(g_disProp);
			}

			// Update property (without saving, UI layer will save)
			UpdateKeystone4pParamToProperty(g_disProp);

			Response response = { .data = (void *)rc, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_STEPS: {
		// If not in 4-point mode, sync latest coordinates from driver first
		if (HSVC_KEYSTONE_4P_MODE_POINT != g_disProp->keystone4p.mode) {
			ReGetKeystone4pFromDriver(g_disProp);
			// Recalculate steps from updated coordinates
			CalculateKeystone4pSteps(g_disProp);

			printf("[Keystone 4p Get]: Synced from driver (%.1f %.1f), (%.1f %.1f), (%.1f %.1f), (%.1f %.1f)\n",
				g_disProp->keystone4p.points[0][0], g_disProp->keystone4p.points[0][1],
				g_disProp->keystone4p.points[1][0], g_disProp->keystone4p.points[1][1],
				g_disProp->keystone4p.points[2][0], g_disProp->keystone4p.points[2][1],
				g_disProp->keystone4p.points[3][0], g_disProp->keystone4p.points[3][1]);
		}

		// Allocate response data
		HsvcKeystone4pStepsInfo *stepsInfo = (HsvcKeystone4pStepsInfo *)malloc(sizeof(HsvcKeystone4pStepsInfo));
		if (stepsInfo) {
			// Copy steps data
			for (int i = 0; i < 4; i++) {
				stepsInfo->steps[i][0] = g_disProp->keystone4p.steps[i][0];
				stepsInfo->steps[i][1] = g_disProp->keystone4p.steps[i][1];
			}
			Response response = { .data = (void *)stepsInfo, .len = sizeof(HsvcKeystone4pStepsInfo) };
			SAMGR_SendResponse(msg, &response);
		} else {
			Response response = { .data = (void *)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_ANGLE: {
		// Allocate response data
		HsvcKeystoneAngleInfo *angleInfo = (HsvcKeystoneAngleInfo *)malloc(sizeof(HsvcKeystoneAngleInfo));
		if (angleInfo) {
			// Convert float angles to integers (multiply by 100)
			angleInfo->yaw = (int)(g_disProp->keystone4p.angle.yaw * 100);
			angleInfo->pitch = (int)(g_disProp->keystone4p.angle.pitch * 100);
			angleInfo->roll = (int)(g_disProp->keystone4p.angle.roll * 100);
			Response response = { .data = (void *)angleInfo, .len = sizeof(HsvcKeystoneAngleInfo) };
			SAMGR_SendResponse(msg, &response);
		} else {
			Response response = { .data = (void *)-ENOMEM, .len = 0 };
			SAMGR_SendResponse(msg, &response);
		}
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT: {
		int rc = SetDisplayBacklight((unsigned int)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT_ONOFF: {
		SetDisplayBacklightOnOff((bool)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_LCD_POWER: {
		SetDisplaySetLcdPower((bool)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_PLAYER_ZOOM_MOVE: {
		dis_zoom_t move_zoom = {0};
		dis_area_t cur_zoom_dis_area = ComputeMoveParam(g_disProp, (HsvcDisZoomMoveDirect)(intptr_t)msg->data);
		memcpy(&move_zoom.dst_area, &g_disProp->zoomMove.dst, sizeof(move_zoom.dst_area));
		memcpy(&move_zoom.src_area, &cur_zoom_dis_area, sizeof(move_zoom.src_area));
		move_zoom.distype = g_disProp->scr.disType == DIS_TYPE_UHD ? HSVC_DIS_TYPE_UHD : HSVC_DIS_TYPE_HD,
		move_zoom.layer = g_disProp->scr.disLayer == DIS_LAYER_AUXP ? HSVC_DIS_LAYER_AUXP : HSVC_DIS_LAYER_MAIN;;
		move_zoom.active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
		int rc = ExecuteSetDisZoom(&move_zoom);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SCREEN_FULL_COLOR: {
		FullScreencolorChange((unsigned int )msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_FB_SCALE: {
		HsvcFbScaleParam *fbSCale = (HsvcFbScaleParam*)malloc(sizeof(HsvcFbScaleParam));
		*fbSCale = g_fbScaleParam;

		Response response = { .data = (void *)fbSCale, .len = sizeof(HsvcFbScaleParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_ENTER_STANDBY: {
		EnterStandby((void*)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_LAYER_ORDER: {
		SetDisplayLayerOrder((HsvcDisplayLayerOrder*)msg->data);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SCREEN_IS_VERTICAL: {
		bool isVertical = ScreenIsVertical(g_disProp);
		Response response = { .data = (void *)isVertical, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_INIT_ROTATE: {
		int multiSrc = (int)msg->data;
		int disIndex = 0; // use first dts roate

		if (multiSrc != MULTI_DIS_NONE) {
			HsvcMultiDisSetting disSetting;
			GetMultiDisSetting(multiSrc, &disSetting);
			if (disSetting.disType == DIS_TYPE_UHD) {
				disIndex = 1; // use 4K dts roate
			}

		}

		RotateParam initRotate;
		int rc = GetDtsFlipParam(&initRotate, disIndex);

		HsvcDisplayMgrInitRotateParam *initRotateParam =
			(HsvcDisplayMgrInitRotateParam*)malloc(sizeof(HsvcDisplayMgrInitRotateParam));
		initRotateParam->rotate = initRotate.rotate;
		initRotateParam->hFlip = initRotate.hFlip;
		initRotateParam->vFlip = initRotate.vFlip;

		Response response = { .data = (void *)initRotateParam, .len = sizeof(HsvcDisplayMgrInitRotateParam) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_GAMMA_CONFIG: {
		int rc = SetDisplayGammaConfig((const HsvcDisplayMgrGammaParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_GRM_CONFIG: {
		int rc = SetDisplayGrmConfig((const HsvcDisplayMgrGrmParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_GRM3_CONFIG: {
		int rc = SetDisplayGrm3Config((const HsvcDisplayMgrGrm3ConfigParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_L3D_CONFIG: {
		int rc = SetDisplayL3dConfig((const HsvcDisplayMgrL3dParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_AUXP_L3D_CONFIG: {
		int rc = SetDisplayAuxpL3dConfig((const HsvcDisplayMgrAuxpL3dParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_L1D_CONFIG: {
		int rc = SetDisplayL1dConfig((const HsvcDisplayMgrL1dParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_S2D_CONFIG: {
		int rc = SetDisplayS2dConfig((const HsvcDisplayMgrS2dParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_DCI_CONFIG: {
		int rc = SetDisplayDciConfig((const HsvcDisplayMgrDciParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_1D_LUT_CONFIG: {
		int rc = SetDisplay1dLutConfig((const HsvcDisplayMgr1dLutParam *)msg->data);
		Response response = { .data = (void *)rc, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 40, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_displayMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_displayMgrService);
	hsvc_log(HSVC_LL_INFO, "Register DisplayMgr Service");
}

SYSEX_SERVICE_INIT(Init);
