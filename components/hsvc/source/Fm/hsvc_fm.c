#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#endif
#include <log_inner.h>
#include "hsvc_fm.h"
#include "hsvc_com.h"
#include <nuttx/i2c/i2c_master.h>

#if defined(CONFIG_HSVC_QN_8035) && defined(CONFIG_HSVC_GF35)
#error "Only one FM chip can be selected."
#elif defined(CONFIG_HSVC_QN_8035)
#include "qn8035/qn8035_drv.h"
#elif defined(CONFIG_HSVC_GF35)
#include "gf35/gf35_dr.h"
#else
#error "FM driver is not selected."
#endif

static int fd_group[4] = { -1, -1, -1, -1 };
static int fd_refs[4] = { 0 };
static pthread_mutex_t i2c_mutex = PTHREAD_MUTEX_INITIALIZER;
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(a[0]))

/* _Fm_* macro mappings are defined in hsvc_fm.h (chip-conditional) */

static void HsvcFm_delay_ms(uint16_t ms)
{	
    usleep(ms * 1000);
}

static int fm_get_i2c_from_dts(void)
{
    int np;
    u32 i2c_idx = 0;

    np = fdt_get_node_offset_by_path("/hcrtos/fm_qn8035");
    if (np < 0) {
        hsvc_log(HSVC_LL_ERROR, "fm_qn8035 node not found, use default i2c=2\n");
        return i2c_idx;
    }

    fdt_get_property_u_32_index(np, "iic_index", 0, &i2c_idx);
    hsvc_log(HSVC_LL_INFO, "fm qn8035 use I2C %d from dts\n", i2c_idx);

    return i2c_idx;
}

#ifdef CONFIG_HSVC_GF35
static int fm_gf35_get_i2c_from_dts(void)
{
    int np;
    u32 i2c_idx = 0;

    np = fdt_get_node_offset_by_path("/hcrtos/fm_gf35");
    if (np < 0) {
        hsvc_log(HSVC_LL_ERROR, "fm_gf35 node not found, use default i2c=2\n");
        return i2c_idx;
    }

    fdt_get_property_u_32_index(np, "iic_index", 0, &i2c_idx);
    hsvc_log(HSVC_LL_INFO, "fm gf35 use I2C %d from dts\n", i2c_idx);

    return i2c_idx;
}
#endif

static int HsvcFmI2cOpen(HSVC_FM_I2C_ID id)
{
    if (id == HSVC_FM_I2C_ID_NONE)
        return -1;

    int index = fm_get_i2c_from_dts();

    if (index < 0 || index >= ARRAY_SIZE(fd_group)) {
        hsvc_log(HSVC_LL_ERROR, "Invalid I2C index: %d\n", index);
        return -1;
    }

    pthread_mutex_lock(&i2c_mutex);

    if (fd_group[index] >= 0) {
        fd_refs[index]++;
        pthread_mutex_unlock(&i2c_mutex);
        return 0;
    }

    char path[32] = {0};
    snprintf(path, sizeof(path), "/dev/i2c%d", index); 
    hsvc_log(HSVC_LL_INFO, "FM open I2C: %s\n", path);

    int fd = open(path, O_RDWR);
    if (fd < 0) {
        hsvc_log(HSVC_LL_ERROR, "open %s failed\n", path);
        pthread_mutex_unlock(&i2c_mutex);
        return -2;
    }

    fd_group[index] = fd;
    fd_refs[index]++;

    pthread_mutex_unlock(&i2c_mutex);
    return 0;
}

static int HsvcFmI2cClose(HSVC_FM_I2C_ID id)
{
    if (id == HSVC_FM_I2C_ID_NONE)
        return -1;

    int index = id - 1;
    if (index < 0 || index >= ARRAY_SIZE(fd_group)) {
        hsvc_log(HSVC_LL_DEBUG, "Invalid I2C ID: %d (index out of range)\n", id);
        return -1;
    }

    pthread_mutex_lock(&i2c_mutex);

    if (fd_group[index] == -1) {
        pthread_mutex_unlock(&i2c_mutex);
        return -1;  
    }

    if (fd_refs[index] <= 0) {
        pthread_mutex_unlock(&i2c_mutex);
        return -2; 
    }

    fd_refs[index]--;
    if (fd_refs[index] == 0) {
        close(fd_group[index]);
        fd_group[index] = -1;
    }

    pthread_mutex_unlock(&i2c_mutex);
    return 0;
}

static HsvcFmI2cTransferResp *HsvcFmI2cTransfer(HsvcFmI2cReq *req, int *rlen)
{
    int i, index = req->id - 1;
    struct i2c_transfer_s xfer;
    struct i2c_msg_s msg[3] = { 0 };
    HsvcFmI2cTransferResp *resp = NULL;
    uint8_t *buffer = req->buffer; 
    int total_read_len = 0;

    if (req->id == HSVC_FM_I2C_ID_NONE || fd_group[index] == -1) {
        return NULL;
    }

    if (req->msgc > 3) {
        return NULL;
    }

    xfer.msgc = req->msgc;

    for (i = 0; i < xfer.msgc; i++) {
        if (req->msgv[i].flags == 1) {  
            total_read_len += req->msgv[i].length;
        }
    }
    
    if (total_read_len > 0) {
        resp = (HsvcFmI2cTransferResp *)malloc(sizeof(HsvcFmI2cTransferResp) + total_read_len);
        if (!resp) {
            return NULL;
        }
        memset(resp, 0, sizeof(HsvcFmI2cTransferResp) + total_read_len);
        if (rlen) {
            *rlen = total_read_len;
        }
    }

    uint8_t *write_buffer_ptr = buffer;
    uint8_t *read_buffer_ptr = resp ? resp->HsvcFmI2cReadData : NULL;

    for (i = 0; i < xfer.msgc; i++) {
        msg[i].addr = req->msgv[i].addr;
        msg[i].flags = req->msgv[i].flags;
        msg[i].length = req->msgv[i].length;
        if (msg[i].flags == 0) { 
            msg[i].buffer = (char *)write_buffer_ptr;
            write_buffer_ptr += req->msgv[i].length;
        } else {  
            if (read_buffer_ptr) {
                msg[i].buffer = (char *)read_buffer_ptr;
                read_buffer_ptr += req->msgv[i].length;
            } else {
                if (resp) free(resp);
                return NULL;
            }
        }
    }
    xfer.msgv = msg;
	int ioctl_ret = ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
    if (ioctl_ret < 0) {
        if (resp) {
            free(resp);
            resp = NULL;
        }
    } 
    return resp;
}

int HsvcFmI2cWrite(uint8_t reg, uint8_t value)
{
    const uint8_t FM_CHIP_ADDR = 0x20;
    if (reg > 0xFF || value > 0xFF) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcFmWriteReg: ERROR - Invalid reg/value (reg=0x%02X, val=0x%02X)\n", reg, value);
        return -1;
    }

    int index = fm_get_i2c_from_dts();

    uint8_t write_buf[2] = {reg, value};
    struct i2c_msg_s msg = {0};
    struct i2c_transfer_s xfer = {0};
    
    msg.addr = FM_CHIP_ADDR >> 1;   
    msg.flags = 0;           
    msg.length = 2;           
    msg.buffer = (char *)write_buf; 
    
    xfer.msgc = 1;             
    xfer.msgv = &msg;
    int ret = ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
    if (ret < 0) {
        hsvc_log(HSVC_LL_DEBUG, "  ERROR: ioctl failed, ret=%d, errno=%d (%s)\n", ret, errno, strerror(errno));
        return -1;
    }
    return 0;
}

uint8_t HsvcFmI2cRead(uint8_t reg)
{
    const uint8_t FM_CHIP_ADDR_WRITE = 0x20 >> 1; 
    const uint8_t FM_CHIP_ADDR_READ = 0x21 >> 1;   

    int index = fm_get_i2c_from_dts();

    if (reg > 0xFF ) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcFmI2cRead: ERROR - Invalid reg=0x%02X or NULL value pointer\n", reg);
        return -1;
    }
    struct i2c_msg_s msg[2] = {0};
    struct i2c_transfer_s xfer = {0};
    
    uint8_t write_buf[1] = {reg};    
    uint8_t read_buf[1] = {0};       
    
    msg[0].addr = FM_CHIP_ADDR_WRITE; 
    msg[0].flags = 0;                
    msg[0].length = 1;              
    msg[0].buffer = (char *)write_buf;
    
    msg[1].addr = FM_CHIP_ADDR_READ;  
    msg[1].flags = 1;               
    msg[1].length = 1;               
    msg[1].buffer = (char *)read_buf;
    
    xfer.msgc = 2;                 
    xfer.msgv = msg;

    int ret = ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
    if (ret < 0) {
        hsvc_log(HSVC_LL_DEBUG, "  ERROR: ioctl failed, ret=%d, errno=%d (%s)\n", 
               ret, errno, strerror(errno));
        return -1;
    }
    return read_buf[0];
}

int HsvcFmI2cSetRegBit(uint8_t reg, uint8_t bitMask, uint8_t data_val)
{
	uint8_t temp;
	temp = HsvcFmI2cRead(reg);
	temp &= (uint8_t)(~bitMask);
	temp |= data_val & bitMask;
	return HsvcFmI2cWrite(reg, temp);
}

#ifdef CONFIG_HSVC_GF35
/*===========================================================================*/
/* GF35 16-bit I2C Write
 * Protocol: START, dev_addr(W)=0x30, reg_addr, data[15:8], data[7:0], STOP
 *===========================================================================*/
int HsvcGf35I2cWrite16(uint8_t reg, uint16_t value)
{
    const uint8_t GF35_CHIP_ADDR = GF35_I2C_ADDR_SHIFTED;

    int index = fm_gf35_get_i2c_from_dts();
    if (index < 0 || index >= ARRAY_SIZE(fd_group) || fd_group[index] == -1) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcGf35I2cWrite16: I2C not open\n");
        return -1;
    }

    uint8_t write_buf[3] = { reg, (uint8_t)(value >> 8), (uint8_t)(value & 0xFF) };
    struct i2c_msg_s msg = {0};
    struct i2c_transfer_s xfer = {0};

    msg.addr   = GF35_CHIP_ADDR;
    msg.flags  = 0;                  /* Write */
    msg.length = 3;
    msg.buffer = (char *)write_buf;

    xfer.msgc = 1;
    xfer.msgv = &msg;

    int ret = ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
    if (ret < 0) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcGf35I2cWrite16: ioctl failed, ret=%d, errno=%d\n",
                 ret, errno);
        return -1;
    }
    return 0;
}

/*===========================================================================*/
/* GF35 16-bit I2C Read
 * Protocol: START, 0x30(W), reg_addr, STOP,
 *           START, 0x30(R), data[15:8], data[7:0], STOP
 *===========================================================================*/
int HsvcGf35I2cRead16(uint8_t reg, uint16_t *value)
{
    const uint8_t GF35_CHIP_ADDR = GF35_I2C_ADDR_SHIFTED;

    if (!value)
        return -1;

    int index = fm_gf35_get_i2c_from_dts();
    if (index < 0 || index >= ARRAY_SIZE(fd_group) || fd_group[index] == -1) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcGf35I2cRead16: I2C not open\n");
        return -1;
    }

    uint8_t reg_buf[1] = { reg };
    uint8_t read_buf[2] = { 0, 0 };
    struct i2c_msg_s msg[2] = {0};
    struct i2c_transfer_s xfer = {0};

    /* First message: write register address */
    msg[0].addr   = GF35_CHIP_ADDR;
    msg[0].flags  = 0;                  /* Write */
    msg[0].length = 1;
    msg[0].buffer = (char *)reg_buf;

    /* Second message: read 2 bytes of data */
    msg[1].addr   = GF35_CHIP_ADDR;
    msg[1].flags  = 1;                  /* Read */
    msg[1].length = 2;
    msg[1].buffer = (char *)read_buf;

    xfer.msgc = 2;
    xfer.msgv = msg;

    int ret = ioctl(fd_group[index], I2CIOC_TRANSFER, &xfer);
    if (ret < 0) {
        hsvc_log(HSVC_LL_DEBUG, "HsvcGf35I2cRead16: ioctl failed, ret=%d, errno=%d\n",
                 ret, errno);
        return -1;
    }

    *value = ((uint16_t)read_buf[0] << 8) | read_buf[1];
    return 0;
}

/*===========================================================================*/
/* GF35 I2C Open - open I2C bus for GF35
 *===========================================================================*/
int HsvcGf35I2cOpen(void)
{
    int index = fm_gf35_get_i2c_from_dts();

    if (index < 0 || index >= ARRAY_SIZE(fd_group)) {
        hsvc_log(HSVC_LL_ERROR, "GF35: Invalid I2C index: %d\n", index);
        return -1;
    }

    pthread_mutex_lock(&i2c_mutex);

    if (fd_group[index] >= 0) {
        fd_refs[index]++;
        pthread_mutex_unlock(&i2c_mutex);
        return 0;
    }

    char path[32] = {0};
    snprintf(path, sizeof(path), "/dev/i2c%d", index);
    hsvc_log(HSVC_LL_INFO, "GF35: open I2C: %s\n", path);

    int fd = open(path, O_RDWR);
    if (fd < 0) {
        hsvc_log(HSVC_LL_ERROR, "GF35: open %s failed\n", path);
        pthread_mutex_unlock(&i2c_mutex);
        return -2;
    }

    fd_group[index] = fd;
    fd_refs[index]++;

    pthread_mutex_unlock(&i2c_mutex);
    return 0;
}

/*===========================================================================*/
/* GF35 I2C Close - close I2C bus for GF35
 *===========================================================================*/
int HsvcGf35I2cClose(void)
{
    int index = fm_gf35_get_i2c_from_dts();

    if (index < 0 || index >= ARRAY_SIZE(fd_group)) {
        hsvc_log(HSVC_LL_DEBUG, "GF35: Invalid I2C index: %d\n", index);
        return -1;
    }

    pthread_mutex_lock(&i2c_mutex);

    if (fd_group[index] == -1) {
        pthread_mutex_unlock(&i2c_mutex);
        return -1;
    }

    if (fd_refs[index] <= 0) {
        pthread_mutex_unlock(&i2c_mutex);
        return -2;
    }

    fd_refs[index]--;
    if (fd_refs[index] == 0) {
        close(fd_group[index]);
        fd_group[index] = -1;
    }

    pthread_mutex_unlock(&i2c_mutex);
    return 0;
}
#endif /* CONFIG_HSVC_GF35 */

static void FmSetMute(uint8_t On)	
{	
    _Fm_SetMute(On);
}

static void FmSetVol(uint8_t vol)
{
   _Fm_SetVol(vol);
}

static uint16_t FmGetCh() 
{
    return _Fm_GetCh();
}

static void FmSetCh(unsigned short ch) 
{
    _Fm_SetCh(ch);
}

static uint16_t FmGetChFrq(void)
{
    return _Fm_GetCh();
}

static void FmSetTuneToCh(uint32_t ch)
{
    _Fm_TuneToCH(ch);
}	

static int FmGetRssi(uint16_t ch) 
{    
    return _Fm_GetRssi(ch);
}

static void FmSensitivity(uint8_t th)
{
    _Fm_SetSensitivity(th);
}

static int FmDevInit()
{
    return _Fm_Init();
}

static int FmSetSysMode(unsigned short mode)
{
    _Fm_SetSysMode(mode);
}

static uint8_t FmRxValidCh(uint16_t freq, uint8_t step)
{
   return _Fm_RxValidCh(freq,step);
}

static uint16_t FmRXSeekCH(uint16_t start, uint16_t stop, uint8_t step, uint8_t db, uint8_t up)
{
   return _Fm_RXSeekCH(start, stop, step, db, up);
}

static uint8_t FmRXSeekChAll(uint16_t start, uint16_t stop, uint8_t step, uint8_t db, uint8_t up)
{
   return _Fm_RXSeekCHAll(start, stop, step, db, up);
}

static void FmSetCountry(uint8_t country)
{
    _Fm_SetCountry(country);
}

static void FmSetStereo(uint8_t stereo)
{
    _Fm_SetStereo(0x01, stereo ? 0 : 1);  /* 0x01=MONO config: 0=stereo, 1=mono */
}

static uint8_t FmCheckChannel(uint16_t freq)
{
#if defined(CONFIG_HSVC_GF35)
	/* GF35: Use FM_TRUE hardware detection (same algorithm as GF35_Test_ScanFMTrue).
	 * Tune to frequency, wait for STC, then check the FM_TRUE bit from the status
	 * register.  FM_TRUE is a composite indicator — the chip asserts it only when
	 * RSSI, SNR, pilot tone, and other seek thresholds are all satisfied. */
		GF35_SetFreq(freq);

	/* Wait for STC (Seek/Tune Complete) — 1000ms timeout for band-edge PLL settling */
	uint16_t status = 0;
	uint8_t timeout;
	for (timeout = 100; timeout > 0; timeout--) {
		GF35_DelayMs(10);
		HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
		if (status & GF35_STATUS_STC)
			break;
	}
		/* Fallback: re-read status if STC timed out */
		if (timeout == 0) {
		GF35_DelayMs(10);
		HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
		}

	uint8_t fmTrue = (status & GF35_STATUS_FM_TRUE) ? 1 : 0;

	if (fmTrue) {
		uint8_t rssi   = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
		uint8_t stereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;

		if (g_channel_count < MAX_CHANNELS) {
			g_channels[g_channel_count].freq    = freq;
			g_channels[g_channel_count].rssi    = rssi;
			g_channels[g_channel_count].stereo  = stereo;
			g_channels[g_channel_count].quality = rssi + (stereo ? 5 : 0);
			g_channels[g_channel_count].valid   = 1;
			g_channel_count++;
			return 1;
		}
	}
	return 0;
#elif defined(CONFIG_HSVC_QN_8035)
	uint8_t rssi = _Fm_GetRssi(freq);
	if (rssi > RSSI_THRESHOLD) {
		uint8_t status1 = HsvcFmI2cRead(STATUS1);
		uint8_t stereo = (status1 & 0x01) ? 1 : 0;
		if (g_channel_count < MAX_CHANNELS && rssi > 100) {
            g_channels[g_channel_count].freq = freq;
            g_channels[g_channel_count].rssi = rssi;
            g_channels[g_channel_count].stereo = stereo;
			g_channels[g_channel_count].quality = rssi + (stereo ? 5 : 0);
			g_channels[g_channel_count].valid = 1;
			g_channel_count++;
			return 1;
		}
	}
	return 0;
#endif
}

static void FmPlayChannel(uint8_t index)
{
    if (index >= g_channel_count)return;
    FmSetMute(1);
    g_current_index = index;
    g_current_freq = g_channels[index].freq;
    FmSetTuneToCh(g_current_freq);
    FmSetMute(0);
    HsvcFm_delay_ms(1);
#if defined(CONFIG_HSVC_QN_8035)
    uint8_t final_rssi = HsvcFmI2cRead(RSSISIG);
#elif defined(CONFIG_HSVC_GF35)
    uint16_t status;
    HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
    uint8_t final_rssi = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
#endif
}

static void FmNextChannel(void)
{
    if (g_channel_count == 0) { 
        return 0;
    }
    uint8_t next_index = (g_current_index + 1) % g_channel_count;
    FmPlayChannel(next_index);
    return 1;
}

static void FmPrevChannel(void)
{
    if (g_channel_count == 0) {
        return 0;
    }
    
    uint8_t prev_index = (g_current_index == 0) ? 
                        (g_channel_count - 1) : 
                        (g_current_index - 1);
    FmPlayChannel(prev_index);
    return 1;
}

static uint8_t FmScanAllChannels(uint16_t start_freq)
{
    FmSetMute(1);
    g_channel_count = 0;
    uint8_t best_index = 0;
    uint8_t best_quality = 0;
    for (uint16_t freq = start_freq; 
         freq <= 10800 && g_channel_count < MAX_CHANNELS; 
         freq += SCAN_STEP) {
        
        FmCheckChannel(freq);
        HsvcFm_delay_ms(1);
        
        if (g_channel_count > 0) {
            uint8_t last_index = g_channel_count - 1;
            if (g_channels[last_index].quality > best_quality) {
                best_quality = g_channels[last_index].quality;
                best_index = last_index;
            }
        }
    }
    if (g_channel_count > 0) {
        FmPlayChannel(best_index);
        return g_channel_count;
    } else {
        FmSetTuneToCh(DEFAULT_FREQ);
        return 0;
    }
}

static void FmCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

    _Fm_SetSysMode(FM_MODE_SLEEP);
    hsvc_log(HSVC_LL_DEBUG, "FmCloseSession sessionId=%d\n", sessionId);
}

static int FmOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

    hsvc_log(HSVC_LL_DEBUG, "FmOpenSession sessionId=%d\n", sessionId);

    int ret = FmDevInit();
    if (ret < 1) {
        hsvc_log(HSVC_LL_DEBUG, "OpenSession fm_init failed ret=%d\n", ret);
        return ret;
    }
	Binder binder = {
		.OnSessionClosed = FmCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "Fm");
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_FM_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
    
    Topic topic = TOPIC_HSVC_FM_NOTIFY;
    SAMGR_AddTopic(&topic);

	return true;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	switch (msg->msgId) {
    case HSVC_FM_MSG_OPEN_SESSION: {
		int ret = FmOpenSession((int)msg->data);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break; 
	}
	case HSVC_FM_I2C_MSG_OPEN: {
#if defined(CONFIG_HSVC_QN_8035)
		int ret = HsvcFmI2cOpen((int)msg->data);
#elif defined(CONFIG_HSVC_GF35)
		int ret = HsvcGf35I2cOpen();
#endif
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_I2C_MSG_CLOSE: {
#if defined(CONFIG_HSVC_QN_8035)
		int ret = HsvcFmI2cClose((int)msg->data);
#elif defined(CONFIG_HSVC_GF35)
		int ret = HsvcGf35I2cClose();
#endif
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_I2C_MSG_TRANSFER: {
		int rlen = 0;
		HsvcFmI2cTransferResp *resp = HsvcFmI2cTransfer((HsvcFmI2cReq *)msg->data, &rlen);
		Response response = { .data = (void*)resp, .len = rlen, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_I2C_MSG_WRITE: {
		int ret = 0;
		HsvcFmI2cWrite(0x00, 0x81);
        Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
        SAMGR_SendResponse((int)msg, &response);
		break;
	}
	case HSVC_FM_I2C_MSG_READ: {
		int ret = 0;
		uint8_t chip_id = 0;
	    //chip_id = HsvcFmI2cRead(0x06);
        Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
        SAMGR_SendResponse((int)msg, &response);
		break;
		}
	case HSVC_FM_MSG_DEV_INIT: {
		int ret = 0;
        ret = FmDevInit();
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse((int)msg, &response);
		break;
	}
    case HSVC_FM_MSG_DEV_STOP: {
		int ret = 0;
 	    FmSetSysMode(FM_MODE_SLEEP);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse((int)msg, &response);
		break;
	}
	case HSVC_FM_MSG_SET_FREQ: {
		int ret = 0;
		FmSetTuneToCh((uint32_t)msg->data);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_SET_MUTE: {
		int ret = 0;
		FmSetMute((uint8_t)msg->data);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_SET_VOL: {
		int ret = 0;
		FmSetVol((uint8_t)msg->data);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_SCAN_ALL_CHANNELS: {
		int ret = 0;
		ret = FmScanAllChannels(8750);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_SET_SENSITIVITY: {
		int ret = 0;
        uint8_t rate = (uint8_t)msg->data;
        FmSensitivity(rate);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_SEEK_UP: {
		int ret = 0;
		FmPrevChannel();
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_SEEK_DOWN: {
		int ret = 0;
        FmNextChannel();
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_CHECK_CHANNEL_IS_VALID: {
		int ret = 0;
        uint32_t freq = (uint32_t)msg->data;
        ret = FmCheckChannel(freq);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_FM_MSG_RX_SEEK_CHANNEL: {
		int ret = 0;
        FmRXSeekCH(8750,10750,1,0,1);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_RX_QUICK_SEEK_CHANNEL: {
		int ret = 0;
        FmRXSeekChAll(8750,10750,0,0,1);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_GET_CHANNEL_FREQ: {
        FM_ChannelInfo_t *resp = (FM_ChannelInfo_t *)malloc(sizeof(FM_ChannelInfo_t)); 
		if (!resp)
				break;
			memset(resp, 0, sizeof(FM_ChannelInfo_t));
	        resp->freq = _Fm_GetCh();
#if defined(CONFIG_HSVC_GF35)
			{
				/* Read status register for RSSI, stereo, and FM_TRUE */
				uint16_t status = 0;
				HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
				resp->rssi   = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
				resp->stereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;
				resp->valid  = (status & GF35_STATUS_FM_TRUE) ? 1 : 0;
			}
#else
	        resp->rssi = _Fm_GetRssi(resp->freq);
#endif
			Response response = { .data = (void *)resp, .len = sizeof(FM_ChannelInfo_t) };
			SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_SET_COUNTRY: {
		int ret = 0;
        uint8_t country = (uint8_t)msg->data;
        FmSetCountry(country);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}
    case HSVC_FM_MSG_SET_STEREO: {
		int ret = 0;
        uint8_t stereo = (uint8_t)msg->data;
        FmSetStereo(stereo);
		Response response = { .data = (void*)(intptr_t)(ret < 0 ? -1 : 0), .len = 0, };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_fmService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void ServiceInit(void)
{
    SAMGR_GetInstance()->RegisterService(&g_fmService);
    hsvc_log(HSVC_LL_INFO, "Register FM Service");
}

SYSEX_SERVICE_INIT(ServiceInit);



#if 0
/*======================================================================*/
/* FM 串口测试命令 (console commands)
   用法: 串口输入 FM8035_<命令> [参数]
   例:  FM8035_SetFreq 9510   → 调到95.10MHz
        FM8035_Seek 1         → CCA向上搜台
        FM8035_Scan           → 全频段扫描
        FM8035_FullTest       → 完整测试序列
/*======================================================================*/

static int Test_ChipId(int argc, char **argv)
{
    (void)argc; (void)argv;
    printf("\n========== FM8035 ChipID ==========\n");
    if (HsvcFmI2cOpen(HSVC_FM_I2C_ID_0) < 0) {
        printf("[FAIL] I2C open\n"); return -1;
    }
    uint8_t c1  = HsvcFmI2cRead(CID1);
    uint8_t c2  = HsvcFmI2cRead(CID2);
    uint8_t sub = c1 & 0x03;
    uint8_t chip = c2 & 0xFC;
    uint8_t isB  = HsvcFmI2cRead(0x58) & 0x1F;
    printf("  CID1=0x%02X  CID2=0x%02X(chip=0x%02X)  Sub=%s  B=%s\n",
           c1, c2, chip,
           sub==CHIPSUBID_QN8035A0?"A0":sub==CHIPSUBID_QN8035A1?"A1":"?",
           isB==0x13?"YES":"NO");
    __bool ok = GetFMID();
    printf("  GetFMID() = %s\n", ok?"TRUE":"FALSE");
    HsvcFmI2cClose(HSVC_FM_I2C_ID_0);
    printf("========== %s ==========\n\n", ok?"PASS":"FAIL");
    return ok?0:-1;
}

static int Test_Init(int argc, char **argv)
{
    (void)argc; (void)argv;
    printf("\n========== FM8035 Init ==========\n");
    int r = fm_init();
    if (r < 1) { printf("[FAIL] fm_init ret=%d\n", r); return -1; }
    printf("[OK] fm_init\n");
    QND_SetCountry(COUNTRY_CHINA);
    printf("[OK] Country=China (%.1f~%.1fMHz step=%d)\n",
           qnd_CH_START/100.0, qnd_CH_STOP/100.0, qnd_CH_STEP);
    QND_SetSysMode(QND_MODE_FM|QND_MODE_RX);
    QND_RXConfigAudio(QND_CONFIG_MONO, 1);
    QND_RXConfigAudio(QND_CONFIG_VOLUME, 30);
    printf("[OK] Audio: mono vol=30\n");
    printf("========== PASS ==========\n\n");
    return 0;
}

static int Test_SetFreq(int argc, char **argv)
{
    uint16_t f = DEFAULT_FREQ;
    if (argc>=2) f = (uint16_t)atoi(argv[1]);
    printf("\n========== FM8035 Tune %.2f MHz ==========\n", f/100.0);
    QNF_SetMute(1);
    QND_TuneToCH(f);
    usleep(50*1000);
    QNF_SetMute(0);
    uint16_t af = QNF_GetCh();
    uint8_t r = HsvcFmI2cRead(RSSISIG);
    uint8_t s = HsvcFmI2cRead(SNR);
    uint8_t st= HsvcFmI2cRead(STATUS1);
    printf("  Actual: %.2f MHz %s\n", af/100.0,
           (af>=f-5&&af<=f+5)?"(lock)":"(UNLOCK)");
    printf("  RSSI=%d SNR=%d %s CCA_FAIL=%s\n", r, s,
           (st&ST_MO_RX)?"MONO":"STEREO",
           (st&RXCCA_FAIL)?"YES":"NO");
    printf("========== RSSI=%d ==========\n\n", r);
    return 0;
}

static int Test_SetVol(int argc, char **argv)
{
    uint8_t v = 20;
    if (argc>=2) v = (uint8_t)atoi(argv[1]);
    if (v>40) v=40;
    printf("\n========== FM8035 Vol=%d/40 ==========\n", v);
    /* qn8035_drv.c内 QNF_SetVol 做了映射 */
    if (v==0) QNF_SetMute(1);
    else { QNF_SetMute(0); /* use VOL_CTL directly since QNF_SetVol is static */
           uint8_t rv = HsvcFmI2cRead(VOL_CTL);
           uint8_t mv = (v>=40)?47:(v*47)/40;
           if (mv==0) mv=1;
           rv = (rv&0x3F)|((mv/6)&0x07)|(((5-mv%6)<<3)&0x38);
           HsvcFmI2cWrite(VOL_CTL, rv); }
    uint8_t reg = HsvcFmI2cRead(VOL_CTL);
    printf("  VOL_CTL=0x%02X %s\n", reg, (reg&0x80)?"MUTED":"UNMUTED");
    printf("========== PASS ==========\n\n");
    return 0;
}

static int Test_SetMute(int argc, char **argv)
{
    uint8_t m = 1;
    if (argc>=2) m = (uint8_t)atoi(argv[1])&1;
    printf("\n========== FM8035 %s ==========\n", m?"MUTE":"UNMUTE");
    QNF_SetMute(m);
    printf("[OK]\n========== PASS ==========\n\n");
    return 0;
}

static int Test_Seek(int argc, char **argv)
{
    uint8_t dir = 1;
    if (argc>=2) dir = (uint8_t)atoi(argv[1])&1;
    uint16_t cur = QNF_GetCh();
    uint16_t st = dir?(cur+qnd_StepTbl[qnd_CH_STEP]):(cur-qnd_StepTbl[qnd_CH_STEP]);
    uint16_t sp = dir?qnd_CH_STOP:qnd_CH_START;
    printf("\n========== FM8035 CCA Seek %s ==========\n", dir?"UP":"DOWN");
    printf("  %.2fMHz → %.2f~%.2fMHz\n", cur/100.0, st/100.0, sp/100.0);
    /* 先做噪声地板校准 */
    if (cur==8750) QND_ScanNoiseFloor(8750,8800);
    else if (((cur-8810)%200)==0) QND_ScanNoiseFloor(cur,cur+190);
    uint16_t found = QND_RXSeekCH(st, sp, qnd_CH_STEP, 0, dir);
    if (found==0||found==(uint16_t)-1) {
        printf("  [NOT FOUND]\n");
        QND_TuneToCH(cur);
        printf("========== NO_STATION ==========\n\n");
        return 0;
    }
    uint8_t r = HsvcFmI2cRead(RSSISIG);
    uint8_t s = HsvcFmI2cRead(STATUS1);
    printf("  Found: %.2f MHz RSSI=%d %s\n", found/100.0, r,
           (s&ST_MO_RX)?"MONO":"STEREO");
    printf("========== PASS ==========\n\n");
    return 0;
}

static int Test_Scan(int argc, char **argv)
{
    (void)argc; (void)argv;
    printf("\n========== FM8035 CCA Full Scan ==========\n");
    printf("  Range: %.1f~%.1fMHz step=%d\n",
           qnd_CH_START/100.0, qnd_CH_STOP/100.0, qnd_CH_STEP);
    uint8_t n = QND_RXSeekCHAll(qnd_CH_START, qnd_CH_STOP, qnd_CH_STEP, 0, 1);
    printf("  Found %d stations:\n", n);
    if (n>0) {
        printf("  ----+-----------+------+--------\n");
        for (uint8_t i=0; i<n&&i<QN_CCA_MAX_CH; i++) {
            uint16_t ff = qnd_ChList[i];
            QND_TuneToCH(ff); usleep(30*1000);
            uint8_t rr = HsvcFmI2cRead(RSSISIG);
            uint8_t ss = HsvcFmI2cRead(STATUS1);
            printf("  %2d  | %6.2fMHz | %3d  | %s\n",
                   i+1, ff/100.0, rr, (ss&ST_MO_RX)?"MONO":"STEREO");
        }
        printf("  ----+-----------+------+--------\n");
        QND_TuneToCH(qnd_ChList[0]);
    }
    printf("========== %d stations ==========\n\n", n);
    return n;
}

static int Test_Sensitivity(int argc, char **argv)
{
    uint8_t lv = 0;
    if (argc>=2) lv = (uint8_t)atoi(argv[1]);
    if (lv>9) lv=9;
    printf("\n========== FM8035 Sensitivity Lv=%d ==========\n", lv);
    uint16_t cur = QNF_GetCh();
    QND_ScanNoiseFloor(cur>8800?cur:8750, cur>8800?cur+190:8800);
    QND_RXSetTH(lv);
    printf("  NoiseFloor≈%d  CCA=0x%02X  SNR_TH1=0x%02X  SNR_TH2=0x%02X\n",
           HsvcFmI2cRead(0x3f), HsvcFmI2cRead(CCA),
           HsvcFmI2cRead(CCA_SNR_TH_1), HsvcFmI2cRead(CCA_SNR_TH_2));
    printf("========== PASS ==========\n\n");
    return 0;
}

static int Test_Stereo(int argc, char **argv)
{
    uint8_t st = 0;
    if (argc>=2) st = (uint8_t)atoi(argv[1])&1;
    printf("\n========== FM8035 %s ==========\n", st?"STEREO":"MONO");
    QND_RXConfigAudio(QND_CONFIG_MONO, st?0:1);
    uint8_t s = HsvcFmI2cRead(STATUS1);
    printf("  STATUS1=0x%02X ST=%s\n", s, (s&ST_MO_RX)?"MONO":"STEREO");
    printf("========== PASS ==========\n\n");
    return 0;
}

static int Test_RSSI(int argc, char **argv)
{
    (void)argc; (void)argv;
    uint16_t f = QNF_GetCh();
    int sum=0;
    for (int i=0; i<10; i++) { sum+=HsvcFmI2cRead(RSSISIG); usleep(2*1000); }
    uint8_t r=sum/10, sn=HsvcFmI2cRead(SNR), s1=HsvcFmI2cRead(STATUS1);
    printf("\n========== FM8035 RSSI @%.2fMHz ==========\n", f/100.0);
    printf("  RSSI(avg10)=%d  SNR=%d  STATUS1=0x%02X [%s][CCA_FAIL=%s]\n",
           r, sn, s1, (s1&ST_MO_RX)?"MONO":"STEREO",
           (s1&RXCCA_FAIL)?"YES":"NO");
    printf("  NoiseFloor=0x%02X  SMSTART=0x%02X  HCCSTART=0x%02X\n",
           HsvcFmI2cRead(0x3f), HsvcFmI2cRead(SMSTART), HsvcFmI2cRead(HCCSTART));
    printf("========== RSSI=%d SNR=%d ==========\n\n", r, sn);
    return 0;
}

static int Test_FullTest(int argc, char **argv)
{
    uint16_t tf = DEFAULT_FREQ;
    if (argc>=2) tf = (uint16_t)atoi(argv[1]);
    int total=0, pass=0;
    printf("\n######################################################\n");
    printf("#  FM QN8035 Full Test  @%.2fMHz\n", tf/100.0);
    printf("######################################################\n");
    total++; printf("\n[%d/9] ChipID...\n",total); if(Test_ChipId(0,NULL)>=0) pass++;
    total++; printf("\n[%d/9] Init...\n",total); if(Test_Init(0,NULL)>=0) pass++;
    total++; printf("\n[%d/9] Tune...\n",total);
    { char b[16]; snprintf(b,sizeof(b),"%d",tf); char *a[2]={(char*)"t",b};
      if(Test_SetFreq(2,a)>=0) pass++; }
    total++; printf("\n[%d/9] RSSI...\n",total); if(Test_RSSI(0,NULL)>=0) pass++;
    total++; printf("\n[%d/9] Sensitivity...\n",total);
    { char *a[2]={(char*)"t",(char*)"3"}; if(Test_Sensitivity(2,a)>=0) pass++; }
    total++; printf("\n[%d/9] Seek UP...\n",total);
    { char *a[2]={(char*)"t",(char*)"1"}; if(Test_Seek(2,a)>=0) pass++; }
    total++; printf("\n[%d/9] Seek DOWN...\n",total);
    { char *a[2]={(char*)"t",(char*)"0"}; if(Test_Seek(2,a)>=0) pass++; }
    total++; printf("\n[%d/9] Full Scan...\n",total); if(Test_Scan(0,NULL)>=0) pass++;
    total++; printf("\n[%d/9] Stereo...\n",total);
    { char *a[2]={(char*)"t",(char*)"1"}; if(Test_Stereo(2,a)>=0) pass++; }
    printf("\n######################################################\n");
    printf("#  Result: %d/%d passed\n", pass, total);
    printf("######################################################\n\n");
    return (pass==total)?0:-1;
}


#include <kernel/lib/console.h>
CONSOLE_CMD(fms_chipid,      "FM8035_ChipId",      Test_ChipId,      CONSOLE_CMD_MODE_SELF, "1")
CONSOLE_CMD(fms_init,        "FM8035_Init",        Test_Init,        CONSOLE_CMD_MODE_SELF, "2")
CONSOLE_CMD(fms_setfreq,     "FM8035_SetFreq",     Test_SetFreq,     CONSOLE_CMD_MODE_SELF, "3")
CONSOLE_CMD(fms_setvol,      "FM8035_SetVol",      Test_SetVol,      CONSOLE_CMD_MODE_SELF, "4")
CONSOLE_CMD(fms_setmute,     "FM8035_SetMute",     Test_SetMute,     CONSOLE_CMD_MODE_SELF, "5")
CONSOLE_CMD(fms_seek,        "FM8035_Seek",        Test_Seek,        CONSOLE_CMD_MODE_SELF, "6")
CONSOLE_CMD(fms_scan,        "FM8035_Scan",        Test_Scan,        CONSOLE_CMD_MODE_SELF, "7")
CONSOLE_CMD(fms_sensitivity, "FM8035_Sensitivity", Test_Sensitivity, CONSOLE_CMD_MODE_SELF, "8")
CONSOLE_CMD(fms_stereo,      "FM8035_Stereo",      Test_Stereo,      CONSOLE_CMD_MODE_SELF, "9")
CONSOLE_CMD(fms_rssi,        "FM8035_RSSI",        Test_RSSI,        CONSOLE_CMD_MODE_SELF, "10")
CONSOLE_CMD(fms_fulltest,    "FM8035_FullTest",    Test_FullTest,    CONSOLE_CMD_MODE_SELF, "11")
#endif

