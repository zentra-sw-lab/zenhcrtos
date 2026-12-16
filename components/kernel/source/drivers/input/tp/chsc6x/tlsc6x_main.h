/*
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * VERSION          DATE            AUTHOR
 *
 */

#ifndef __tlsc6x_main_h__
#define __tlsc6x_main_h__

//#define TLSC_TPD_PROXIMITY    /*switch for proximity function*/
//#define SENSOR_HUB_PROX       /*sub switch for proximity function by SENSOR_HUB*/
//#define ALSP_PROX           /*sub switch for proximity function by ALSP*/

//#define TLSC_MUL_VENDOR       /*switch for Multiple TP firmware upgrades*/
//#define TLSC_APK_DEBUG          /* apk debugger, close:undef */
//#define TLSC_ESD_HELPER_EN      /* esd helper, close:undef */
//#define TLSC_GESTURE 
#define TLSC_BUILDIN_BOOT
//#define TOUCH_VIRTUAL_KEYS
//#define TLSC_TOUCH_VKEY_MAPPING
//#define PX_FAST_RECOVERY
//#define TLSC_ATTR_GROUP_DEBUG

/*********************************************************/

#define MULTI_PROTOCOL_TYPE_A            0
#define MULTI_PROTOCOL_TYPE_B            1
#define MULTI_PROTOCOL_TYPE              MULTI_PROTOCOL_TYPE_B
#define TS_MAX_FINGER                    2

#define tlsc_info(x...) pr_notice("[tlsc] " x)
#define tlsc_err(x...) pr_err("[tlsc][error] " x)
#define TLSC_FUNC_ENTER() pr_notice("[tlsc]%s: Enter\n", __func__)

#define tlsc_io_free(pin)         do{ if(gpio_is_valid(pin)) gpio_free(pin); } while(0)

#define TLSC_TOUCH_PROC_DIR                   "touchscreen"

enum TLSC_DRV_ERR {
    TLSC_DRV_ERR_OK = 0,
    TLSC_DRV_ERR_HAL_IO,
    TLSC_DRV_ERR_NO_INIT,
    TLSC_DRV_ERR_TIMEOUT,
    TLSC_DRV_ERR_CHECKSUM,
    TLSC_DRV_ERR_RESPONSE,
    TLSC_DRV_INVALID_CMD,
    TLSC_DRV_INVALID_PARAM,
    TLSC_DRV_ERR_NOT_MATCH,
};

struct tlsc6x_platform_data {
    u32 irq_gpio_flags;
    u32 reset_gpio_flags;
    u32 irq_gpio_number;
    u32 reset_gpio_number;
    u32 have_virtualkey;
    u32 virtualkeys[12];
    u32 x_res_max;
    u32 y_res_max;
};

#define TLSC6X_VKEY_NUM      3

struct tlsc6x_virtualkey {
    u32 key_x;
    u32 key_y;
    u32 code;
};

union rpt_point_t
{
    struct 
    {
        u8 x_h4:4;
        u8 event:4;
        u8 x_l8;
        u8 y_h4:4;
        u8 id:4;
        u8 y_l8;
        u8 pressure; //reserv3
        u8 size; //reserv4
    }rp;
    u8 data[6];
};

typedef struct _rpt_content_t 
{
    u8 reserv1;
    u8 reserv2;
    u8 num;
    union rpt_point_t points[2];
}rpt_content_t;

struct i2c_client {
	uint8_t addr;
	const char *adapter;
	struct device *dev;
};

struct tlsc6x_data {
    struct workqueue_struct *tlsc6x_workqueue;
    struct input_dev *input_dev;
    struct input_dev *ps_input_dev;
    struct i2c_client *client;
    void   *tlsc_nodes_dir;
#if defined(CONFIG_ADF) || (CONFIG_FB)
    struct notifier_block fb_notif;
#elif defined(CONFIG_HAS_EARLYSUSPEND)
    struct early_suspend early_suspend;
#endif
    struct work_struct resume_work;
    struct workqueue_struct *tp_resume_workqueue;
    struct work_struct  work_report;
    int irq_gpio_number;
    int reset_gpio_number;
    int isVddAlone;
    int needKeepRamCode;
    int esdHelperFreeze;
    int irq_disabled;
    struct regulator *reg_vdd;
    struct tlsc6x_platform_data *platform_data;
};

struct tlsc6x_stest_crtra {
    unsigned short xch_n;
    unsigned short ych_n;
    unsigned short allch_n;
    unsigned short st_nor_os_L1;
    unsigned short st_nor_os_L2;
    unsigned short st_nor_os_bar;
    unsigned short st_nor_os_key;
    unsigned short m_os_nor_std;
    unsigned short ffset;
    unsigned short fsset;
    unsigned short  fsbse_max;
    unsigned short  fsbse_bar;
    unsigned char remap[48];
    unsigned short rawmax[48];
    unsigned short rawmin[48];
};

struct tlsc6x_updfile_header {
    u32 sig;
    u32 resv;
    u32 n_cfg;
    u32 n_match;
    u32 len_cfg;
    u32 len_boot;
};

extern struct tlsc6x_data *g_tp_drvdata;
extern struct mutex i2c_rw_access;

extern unsigned int g_tlsc6x_cfg_ver;
extern unsigned int g_tlsc6x_boot_ver;
extern unsigned short g_tlsc6x_chip_code;
extern unsigned int g_needKeepRamCode;
extern struct tlsc6x_data *g_tp_drvdata;

extern int tlsc6x_tp_dect(struct i2c_client *client);
extern int tlsc6x_set_dd_mode_sub(void);
extern int tlsc6x_set_nor_mode_sub(void);
extern int tlsc6x_set_dd_mode(void);
extern int tlsc6x_set_nor_mode(void);
extern int tlsc6x_download_ramcode(const u8 *pcode, u16 len);
extern int tlsc6x_write_reg(struct i2c_client *client, u8 regaddr, u8 regvalue);
extern int tlsc6x_read_reg(struct i2c_client *client, u8 regaddr, u8 *regvalue);
extern int tlsc6x_i2c_read(struct i2c_client *client, char *writebuf, int writelen, char *readbuf, int readlen);
extern int tlsc6x_i2c_write(struct i2c_client *client, char *writebuf, int writelen);
extern int tlsc6x_i2c_read_sub(struct i2c_client *client, char *writebuf, int writelen, char *readbuf, int readlen);
extern int tlsc6x_i2c_write_sub(struct i2c_client *client, char *writebuf, int writelen);
extern int tlsx6x_update_burn_cfg(u16 *ptcfg);
extern int tlsx6x_update_running_cfg(u16 *ptcfg);
extern int tlsc6x_load_ext_binlib(u8 *pcode, u16 len);
extern int tlsc6x_update_f_combboot(u8 *pdata, u16 len);
extern int tlsc6x_write_burn_space(u8 *psrc, u16 adr, u16 len);
extern int tlsc6x_read_burn_space(u8 *pdes, u16 adr, u16 len);

extern void tlsc6x_irq_disable(void);
extern void tlsc6x_irq_enable(void);

#ifdef TLSC_APK_DEBUG
extern int tlsc6x_proc_cfg_update(u8 *dir, int behave);
#endif
extern void tlsc6x_tpd_reset_force(void);
extern void tlsc6x_tpd_reset_active(void);
#endif
