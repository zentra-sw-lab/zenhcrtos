#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <stdlib.h>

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
#include <log_inner.h>
#include <hsvc_com_inner.h>
#include <hsvc_sys_mgr.h>
#include <hsvc_display_mgr.h>
#include <hsvc_audio_mgr.h>
#include <hsvc_hdmirx.h>
#include <hsvc_cvbsrx.h>
#include <hsvc_bt.h>
#include <hudi/hudi_power.h>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <hcuapi/fb.h>
#include <hudi/hudi_io.h>
#include <hudi/hudi_display.h>
#include <hudi/hudi_screen.h>
#include <hcuapi/dis.h>

#ifdef CONFIG_WDT_TIMEOUT
	#define WATCHDOG_TIMEOUT_MS    CONFIG_WDT_TIMEOUT
#else
	#define WATCHDOG_TIMEOUT_MS    20000
#endif	 

static hudi_handle g_wdtHdl = NULL;
#define DDR_REG1  0xb8800070
#define DMCTRL_BASE  0xb8801000
#define MAIN_CPU_REG1 0xb8800070
#define MAIN_CPU_REG2 0xb880007c
#define MAIN_CPU_REG3 0xb8800380
#define CHIP_SYS_IO	  0xb8800000

/* HC17XX CPU clock registers */
#define HC17_MCPU_CLK_SEL_REG     0xb8800074
#define HC17_ADPLL_SEL_REG        0xb8800098
#define HC17_MCPU_ADPLL_REG       0xb88001c0
#define HC17_ADPLL_MCPU_SEL_BIT   BIT30 

static void SysMgrPrepareStandby(void);
static int SysMgrWatchdogStop(void);

static void GetCpuInfo(char *buf)
{
	HsvcChipId chipId = HsvcGetChipId();

	if (chipId == HSVC_CHIP_ID_HC15XX) {
		int m15CpuFrequency = 0;
		int cpu0Flag1 = (REG32_READ(MAIN_CPU_REG1)>>8 & 0x07);

		if (cpu0Flag1 == 7)//digital clock
		{
			int cpu0Flag2 = (REG32_READ(MAIN_CPU_REG2)>>7 & 0x01);
			if(cpu0Flag2 == 0) m15CpuFrequency=594;
			else
			{
				int cpu0Flag3 = (REG32_READ(MAIN_CPU_REG3));	
				int mCpuDigPllM = cpu0Flag3>>16 & 0X3FF;
				int mCpuDigPllN = cpu0Flag3>>8  & 0X3F;
				m15CpuFrequency = (mCpuDigPllM+1)*27/(mCpuDigPllN+1);
			}
		}
		else//simulation clock
		{
			int hc15xx_freq_table[] = {594, 396, 297, 198, 198, 198, 198};
			int count = sizeof(hc15xx_freq_table) / sizeof(hc15xx_freq_table[0]);
			m15CpuFrequency = (cpu0Flag1 >= 0 && cpu0Flag1 < count) ? 
					hc15xx_freq_table[cpu0Flag1] : 198;
		}
		snprintf(buf, 32, "CPU clk: %dMHz\n", m15CpuFrequency);
	} else if (chipId == HSVC_CHIP_ID_HC16XX) {

		int mainCpuFrequency = 0;	

		int cpu1Flag1 = (REG32_READ(MAIN_CPU_REG1)>>8 & 0x07);
		if (cpu1Flag1 == 7)//digital clock
		{
			int cpu1Flag2 = (REG32_READ(MAIN_CPU_REG2)>>7 & 0x01);
			if(cpu1Flag2 == 0) mainCpuFrequency=594;
			else
			{
				int cpu1Flag3 = (REG32_READ(MAIN_CPU_REG3));	
				int mCpuDigPllM = cpu1Flag3>>16 & 0X3FF;
				int mCpuDigPllN = cpu1Flag3>>8  & 0X3F;
				int mCpuDigPllL = cpu1Flag3  & 0X3F;
				mainCpuFrequency = 24*(mCpuDigPllM+1)/(mCpuDigPllN+1)*(mCpuDigPllL+1);
			}
		} else {
			//simulation clock
			int hc16xx_freq_table[] = {594, 396, 297, 198, 900, 1118, 24};
			int count = sizeof(hc16xx_freq_table) / sizeof(hc16xx_freq_table[0]);
			mainCpuFrequency = (cpu1Flag1 >= 0 && cpu1Flag1 < count) ? 
				hc16xx_freq_table[cpu1Flag1] : hc16xx_freq_table[count - 1];
		} 
		snprintf(buf, 32,"main CPU clk: %dMHz\n", mainCpuFrequency);
	} else if (chipId == HSVC_CHIP_ID_HC17XX) {
		int mainCpuFrequency = 0;
		int clkIdx = (REG32_READ(HC17_MCPU_CLK_SEL_REG) >> 8) & 0x07;
		int adpllSel = REG32_GET_BIT(HC17_ADPLL_SEL_REG, HC17_ADPLL_MCPU_SEL_BIT);

		if (adpllSel) {
			/* ADPLL digital clock mode */
			uint32_t apllCtrl = REG32_READ(HC17_MCPU_ADPLL_REG);
			uint32_t adpllN = apllCtrl & 0xFF;
			uint32_t adpllFrac = (apllCtrl >> 8) & 0x3FFFF;
			uint32_t adpllTmp = (adpllN << 18) | adpllFrac;
			mainCpuFrequency = (adpllTmp * 24) / 262144;
		} else {
			/* Fixed clock mode */
			int hc17xx_freq_table[] = {594, 396, 297, 198, 99, 1188, 24};
			int count = sizeof(hc17xx_freq_table) / sizeof(hc17xx_freq_table[0]);
			mainCpuFrequency = (clkIdx >= 0 && clkIdx < count) ?
				hc17xx_freq_table[clkIdx] : 24;
		}
		snprintf(buf, 32, "main CPU clk: %dMHz\n", mainCpuFrequency);
	}
}

static int GetLcdInfo(char *buf)
{
	struct fb_var_screeninfo vinfo;
	int disfd = -1;
	int fbfd = -1;
	dis_area_t screen;
	
	// Get variable screen information
	fbfd = open("/dev/fb0", O_RDWR);
	if (fbfd < 0) {
		return -1;
	}
	if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) == -1) {
		perror("Error reading variable information");
		return -1;
	}
	close(fbfd);

	hudi_handle handle;
	if (hudi_display_open(&handle))
		return -ENODEV;

	int rc = hudi_display_screen_info_get(handle, DIS_TYPE_HD, &screen);

	hudi_display_close(handle);
	snprintf(buf,64,"FB0:%ux%u\tLCD:%ux%u\n",(unsigned int)vinfo.xres, (unsigned int)vinfo.yres, screen.w, screen.h);

	return rc;
}

static void GetMemInfo(char *pbuf)
{
	uint32_t size = 0;
	uint32_t type = 0;
	uint32_t frequency = 0;
	uint32_t ic = 0;

	type = REG32_GET_FIELD2(DMCTRL_BASE, 23, 1);
	size = REG32_GET_FIELD2(DMCTRL_BASE, 0, 3);
	frequency = REG32_GET_FIELD2(DDR_REG1, 4, 3);

	type = type + 2;

	size = 16 << (size);

	switch (frequency) {
	case 0:
		frequency = 800;
		break;
	case 1:
		frequency = 1066;
		break;
	case 2:
		frequency = 1333;
		break;
	case 3:
		frequency = 1600;
		break;
	case 4:
		frequency = 600;
		break;
	default:
		break;
	}

	ic = REG8_READ(0xb8800003);
	if (REG16_GET_BIT(0xb880048a, BIT15)) {
		if (ic == 0x15) 
			frequency = REG16_GET_FIELD2(0xb880048a, 0, 15) * 12;
		else if (ic == 0x16 || ic == 0x17)
			frequency = REG16_GET_FIELD2(0xb880048a, 0, 15) * 24;
	}

	snprintf(pbuf, 80,"\nDDR Info:\n\tType:\tDDR%lu\n\tSize:\t%luM\n\tClock:\t%luMHz\n\n",
				 type, size, frequency);

}

static void GetMemInfoHc17(char *pbuf)
{
	#define DDRPHY_BASE  0xb883e000

	uint32_t reg480, reg484, reg488;
	uint32_t frac, n, refDiv;
	uint32_t frequency, type, size;
	uint32_t dcr, ddrMode, cfgMem, cSize;

	reg480 = REG32_READ(CHIP_SYS_IO + 0x480);
	reg484 = REG32_READ(CHIP_SYS_IO + 0x484);
	reg488 = REG32_READ(CHIP_SYS_IO + 0x488);

	frac = reg484 & 0xFFFFFF;
	n = (reg488 >> 16) & 0x1FFF;
	refDiv = reg488 & 0x3F;

	if (refDiv == 0) {
		frequency = 0;
	} else {
		frequency = (24 * n) / refDiv;
		if (frac != 0) {
			uint32_t frac_contrib = (24 * (frac / 65536)) / (refDiv * 256);
			frequency += frac_contrib;
		}
	}

	dcr = REG32_READ(DDRPHY_BASE + 0x0044);
	ddrMode = dcr & 0x7;

	switch (ddrMode) {
	case 1:
		type = 1;
		break;
	case 2:
		type = 2;
		break;
	case 3:
		type = 3;
		break;
	default:
		type = 0;
		break;
	}

	cfgMem = REG32_READ(DMCTRL_BASE + 0x0000);
	cSize = cfgMem & 0x7;

	switch (cSize) {
	case 0:
		size = 16;
		break;
	case 1:
		size = 32;
		break;
	case 2:
		size = 64;
		break;
	case 3:
		size = 128;
		break;
	case 4:
		size = 256;
		break;
	case 5:
		size = 512;
		break;
	default:
		size = 0;
		break;
	}

	printf("\nDDR Info:\n");

	char ddrTypeStr[32];
	if (type > 0) {
		snprintf(ddrTypeStr, sizeof(ddrTypeStr)-1, "\ttype:\tDDR%ld\n", type);
	} else {
		snprintf(ddrTypeStr, sizeof(ddrTypeStr)-1, "\ttype:\tUnknown\n");
	}

	snprintf(pbuf, 80,"\nDDR Info:\n%s\tSize:\t%luM\n\tClock:\t%luMHz\n\n",
				 ddrTypeStr, size, frequency);

}

static void GetHwInfo(char *info)
{
	char buf[256];
	int len = 0;

	//OS
	memset(buf, 0, 256);
#ifdef __linux__	
	sprintf(buf, "OS: linux\n");
#else
	sprintf(buf, "OS: rtos\n");
#endif	
	memcpy(info + len, buf, strlen(buf));
	len += strlen(buf);

	memset(buf, 0, 256);
	GetCpuInfo(buf);
	memcpy(info+len, buf, strlen(buf));
	len += strlen(buf);
	
	//mem info
	memset(buf, 0, 256);
	HsvcChipId chipId = HsvcGetChipId();
	if (chipId == HSVC_CHIP_ID_HC17XX) {
		GetMemInfoHc17(buf);
	} else {
		GetMemInfo(buf);
	}
	memcpy(info + len, buf, strlen(buf));
	len += strlen(buf);
	
	memset(buf, 0, 256);
	GetLcdInfo(buf);
	memcpy(info + len, buf, strlen(buf));
	len += strlen(buf);
	
	if (chipId == HSVC_CHIP_ID_HC17XX) {
		//Get width and height of VCP0 src
		uint32_t dvX = REG32_READ(0xB88090AC);
		uint32_t dvY = REG32_READ(0xB88090B0);
		uint32_t dvW = (dvX >> 16) & 0xFFF - (dvX & 0xFFF);
		uint32_t dvH = (dvY >> 16) & 0xFFF - (dvY & 0xFFF);
		snprintf(info + len, 32, "Dview: %ux%u\n", (unsigned int)dvW, (unsigned int)dvH);
	} else {
		uint32_t dv = REG32_READ(0xB880817C);
		snprintf(info + len, 32, "Dview: %ux%u\n", (unsigned int)dv&0xffff, (unsigned int)(dv>>16)&0xffff);
	}
}

#ifdef __linux__
#include <sys/mman.h>
#define SYSTEM_WDT_ADDR (0xb8818500 & 0x1fffffff)
#define PAGE_SIZE 4096
#define PAGE_ADDR_ALIGN(addr)  (addr & ~(uint32_t)(PAGE_SIZE - 1))
#define PAGE_ADDR_OFFSET(addr)  (addr & (PAGE_SIZE - 1))

typedef struct {
    void *virtAddr;
    int wdtFd;
    void *mapAddr;
} WdtMmapInfo;
static WdtMmapInfo mWdtMmap = {0};

void SysMgrHwWatchdogMmapOpen(void)
{
    uint32_t addrAlign = 0;
    uint32_t addrOffset = 0;
    void *mapAddr = 0;
    void *virtAddr = 0;

    if (mWdtMmap.mapAddr)
        return;

    int fd =  open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0)
        return;

    addrAlign = PAGE_ADDR_ALIGN(SYSTEM_WDT_ADDR);
    addrOffset = PAGE_ADDR_OFFSET(SYSTEM_WDT_ADDR);

    //size and address should be aligned page size(4096)
    mapAddr = (void*)mmap(NULL, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, addrAlign);
    if (0 == (uint32_t)mapAddr || 0xFFFFFFFF == (uint32_t)mapAddr)
        return;

    virtAddr = (char*)mapAddr + addrOffset;

    mWdtMmap.mapAddr = mapAddr;
    mWdtMmap.wdtFd = fd;
    mWdtMmap.virtAddr = virtAddr;

}

static void SysMgrHwWatchdogReboot(void)
{
    volatile uint32_t baseAddr = 0;
    if (!mWdtMmap.mapAddr){
        printf("%s(), No mmap!", __func__);
        return;
    }

    baseAddr = (uint32_t)(mWdtMmap.virtAddr);

	if (HsvcGetChipId() == HSVC_CHIP_ID_HC17XX) {
		*(uint32_t*)(baseAddr + 0x1c) = 0x1ACCE551; //enable write protect
		*(uint32_t*)(baseAddr) = 0xfffffff0;
		*(uint32_t*)(baseAddr + 4) = 0x02;
		*(uint32_t*)(baseAddr + 8) = 0xc100;
		*(uint32_t*)(baseAddr + 0x1c) = 0x1c;
	} else {
		*(uint32_t*)baseAddr = 0xfffffffa;
		*(uint32_t*)(baseAddr+4) = 0x26;
	}
}
#endif

static void SysMgrReboot(void)
{
	SysMgrPrepareStandby();

	SysMgrWatchdogStop();

	printf("%s() reboot!\n", __func__);
#ifdef __linux__	 
	//here should improve, use mmap or other function.
	//system("reboot");
	SysMgrHwWatchdogMmapOpen();
	SysMgrHwWatchdogReboot();
#else
	extern int reset(void);
	reset();
#endif    
	
}

static void SysMgrPrepareStandby(void)
{
	Identity reqId = INVALID_IDENTITY;

	//mute audio
	reqId = SAMGR_GetIdentity(HSVC_AUDIOMGR_SERVICE, NULL);	
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = { 
			.msgId = HSVC_AUDIOMGR_MSG_SET_OUTPUT_MUTE, 
			.data = (void*)1};
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, NULL);
	}

	reqId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);	
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = { 0, };

		request.msgId = HSVC_DISPLAYMGR_MSG_ENTER_STANDBY;
		request.data = (void*)0;
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, NULL);

	}

	//stop cvbs rx
	reqId = SAMGR_GetIdentity(HSVC_CVBSRX_SERVICE, NULL);
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = { .msgId = HSVC_CVBSRX_MSG_STOP, };
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, NULL);
	}
	
#ifdef CONFIG_HSVC_HDMIRX_CEC
	reqId = SAMGR_GetIdentity(HSVC_HDMIRX_SERVICE, NULL);
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = { .msgId = HSVC_HDMIRX_CEC_MSG_STANDBY, };
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, NULL);
	}
#endif

	//stop hdmi rx
	reqId = SAMGR_GetIdentity(HSVC_HDMIRX_SERVICE, NULL);
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = { .msgId = HSVC_HDMIRX_MSG_EXIT, };
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, NULL);
	}
	
	//usb power supply?
	//wifi dongle power supply?
}

static volatile bool g_btStandbySet = false;
static void BtPmuCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_BT_MSG_STANDBY_ENTER) {
		if (0 == response->data)
			g_btStandbySet = true;
		else
			g_btStandbySet = false;
	}
}

static bool SysMgrBtPmuStandby(void)
{
	Identity reqId = INVALID_IDENTITY;

	g_btStandbySet = false;
	reqId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);	
	if (reqId.serviceId != INVALID_INDEX) {
		Request request = {
			.msgId = HSVC_BT_MSG_STANDBY_ENTER, 
			.data = NULL };
		SAMGR_SendRequestSync((const Identity *)&reqId, &request, BtPmuCallback);
	}

	return g_btStandbySet;
}

static int SysMgrWatchdogStart(void)
{
	if (g_wdtHdl)
		return -1;

	if (hudi_watchdog_open(&g_wdtHdl)) {
		hsvc_log(HSVC_LL_WARNING, "%s():watchdog start fail", __func__);
		return -1;
	}

	if (hudi_watchdog_timeout_set(g_wdtHdl, WATCHDOG_TIMEOUT_MS))
		return -1;

	return hudi_watchdog_start(g_wdtHdl);
}

static int SysMgrWatchdogFeed(void)
{
	if (!g_wdtHdl)
		return -1;

	return hudi_watchdog_alive_keep(g_wdtHdl);
}

static int SysMgrWatchdogStop(void)
{
	if (!g_wdtHdl)
		return -1;

	int rc = hudi_watchdog_stop(g_wdtHdl);

	g_wdtHdl = NULL;

	return rc;
}

static void SysMgrEnterStandby(void)
{
	printf("%s() enter!\n", __func__);

	SysMgrPrepareStandby();

	hsvc_log(HSVC_LL_NOTICE, "%s(): start standby!", __func__);

	SysMgrWatchdogStop();

	//Enter bluetooth standby, power off CPU power supply
	if (SysMgrBtPmuStandby()) {
		hsvc_log(HSVC_LL_NOTICE, "%s(): Enter BT standby!", __func__);
	}

	hudi_handle handle = NULL;
	if (0 == hudi_standby_open(&handle)) {
		hsvc_log(HSVC_LL_NOTICE, "%s(): hudi_standby_enter()!", __func__);
		hudi_standby_enter(handle);
		hudi_standby_close(handle);
	} else {
		hsvc_log(HSVC_LL_ERROR, "%s(): Open standby failed!", __func__);
	}
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_SYSMGR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_SYSMGR_MSG_OPEN_SESSION: {
		break;
	}
	case HSVC_SYSMGR_MSG_REBOOT: {
		SysMgrReboot();
		break;
	}
	case HSVC_SYSMGR_MSG_STANDBY: {
		SysMgrEnterStandby();
		break;
	}
	case HSVC_SYSMGR_MSG_WATCHDOG_START: {
		int ret;
		ret = SysMgrWatchdogStart();
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_SYSMGR_MSG_WATCHDOG_FEED: {
		int ret;
		ret = SysMgrWatchdogFeed();
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_SYSMGR_MSG_WATCHDOG_STOP: {
		int ret;
		ret = SysMgrWatchdogStop();
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_SYSMGR_MSG_GET_HW_INFO: {
		HsvcSysMgrHwInfo *hwInfo = (HsvcSysMgrHwInfo*)malloc(sizeof(HsvcSysMgrHwInfo));
		GetHwInfo(hwInfo->info);

		Response response = { .data = (void *)hwInfo, .len = sizeof(HsvcSysMgrHwInfo) };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_SYSMGR_MSG_GET_CHIP_ID: {
		HsvcChipId chipId = HsvcGetChipId();
		Response response = { .data = (void *)(uintptr_t)chipId, .len = 0 };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_sysMgrService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_sysMgrService);
	hsvc_log(HSVC_LL_INFO, "Register SysMgr Service");
}

SYSEX_SERVICE_INIT(Init);
