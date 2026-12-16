#include <hsvc_display_mgr.h>
#include <hsvc_property.h>
#include <hcuapi/dis.h>
#include <hsvc_sys_mgr.h>
#include <stdint.h>

#define HSVCMKTAG(a,b,c,d) ((a) | ((b) << 8) | ((c) << 16) | ((unsigned)(d) << 24))

/* System functions, implemented in ../common/system.c */
HsvcChipId HsvcGetChipId(void);

typedef struct{
	HsvcMultiDisMode disMode;
	
	video_pbp_mode_e pbpMode;
	video_pbp_screen_e screenMode;
	dis_type_e disType;
	dis_layer_e disLayer;
} HsvcMultiDisSetting;

/* Internal execution interfaces related to the display module, Implemented in ../common/display_inner.c */
int ExecuteSetAspect(const HsvcAspectInfo *aspectInfo);
int ExecuteSetDisZoom(const HsvcZoomInfo *zoomInfo);
void GetMultiDisInfo(HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisInfo *disInfo);
void GetMultiDisSetting(HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisSetting *disSetting);
int GetAuxLayerZoomScreen(dis_type_e disType, HsvcPropertyDisArea *area);
