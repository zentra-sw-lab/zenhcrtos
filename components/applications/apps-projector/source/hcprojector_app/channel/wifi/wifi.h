#include "lvgl/lvgl.h"
#include <hudi/hudi_list.h>
#include <hccast/hccast_dhcpd.h>
#include <hccast/hccast_wifi_mgr.h>

#define REMOTE_KEY

typedef struct
{
    uint16_t same_wifi_num;
    hccast_wifi_ap_info_t res;
} wifi_scan_info_t;

typedef struct
{
    int timeout;
    hccast_wifi_ap_info_t *res;
} wifi_connect_info_t;

typedef struct
{
    int quality;
    char freq[16];
    char encryptmode[32];
} wifi_connected_info_t;

typedef enum wifi_scan_type_{
    WIFI_SCAN_ENTER,//进入配网界面自动scan
    WIFI_SCAN_ONOFF,//打开wifi自动scan
    WIFI_SCAN_SEARCH,//主动scan
} wifi_scan_type;

typedef enum wifi_conn_type_{
    WIFI_CONN_NORMAL,//
    WIFI_CONN_HIDDEN,//连接隐藏网络
} wifi_conn_type;

typedef void (*wifi_msg_timeout_func)(void *user_data);

void wifi_get_udhcp_result(hccast_udhcp_result_t* result);
void wifi_is_reconning_set(bool en);
bool wifi_list_update_is_enable();
void wifi_list_mutex_lock();
void wifi_list_mutex_unlock();
hudi_list_t *wifi_list_create(void);
