#define LOG_TAG "boot_backlight"

#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/hwspinlock.h>
#include <kernel/completion.h>
#include <kernel/lib/console.h>
#include <kernel/elog.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/auddec.h>
#include <hcuapi/viddec.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/dis.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>
#include <hcuapi/hdmi_tx.h>
#include <hcuapi/persistentmem.h>
#include <hcuapi/sysdata.h>
#include <hcuapi/lvds.h>
#include <kernel/delay.h>
#include <hcuapi/gpio.h>
#include <hcuapi/backlight.h>
#include <hudi/hudi_screen.h>
#include <common.h>
#include <hcuapi/pwm.h>

#if defined(BR2_PACKAGE_HUDI_BLUETOOTH)
#include <hudi/hudi_bluetooth.h>
#endif

#ifndef CONFIG_BOOT_BACKLIGHT_DELAY_TIME
#define CONFIG_BOOT_BACKLIGHT_DELAY_TIME 0
#endif

typedef enum BACKLGIHT_TYPE
{
	BACKLIGHT_DEV,
	BACKLIGHT_LVDS,
}backlight_type_e;

#ifdef CONFIG_BOOT_LCD_VCOM

int get_default_vcom_from_persistentmem(void)
{
    int fd;
    struct persistentmem_node_create new_node;
    struct persistentmem_node node;
    struct sysdata sysdata = { 0 };

    fd = open("/dev/persistentmem", O_SYNC | O_RDWR);
    if (fd < 0) {
        printf("open /dev/persistentmem failed\n");
        return 0;
    }

    node.id = PERSISTENTMEM_NODE_ID_SYSDATA;
    node.offset = 0;
    node.size = sizeof(struct sysdata);
    node.buf = &sysdata;
    if (ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET, &node) < 0) {
        printf("PERSISTENTMEM_IOCTL_NODE_GET failed\n");
        close(fd);
        return 0;
    }

    close(fd);

    return sysdata.lcd_pwm_vcom;
}

int lcd_vcom_parse(struct pwm_info_s *info, char *pwmdev)
{
    int np = -1;
    int ret = 0;
    const char *status;
    const char *path;
    u32 value;

    np = fdt_node_probe_by_path("/hcrtos/lcd_vcom");
    if(np < 0){
        printf("err: parse /hcrtos/lcd_vcom failed\n");
        return -1;
    }

    ret = fdt_get_property_string_index(np, "status", 0, &status);
    if(ret != 0){
        printf("err: parse status failed\n");
    }

    if(strcmp(status, "okay")){
        printf("%s:%d: status is disable\n", __func__, __LINE__);
        return -1;
    }

    ret = fdt_get_property_string_index(np, "pwmdev", 0, &path);
    if(ret != 0){
        printf("err: parse pwmdev failed\n");
        goto err;
    }

    //printf("path=%s\n", path);

    strncpy(pwmdev, path, strlen(path));

    ret = fdt_get_property_u_32_index(np, "polarity", 0, &value);
    if(ret != 0){
        printf("err: parse polarity failed\n");
        goto err;
    }
    info->polarity = value;

    ret = fdt_get_property_u_32_index(np, "period_ns", 0, &value);
    if(ret != 0){
        printf("err: parse period_ns failed\n");
        goto err;
    }
    info->period_ns = value;

    ret = fdt_get_property_u_32_index(np, "duty_ns", 0, &value);
    if(ret != 0){
        printf("err: parse duty_ns failed\n");
        goto err;
    }
    info->duty_ns = value;

    //printf("pwm_dev=%s, polarity=%d, period_ns=%ld, duty_ns=%ld\n", pwmdev, info->polarity, info->period_ns, info->duty_ns);

    return 0;

err:
    return -1;

}

int lcd_set_pwm(char *path, struct pwm_info_s *info)
{
    int fd = -1;
    int ret = 0;

    printf("lcd_set_pwm: path=%s, polarity=%d, period_ns=%ld, duty_ns=%ld\n", path, info->polarity, info->period_ns, info->duty_ns);

    fd = open(path, O_RDWR);
    if (fd < 0) {
        printf("%s open fail\n", path);
        return -1;
    }

    ret = ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)info);
    if(ret != 0){
        printf("err: set PWMIOC_SETCHARACTERISTICS failed\n");
        close(fd);
        return -1;
    }

    ret = ioctl(fd, PWMIOC_START);
    if(ret != 0){
        printf("err: PWMIOC_START failed\n");
        close(fd);
        return -1;
    }

    close(fd);

    return 0;
}

int lcd_set_vcom(void)
{
    uint8_t lcd_pwm_vcom = 0;
    struct pwm_info_s info = { 0 };
    char pwm_dev[32] = {0};
    int ret = 0;

    /* parse dts */
    ret = lcd_vcom_parse(&info, pwm_dev);
    if(ret != 0){
        printf("err: lcd_vcom_parse failed\n");
        return -1;
    }

    /* load default brightness from flash */
    lcd_pwm_vcom = get_default_vcom_from_persistentmem();

    /* if flash vcom is zero, use dts default value */
    if(lcd_pwm_vcom != 0){
        info.duty_ns = (info.period_ns / 100) * lcd_pwm_vcom;
    }

    //printf("lcd_pwm_vcom=%d, period_ns=%ld\n", lcd_pwm_vcom, info.period_ns);

    /* 2. set vcom */
    lcd_set_pwm(pwm_dev, &info);

	return 0;
}

#endif

static int api_set_backlight_brightness(backlight_type_e type, unsigned int val)
{
	int lvds_fd;
	hudi_handle backlight_hdl = NULL;
	hudi_backlight_info_t bl_dev_info = {0};

    //screen_set_vcom(100);

	if(type == BACKLIGHT_DEV)
	{
		hudi_backlight_open(&backlight_hdl);
		if (!backlight_hdl) {
			log_e ("open backlight failed\n");
			return -1;
		}
		hudi_backlight_info_get(backlight_hdl, &bl_dev_info);
		bl_dev_info.brightness_value = val;
		hudi_backlight_info_set(backlight_hdl, &bl_dev_info);
		hudi_backlight_close(backlight_hdl);
	}
	else if(type == BACKLIGHT_LVDS)
	{
		lvds_fd = open("/dev/lvds",O_RDWR);
		if (lvds_fd < 0) {
			log_e ("open lvds failed\n");
			return -1;
		}

		ioctl(lvds_fd, LVDS_SET_PWM_BACKLIGHT,val);//lvds set pwm default
		ioctl(lvds_fd, LVDS_SET_GPIO_BACKLIGHT,val);//lvds gpio backlight close
		close(lvds_fd);
	}

	return 0;
}

int open_lcd_backlight(int argc, char *argv[])
{
	int fd;
	unsigned int tmp = 0, backlight_value = 0;
	lvds_channel_mode_e lvds_channel_mode = 0;
	static bool already_opened = 0;

	if (already_opened)
		return 0;
	already_opened = 1;

	msleep(CONFIG_BOOT_BACKLIGHT_DELAY_TIME);

#ifdef CONFIG_BOOT_LCD_VCOM
    /* set vcom before open backlight */
    lcd_set_vcom();
#endif

	int backlight_np=fdt_node_probe_by_path("/hcrtos/backlight");
	if(backlight_np > 0)
	{
		backlight_value = 100;
		fdt_get_property_u_32_index(backlight_np, "default-brightness-level", 0, &backlight_value);//set default-brightness-level
#if defined(CONFIG_BOOT_SYSDATA_SET_BACKLIGHT_VALUE)
		sys_get_sysdata_lcd_pwm_backlight((uint8_t *)&backlight_value);
		api_set_backlight_brightness(BACKLIGHT_DEV, backlight_value);
#else
		api_set_backlight_brightness(BACKLIGHT_DEV, backlight_value);
#endif
	}

	fd = open("/dev/lvds", O_RDWR);
	if(fd>0)
	{
		ioctl(fd,LVDS_GET_CHANNEL_MODE, &lvds_channel_mode);
		log_d("lvds_channel_mode %d\n", lvds_channel_mode);
		if(lvds_channel_mode == LVDS_CHANNEL_MODE_SINGLE_IN_DUAL_OUT)
		{
			usleep(16000);
			ioctl(fd, LVDS_SET_TRIGGER_EN, NULL);
		}

#ifdef CONFIG_BOOT_PWM_BACKLIGHT_MONITOR
		int lcd_np=fdt_node_probe_by_path("/hcrtos/lcd");
		unsigned int pwm_battery_duty = 50;
		unsigned int pwm_power_duty = 100;
		pinpad_e backlight_detection_pad = PINPAD_INVALID;
		u32 temp = PINPAD_INVALID;
		if(lcd_np > 0)
		{
			fdt_get_property_u_32_index(lcd_np, "backlight-detection", 0, (u32 *)&temp);
			backlight_detection_pad = temp;
			fdt_get_property_u_32_index(lcd_np, "pwm-batter-duty", 0, (u32 *)&pwm_battery_duty);
			fdt_get_property_u_32_index(lcd_np, "pwm-power-duty", 0, (u32 *)&pwm_power_duty);
			gpio_configure(backlight_detection_pad, GPIO_DIR_INPUT);
			msleep(10);
			if(gpio_get_input(backlight_detection_pad))
			{
				backlight_value = pwm_battery_duty;
			}
			else
			{
				backlight_value = pwm_power_duty;
			}
			printf("%s %d  %d %d pwm backlight_value = %d\n",__func__,__LINE__,pwm_power_duty,pwm_battery_duty,backlight_value);
			api_set_backlight_brightness(BACKLIGHT_LVDS, backlight_value);
			api_set_backlight_brightness(BACKLIGHT_DEV, backlight_value);
		}
#else
		backlight_value = 101;//lvds backlight default value
		api_set_backlight_brightness(BACKLIGHT_LVDS, backlight_value);
#endif
		close(fd);
	}

#ifdef CONFIG_BOOT_BLUETOOTH_BACKLIGHT
#ifdef BR2_PACKAGE_HUDI_BLUETOOTH
	const char *devpath=NULL;
	hudi_handle handle=NULL;
	int ret = 0;
	int np=fdt_node_probe_by_path("/hcrtos/bluetooth");
	if(np>0)
	{
		if(!fdt_get_property_string_index(np, "devpath", 0, &devpath))
		{
			if(hudi_bluetooth_open(&handle)){
				log_e("%s %d hudi_bluetooth_open error\n",__FUNCTION__,__LINE__);
				return -1;
			}else{
				log_d("%s %d hudi_bluetooth_open ok\n",__FUNCTION__,__LINE__);
			}

			ret = hudi_bluetooth_ac6956cgx_attach(handle);

			if (ret != 0) {
				log_e("%s blutooth attach fail, ret = %d", __func__, ret);
				handle = NULL;
			} else {
				log_d("%s %d blutooth attach ok\n", __func__, __LINE__);
				ret = hudi_bluetooth_extio_pwm_set(handle, 13, 10, 100);
				if (ret != 0) {
					log_e("%s %d hudi_bluetooth_extio_pwm_set fail, ret = %d\n", __func__, __LINE__, ret);
				} else {
					log_d("%s %d hudi_bluetooth_extio_pwm_set ok\n", __func__, __LINE__);
				}
				ret = hudi_bluetooth_audio_output_ctrl(handle, HUDI_BLUETOOTH_AUDIO_CTRL_MUTE);
				if (ret != 0) {
					log_e("%s %d hudi_bluetooth_audio_output_ctrl fail, ret = %d\n", __func__, __LINE__, ret);
				} else {
					log_d("%s %d hudi_bluetooth_audio_output_ctrl ok\n", __func__, __LINE__);
				}
			}
			hudi_bluetooth_close(handle);
			handle = NULL;
		}
	}
	else
		log_e("%s %d bluetooth_init error\n",__FUNCTION__,__LINE__);
#endif
#endif
}

CONSOLE_CMD(backlight, NULL, open_lcd_backlight, CONSOLE_CMD_MODE_SELF, "boot enter standby")
