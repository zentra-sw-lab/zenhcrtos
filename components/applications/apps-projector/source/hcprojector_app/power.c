#include "app_config.h"
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <hcuapi/standby.h>
#include <hcuapi/lvds.h>
#include <hcuapi/mipi.h>
#include <hcuapi/lcd.h>
#include "screen.h"
#include "factory_setting.h"
#include "com_api.h"

#ifdef CVBSIN_SUPPORT
#include "./channel/cvbs_in/cvbs_rx.h"
#endif

#ifdef BLUETOOTH_SUPPORT
#include "bluetooth.h"
#endif

#ifdef __HCRTOS__
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <kernel/io.h>
#endif
#include "channel/local_mp/media_player.h"
#include "channel/local_mp/mp_ctrlbarpage.h"
#ifdef HDMI_RX_CEC_SUPPORT
#include "channel/hdmi_in/hdmi_rx.h"
#endif
#ifdef WIFI_SUPPORT
#include "network_api.h"
#endif
#include "./volume/volume.h"

static void standby_pre_process(void);
// pre process before enter standby mode
static void standby_pre_process(void)
{
    int fd;

    //step 1: close display    
    api_set_backlight_brightness(0);
    api_osd_show_onoff(false);
    api_logo_off();
    api_dis_show_onoff(false);

    set_volume1(0);

    //step 2: stop device & save system data

#ifdef HDMI_RX_CEC_SUPPORT
    if(projector_get_some_sys_param(P_CEC_ONOFF))
        hudi_cec_standby_device(hdmirx_cec_handle_get(),HUDI_CEC_DEVICE_BROADCAST);
    hdmirx_cec_deinit();	
#endif

    hdmi_rx_leave();

    #ifdef CVBSIN_SUPPORT
    cvbs_rx_stop();
    #endif
    media_player_close();

    projector_sys_param_save_sync();

#if PROJECTER_C2_D3000_VERSION
    api_set_i2so_gpio_mute(true);
#endif

#ifdef WIFI_PM_SUPPORT
    api_wifi_pm_open();
#endif

#ifdef WIFI_SUPPORT
    network_wifi_module_set(0);
    hccast_stop_services();
    api_wifi_disconnect();
#endif

    //step 3:  lowpower disaplay: lcd/backlight/light-machine etc.
    printf("close lcd/backlight/ etc.\n");
	fd = open("/dev/lvds", O_RDWR);
	if (fd) {
		ioctl(fd, LVDS_SET_GPIO_POWER, 0); //lvds gpio power close
		close(fd);
	}
	fd = open("/dev/mipi", O_RDWR);
	if (fd) {
		ioctl(fd, MIPI_DSI_GPIO_ENABLE, 0); //mipi close gpio enable
		close(fd);
	}
	fd = open("/dev/lcddev", O_RDWR); //lcddev close gpio enable
	if (fd) {
        ioctl(fd, LCD_SET_POWER_GPIO, 0);
        ioctl(fd, LCD_SET_PWM_VCOM, 0);
		close(fd);
	}

    api_dis_suspend();
    api_sleep_ms(100);


}

// the Keys set in DTS, not here
void enter_standby(void)
{
    int fd_standby;    
    
    standby_pre_process();

    api_watchdog_stop();

#ifdef  BLUETOOTH_SUPPORT
    do {
        if (hudi_bluetooth_extio_pwm_set(g_bt_hdl, HUDI_BLUETOOTH_AC6956CGX_EXTIO_PB2, 10, 0))
            break;
        if (hudi_bluetooth_extio_output(g_bt_hdl, HUDI_BLUETOOTH_AC6956CGX_EXTIO_PC3, 1))
            break;

        printf("%s %dbluetooth disconnect\n",__func__,__LINE__);
        if (hudi_bluetooth_rf_off(g_bt_hdl))//stop bluetooth
            break;
        //switch off power form bt,so soc can standby.
        api_enter_flash_rw();
        hudi_bluetooth_standby_enter(g_bt_hdl);
        
        api_sleep_ms(200);
        
        // bluetooth_deinit();
        api_leave_flash_rw();
    } while (0);
#endif

    fd_standby = open("/dev/standby", O_RDWR);
    if(fd_standby<0){
        printf("Open /dev/standby failed!\n");
        return;
    }

    printf("enter standby!\n");

#ifdef __HCRTOS__    
    taskDISABLE_INTERRUPTS();
#endif
    api_enter_flash_rw();
    ioctl(fd_standby, STANDBY_ENTER, 0);
    api_leave_flash_rw();
    close(fd_standby);
}

