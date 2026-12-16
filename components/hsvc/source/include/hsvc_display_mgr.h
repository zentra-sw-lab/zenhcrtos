/**
* @file
* @brief                Hichip Display Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_DISPLAYMGR_H__
#define __HSVC_DISPLAYMGR_H__

#include "hsvc_com.h"
#include "hsvc_property.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_DISPLAYMGR_SERVICE "DisplayMgr"

#define AUXP_SCREEN_X    0
#define AUXP_SCREEN_Y    0
#define AUXP_SCREEN_W    1920
#define AUXP_SCREEN_H    1080

// #define AUXP_SCREEN_X    960
// #define AUXP_SCREEN_Y    0
// #define AUXP_SCREEN_W    960
// #define AUXP_SCREEN_H    540

typedef enum HsvcDisplayMgrMsgType {
	HSVC_DISPLAYMGR_MSG_OPEN_SESSION,
	HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF,
	HSVC_DISPLAYMGR_MSG_SET_OSD_ONOFF,

	HSVC_DISPLAYMGR_MSG_SET_CONTRAST,
	HSVC_DISPLAYMGR_MSG_SET_BRIGHTNESS,
	HSVC_DISPLAYMGR_MSG_SET_COLOR,
	HSVC_DISPLAYMGR_MSG_SET_SHARPNESS,
	HSVC_DISPLAYMGR_MSG_SET_HUE,
	HSVC_DISPLAYMGR_MSG_SET_COLOR_TEMP,

	HSVC_DISPLAYMGR_MSG_SET_FLIP_MODE,
	HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM,
	HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM,
	HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM,
	HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ASPECT,
	HSVC_DISPLAYMGR_MSG_RESET_SYSTEM_SCALE,
	HSVC_DISPLAYMGR_MSG_SET_PLAYER_ZOOM,
	HSVC_DISPLAYMGR_MSG_SET_PLAYER_ASPECT,
	HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM,
	HSVC_DISPLAYMGR_MSG_SET_PLAYER_AREA,
	HSVC_DISPLAYMGR_MSG_SET_DIS_PRESET_MODE,
	HSVC_DISPLAYMGR_MSG_SET_DIS_AREA,
	HSVC_DISPLAYMGR_MSG_SET_KEYSTONE,
	HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE,
	HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT,
	HSVC_DISPLAYMGR_MSG_SET_BACKLIGHT_ONOFF,
	HSVC_DISPLAYMGR_MSG_SET_LCD_POWER,
	HSVC_DISPLAYMGR_MSG_ENTER_STANDBY,

	HSVC_DISPLAYMGR_MSG_GET_PLAYER_ASPECT,
	HSVC_DISPLAYMGR_MSG_PLAYER_ZOOM_MOVE,
	HSVC_DISPLAYMGR_MSG_SET_SCREEN_FULL_COLOR,
	HSVC_DISPLAYMGR_MSG_GET_FB_SCALE,
	
	HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_4P,
	HSVC_DISPLAYMGR_MSG_RESET_KEYSTONE_4P,
	HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_ANGLE,
	HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_STEPS,
	HSVC_DISPLAYMGR_MSG_GET_KEYSTONE_4P_ANGLE,

	HSVC_DISPLAYMGR_MSG_SET_LAYER_ORDER,
	HSVC_DISPLAYMGR_MSG_SET_DISPLAY_LAYER_ONOFF,
	HSVC_DISPLAYMGR_MSG_GET_SCREEN_IS_VERTICAL,
	HSVC_DISPLAYMGR_MSG_GET_INIT_ROTATE,
	HSVC_DISPLAYMGR_MSG_SET_GAMMA_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_GRM_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_GRM3_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_L3D_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_AUXP_L3D_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_L1D_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_S2D_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_DCI_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_1D_LUT_CONFIG,
	HSVC_DISPLAYMGR_MSG_SET_PQ_BLOB,
	HSVC_DISPLAYMGR_MSG_SET_SHARPNESS_INDEX,
	HSVC_DISPLAYMGR_MSG_SET_DISP_COLOR_TEMP_INDEX,
	HSVC_DISPLAYMGR_MSG_GET_SHARPNESS_COUNT,
	HSVC_DISPLAYMGR_MSG_GET_DISP_COLOR_TEMP_COUNT,
} HsvcDisplayMgrMsgType;

#define HSVC_DISPLAY_GAMMA_TABLE_SIZE 3072
#define HSVC_DISPLAY_PQ_L3D_MP_TABLE_SIZE 19680
#define HSVC_DISPLAY_PQ_L3D_AUXP_TABLE_SIZE 2944
#define HSVC_DISPLAY_PQ_L1D_TABLE_SIZE 1536
#define HSVC_DISPLAY_PQ_1D_LUT_TABLE_SIZE 512

typedef enum {
	HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM,
	HSVC_DISPLAYMGR_NOTIFY_KEYSTONE_4P_STEPS,
	HSVC_DISPLAYMGR_NOTIFY_KEYSTONE_4P_ANGLE,
} HsvcDisplayNotifyType;

typedef enum {
	HSVC_DIS_SCALE_ACTIVE_IMMEDIATELY,
	HSVC_DIS_SCALE_ACTIVE_NEXTFRAME,
} HsvcDisScaleAvtiveMode;

typedef enum {
	HSVC_DIS_TV_4_3 = 0,
	HSVC_DIS_TV_16_9,
	HSVC_DIS_TV_AUTO,
} HsvcAspectMode;

typedef enum {
	HSVC_DIS_PANSCAN = 0,           //!< default panscan is 16:9 source on 4:3 TV.
	HSVC_DIS_PANSCAN_NOLINEAR,      //!< non-linear pan&scan
	HSVC_DIS_LETTERBOX,
	HSVC_DIS_PILLBOX,
	HSVC_DIS_VERTICALCUT,
	HSVC_DIS_NORMAL_SCALE,
	HSVC_DIS_LETTERBOX149,
	HSVC_DIS_AFDZOOM,
	HSVC_DIS_PANSCAN43ON169,        //!< 4:3 source panscan on 16:9 TV.
	HSVC_DIS_COMBINED_SCALE,
	HSVC_DIS_VERTICALCUT_149,
	HSVC_DIS_POINT2POINT,
} HsvcDisMode;

typedef enum {
	HSVC_KEYSTONE_TOP = 0,
	HSVC_KEYSTONE_BOTTOM,
} HsvcKeystoneDir;

// 4-point keystone correction point position
typedef enum {
	HSVC_KEYSTONE_POINT_TOP_LEFT = 0,     // Top-left (x0, y0)
	HSVC_KEYSTONE_POINT_BOTTOM_LEFT,      // Bottom-left (x1, y1)
	HSVC_KEYSTONE_POINT_BOTTOM_RIGHT,     // Bottom-right (x2, y2)
	HSVC_KEYSTONE_POINT_TOP_RIGHT,        // Top-right (x3, y3)
} HsvcKeystone4pPoint;

// 4-point keystone adjustment direction
typedef enum {
	HSVC_KEYSTONE_DIR_UP = 0,
	HSVC_KEYSTONE_DIR_DOWN,
	HSVC_KEYSTONE_DIR_LEFT,
	HSVC_KEYSTONE_DIR_RIGHT,
} HsvcKeystone4pDir;

// 4-point keystone correction mode
typedef enum {
	HSVC_KEYSTONE_4P_MODE_POINT = 0,      // 4-point mode
	HSVC_KEYSTONE_4P_MODE_ANGLE,          // Angle mode
	HSVC_KEYSTONE_4P_MODE_AUTO,           // Auto mode (reserved for gsensor)
} HsvcKeystone4pMode;

// 4-point keystone adjustment parameters
typedef struct {
	HsvcKeystone4pPoint point;
	HsvcKeystone4pDir direction;
} HsvcKeystone4pParam;

#if 0
// Keystone 4p adjustment step and minimum scale (integer percentage)
#define HSVC_KEYSTONE_4P_ADJUST_UINT        0 // 0, step is percent; 1 step is pixel
#define HSVC_KEYSTONE_4P_ADJUST_STEP        0.5    // Adjust by percent step
#define HSVC_KEYSTONE_4P_MIN_SCALE          55   // Minimum scale to 55%

// Angle keystone adjustment step
#define HSVC_KEYSTONE_ANGLE_STEP            0.5f

// Angle keystone range limits
#define HSVC_KEYSTONE_ANGLE_YAW_MAX         30.0f
#define HSVC_KEYSTONE_ANGLE_YAW_MIN        -30.0f
#define HSVC_KEYSTONE_ANGLE_PITCH_MAX       30.0f
#define HSVC_KEYSTONE_ANGLE_PITCH_MIN      -30.0f
#define HSVC_KEYSTONE_ANGLE_ROLL_MAX        10.0f
#define HSVC_KEYSTONE_ANGLE_ROLL_MIN       -10.0f
#else
// Keystone 4p adjustment step and minimum scale (integer percentage)
#define HSVC_KEYSTONE_4P_ADJUST_UINT        0 // 0, step is percent; 1 step is pixel
#define HSVC_KEYSTONE_4P_ADJUST_STEP        0.5    // Adjust by percent step
#define HSVC_KEYSTONE_4P_MIN_SCALE          55   // Minimum scale to 55%

// Angle keystone adjustment step
#define HSVC_KEYSTONE_ANGLE_STEP            0.5f

// Angle keystone range limits
#define HSVC_KEYSTONE_ANGLE_YAW_MAX         180.0f
#define HSVC_KEYSTONE_ANGLE_YAW_MIN        -180.0f
#define HSVC_KEYSTONE_ANGLE_PITCH_MAX       180.0f
#define HSVC_KEYSTONE_ANGLE_PITCH_MIN      -180.0f
#define HSVC_KEYSTONE_ANGLE_ROLL_MAX        180.0f
#define HSVC_KEYSTONE_ANGLE_ROLL_MIN       -180.0f

#endif

// Angle keystone type
typedef enum {
	HSVC_KEYSTONE_ANGLE_YAW = 0,
	HSVC_KEYSTONE_ANGLE_PITCH,
	HSVC_KEYSTONE_ANGLE_ROLL,
} HsvcKeystoneAngleType;

// Angle keystone adjustment direction
typedef enum {
	HSVC_KEYSTONE_ANGLE_UP = 0,    // Increase angle
	HSVC_KEYSTONE_ANGLE_DOWN,      // Decrease angle
	HSVC_KEYSTONE_ANGLE_RESET,     // Reset to 0
} HsvcKeystoneAngleDir;

// Angle keystone adjustment parameters
typedef struct {
	HsvcKeystoneAngleType type;
	HsvcKeystoneAngleDir dir;
} HsvcKeystoneAngleAdjustParam;

typedef enum {
	HSVC_DIS_PRESET_MODE_LOCAL_MEDIA = 0,
	HSVC_DIS_PRESET_MODE_CAST_PLAYER,
} HsvcDisPresetMode;

typedef struct {
	HsvcDisType disType;
	HsvcDisLayer disLayer;
	HsvcPropertyDisArea srcRect;
	HsvcPropertyDisArea dstRect;
	HsvcDisScaleAvtiveMode activeMode;
} HsvcZoomInfo;

typedef struct {
	HsvcDisType disType;
	HsvcAspectMode tvMode;
	HsvcDisMode disMode;
	HsvcDisScaleAvtiveMode activeMode;
	HsvcDisLayer disLayer;
} HsvcAspectInfo;

typedef struct {
	HsvcDisType disType;
	uint32 size;
	uint8 data[0];
} HsvcPqBlobCfg;

typedef struct {
	HsvcDisType disType;
	uint32 index;
} HsvcPqIndex;

typedef struct {
	HsvcDisType disType;
	uint32 count;
} HsvcPqCount;

typedef struct {
	uint16_t maxWidth;
	uint16_t maxHeight;
	HsvcPropertyDisArea disArea;
} HsvcDisAreaParam;

typedef struct {
	int flipMode;
	int horizontalMirror;	//0, no mirror; 1, mirror
	int verticalMirror;	//0, no mirror; 1, mirror
	int disRotateMode;		//Video rotate: 0, 0 degree; 1, 90 degree; 2, 180 degree; 3, 270 degree
	int fbRotate;		//framebuffer rotate: 90 means 90 degree, 180 means 180 degree
} HsvcDisplayMgrFlipParam;

typedef struct {
	int rotate;     // 0, 90, 180, 270 degrees
	int hFlip;      // 0: no mirror, 1: mirror
	int vFlip;      // 0: no mirror, 1: mirror
} HsvcDisplayMgrInitRotateParam;

typedef struct {
	HsvcDisplayMgrFlipParam params[2];//for 2 display engines
} HsvcDisMgrFlipInfo;

typedef struct {
	int steps[4][2];  // 4-point keystone steps: [point_index][x/y]
} HsvcKeystone4pStepsInfo;

typedef struct {
	int yaw;    // Yaw angle * 100 (to avoid float)
	int pitch;  // Pitch angle * 100
	int roll;   // Roll angle * 100
} HsvcKeystoneAngleInfo;

typedef struct {
	int sessionId;
	HsvcDisplayMgrMsgType msgType;
	union {
		unsigned int value;
		HsvcDisMgrFlipInfo flipInfo;
		HsvcZoomInfo zoomInfo;
		HsvcKeystone4pStepsInfo keystoneSteps;
		HsvcKeystoneAngleInfo keystoneAngle;
	};
	union {
		unsigned int value2;
		HsvcAspectInfo aspectMode;
	};
} HsvcDisplayMgrNotifyTopic;

typedef enum HsvcDisZoomMoveDirect
{
	HSVC_DIS_ZOOM_MOVE_UP = 0,
	HSVC_DIS_ZOOM_MOVE_DOWN,
	HSVC_DIS_ZOOM_MOVE_LEFT,
	HSVC_DIS_ZOOM_MOVE_RIGHT,
} HsvcDisZoomMoveDirect;

typedef struct {
	HsvcMultiDisMode disMode;
	HsvcRotateEffect disRotateEffect; //only valid disMode=HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT
	HsvcDisType disType;
	HsvcDisLayer disLayer;
} HsvcMultiDisParam;

typedef struct{
    uint16_t left;
    uint16_t top;

    uint16_t hDiv;
    uint16_t vDiv;
    uint16_t hMul;
    uint16_t vMul;
}HsvcFbScaleParam;

typedef struct {
	HsvcDisType disType;
	/* 0 <= layer <=3 */
	int main_layer;
	int auxp_layer;
	int gmas_layer;
	int gmaf_layer;
}HsvcDisplayLayerOrder;

typedef struct{
	bool onoff;
	HsvcDisType  disType;
	HsvcDisLayer disLayer;
} HsvcDisplayLayerOnoff;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable;
	uint32_t valueLen;
	uint8_t value[HSVC_DISPLAY_GAMMA_TABLE_SIZE];
} HsvcDisplayMgrGammaParam;

typedef enum {
	HSVC_DISPLAY_GRM3_MODE_0,
	HSVC_DISPLAY_GRM3_MODE_1,
	HSVC_DISPLAY_GRM3_MODE_2,
} HsvcDisplayMgrGrm3Mode;

typedef struct {
	int16_t w_rr, w_rg, w_rb, bias_r;
	int16_t w_gr, w_gg, w_gb, bias_g;
	int16_t w_br, w_bg, w_bb, bias_b;
} HsvcDisplayMgrGrmMat;

typedef struct {
	uint8_t mant;
	uint8_t exp;
} HsvcDisplayMgrGrmScale;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable[2];
	bool layerUse[2];
	HsvcDisplayMgrGrmMat mat;
} HsvcDisplayMgrGrmParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable;
	HsvcDisplayMgrGrm3Mode mode;
	HsvcDisplayMgrGrmMat mat[3];
	uint16_t keypt1;
	uint16_t keypt2;
	HsvcDisplayMgrGrmScale scale1;
	HsvcDisplayMgrGrmScale scale2;
} HsvcDisplayMgrGrm3ConfigParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable;
	uint8_t l3dScaR;
	uint8_t l3dScaG;
	uint8_t l3dScaB;
	uint32_t scalePct;
	uint32_t valueLen;
	uint8_t value[HSVC_DISPLAY_PQ_L3D_MP_TABLE_SIZE];
} HsvcDisplayMgrL3dParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable;
	uint8_t l3dScaR;
	uint8_t l3dScaG;
	uint8_t l3dScaB;
	uint32_t scalePct;
	uint32_t valueLen;
	uint8_t value[HSVC_DISPLAY_PQ_L3D_AUXP_TABLE_SIZE];
} HsvcDisplayMgrAuxpL3dParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool layerUse[3];
	bool enable[3];
	uint32_t valueLen;
	uint8_t value[HSVC_DISPLAY_PQ_L1D_TABLE_SIZE];
} HsvcDisplayMgrL1dParam;

typedef struct {
	uint8_t en;
	uint8_t thr;
	uint16_t thr2;
	uint16_t yintcp;
	uint8_t sh;
	uint8_t gain;
	uint8_t shift;
} HsvcDisplayMgrS2dBandParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool enable[2];
	bool layerUse[2];
	HsvcDisplayMgrS2dBandParam hvhf;
	HsvcDisplayMgrS2dBandParam dhf;
	HsvcDisplayMgrS2dBandParam mf;
	uint8_t mfMode;
	HsvcDisplayMgrS2dBandParam hvhfC;
	HsvcDisplayMgrS2dBandParam dhfC;
} HsvcDisplayMgrS2dParam;

typedef struct {
	uint16_t blackShadow;
	uint16_t shadowMidtone;
	uint16_t midtoneHighlight;
	uint16_t highlightWhite;
	int16_t blacksBoost;
	int16_t shadowsBoost;
	int16_t midtonesBoost;
	int16_t highlightsBoost;
	int16_t whitesBoost;
	uint16_t strength;
	uint16_t dualSlope;
	uint16_t toeStrength;
	uint16_t shoulderStrength;
	uint16_t chromaGain;
	uint16_t histTemporalWeight;
	uint16_t sceneChangeThreshold;
	int32_t peakSuppressFactor;
} HsvcDisplayMgrDciDetailParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool layerUse[2];
	bool enable[2];
	HsvcDisplayMgrDciDetailParam dciParam;
} HsvcDisplayMgrDciParam;

typedef struct {
	HsvcDisType disType;
	bool paramValid;
	bool layerUse[3];
	bool enable[3];
	uint16_t lut[256];
} HsvcDisplayMgr1dLutParam;

#ifdef __cplusplus
}
#endif

#endif
