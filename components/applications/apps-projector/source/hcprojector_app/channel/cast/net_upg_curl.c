
#include "app_config.h"

#if defined(LIBCURL_SUPPORT) && (defined(AUTO_HTTP_UPGRADE) || defined(MANUAL_HTTP_UPGRADE))

#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <netdb.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <pthread.h>
#include <errno.h>

#include "com_api.h"
#include "network_api.h"
#include "cast_api.h"
#include "network_upg.h"

static int g_upgrade_status = 0;//0-idel, 1-download file, 2-burnflash.
static pthread_mutex_t g_upgrade_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_user_abort_mutex = PTHREAD_MUTEX_INITIALIZER;
static char g_upgrade_url[1024] = {0};
static int g_user_abort = 0;
void *g_down_handle = NULL;

int network_upg_get_status(void)
{
    int status = 0;
    pthread_mutex_lock(&g_upgrade_mutex);
    status = g_upgrade_status;
    pthread_mutex_unlock(&g_upgrade_mutex);
    return status;
}

void network_upg_set_status(int status)
{
    pthread_mutex_lock(&g_upgrade_mutex);
    g_upgrade_status = status;
    pthread_mutex_unlock(&g_upgrade_mutex);
}

void network_upg_set_user_abort(int flag)
{
    pthread_mutex_lock(&g_user_abort_mutex);
    g_user_abort = flag;
    pthread_mutex_unlock(&g_user_abort_mutex);
    if (g_user_abort && g_down_handle) {
        api_network_download_flag_stop(g_down_handle);
    }
}

void network_upg_start_services(void)
{
#if 0
    printf("[%s]  begin start services.\n", __func__);

#ifdef DLNA_SUPPORT
    hccast_dlna_service_start();
#ifdef DIAL_SUPPORT
    hccast_dial_service_start();
#endif
#endif
#ifdef AIRCAST_SUPPORT
    hccast_air_service_start();
#endif
#ifdef MIRACAST_SUPPORT
    hccast_mira_service_start();
#endif
#endif
}

void network_upg_stop_services(void)
{
    printf("[%s]  begin stop services.\n", __func__);
#ifdef DLNA_SUPPORT
    hccast_dlna_service_stop();
#ifdef DIAL_SUPPORT
    hccast_dial_service_stop();
#endif
#endif
#ifdef AIRCAST_SUPPORT
    hccast_air_service_stop();
#endif
#ifdef MIRACAST_SUPPORT
    hccast_mira_service_stop();
#endif
#ifdef HCLINK_SUPPORT
    cast_hclink_service_stop();
#endif
}


void network_upg_send_ap_msg(int msg_type, unsigned int msg_code)
{
    control_msg_t msg = {0};
    
    msg.msg_type = msg_type;
    msg.msg_code = msg_code;
    
    if(msg_type == MSG_TYPE_NET_UPGRADE)
    {
        network_upg_stop_services();
    }
    else if(msg_type == MSG_TYPE_UPG_STATUS)
    {
        if((msg_code == UPG_STATUS_SERVER_FAIL) ||(msg_code == UPG_STATUS_USER_STOP_DOWNLOAD))
        {
            network_upg_start_services();
        }    
    }
    
    api_control_send_msg(&msg);
}


//download url data(no http header) to buffer.
//return the length of download url data. return <=0, error happen
int network_upg_download_config(char *url, char *buffer, int buffer_len)
{
	int length = 0;
	network_download_args_t down_args = { 0, };
	down_args.url = url;
	down_args.data = buffer;
	down_args.size = buffer_len;
	down_args.block_mode = true;

    void *handle = api_network_download_create();
    if (!handle)
        return -1;

	if (!api_network_download_start(handle, &down_args))
		length = api_network_download_get_data_length(handle);

	api_network_download_pthread_stop(handle);
	return length;
}

static void upgrade_event_cb(int event, void *param, void *user_data)
{
    if (NET_DOWNLOAD_EVENT_STATUS == event) {
        printf("%s(), error:%d\n", __func__, (int)param);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL);
    } else if (NET_DOWNLOAD_EVENT_PROGRESS == event) {
        static int per_bak = -1;
        int per = (int)param * 100 / (int)user_data;

        if (per_bak != per)
            network_upg_send_ap_msg(MSG_TYPE_UPG_DOWNLOAD_PROGRESS, per); 
        per_bak = per;
    }
}

static int network_upg_download_firmware(char *url, net_event_cb event_cb, char *buf, uint32_t length)
{
	network_download_args_t down_args = { 0, };
	down_args.url = url;
	down_args.data = buf;
	down_args.size = length;
    down_args.event_cb = event_cb;
	down_args.user_data = (void*)length;
	down_args.block_mode = true;

    g_down_handle = api_network_download_create();
    if (!g_down_handle)
        return -1;

	if (api_network_download_start(g_down_handle, &down_args)) {
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
		printf("%s(), error!\n", __func__);
		return -1;
	}
	api_network_download_pthread_stop(g_down_handle);
    g_down_handle = NULL;

    printf("%s successful len: %ld\n", __func__, length);
    return 0;
}

static void *network_upg_thread(void *args)
{
    char* url = (char*)args;
    int file_length;

    network_upg_send_ap_msg(MSG_TYPE_NET_UPGRADE, 0);

    file_length = api_network_download_get_file_length(url);
    if (file_length <= 0) {
        printf("%s(), get ota length fail!\n", __func__);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upgrade_flag_set(false);
        return NULL;
    }

    char *buf = api_upgrade_buffer_alloc(file_length);
    if(buf == NULL)
    {
        printf("%s malloc upgrade buf fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        network_upgrade_flag_set(false);
        return NULL;
    }
    memset(buf, 0, file_length);

    int down_rc = network_upg_download_firmware(url, upgrade_event_cb, buf, (uint32_t)file_length);

    if (g_user_abort){
        printf("user abort!!!\n");
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_USER_STOP_DOWNLOAD); 
    } else {
        if (0 == down_rc) {
            network_upg_set_status(NETWORK_UPG_BURN);
            sys_upg_flash_burn(buf, file_length);
        } else {
            network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        }
    }
    network_upg_set_status(NETWORK_UPG_IDEL);
    api_upgrade_buffer_free(buf);
    
    g_user_abort = 0;

#if defined(AUTO_HTTP_UPGRADE) || defined(MANUAL_HTTP_UPGRADE)
    network_upgrade_flag_set(false);
#endif
    return NULL;
}

int network_upg_start(char *url)
{
    pthread_t pid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    if(network_upg_get_status() != NETWORK_UPG_IDEL)
    {
        return -1;
    }

    memset(g_upgrade_url, 0, sizeof(g_upgrade_url));
    strcpy(g_upgrade_url, url);
    network_upg_set_status(NETWORK_UPG_DOWNLOAD);

    printf("beging to network_upg_start\n");
    if(pthread_create(&pid,&attr, network_upg_thread, (void*)g_upgrade_url) < 0)
    {
        printf("Create network_upg_thread error.\n");
        pthread_attr_destroy(&attr);
        return -1;
    }

    pthread_attr_destroy(&attr);

    return 0;
}

#endif
