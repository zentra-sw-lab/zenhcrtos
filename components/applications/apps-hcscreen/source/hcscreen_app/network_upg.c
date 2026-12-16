
#include "app_config.h"

#ifdef NETWORK_SUPPORT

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
static char g_upgrade_url[1024] = {0};
static int g_user_abort = 0;

int network_upg_get_status()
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
    g_user_abort = flag;
}

void network_upg_start_services(void)
{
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
#ifdef HCLINK_SUPPORT
    cast_hclink_service_start();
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

#ifdef LIBCURL_SUPPORT
#include <curl/curl.h>

#define NET_DOWNLOAD_EVENT_STATUS       1
#define NET_DOWNLOAD_EVENT_PROGRESS     2
typedef void (*net_end_cb)(void *user_data, int length);
typedef void (*net_event_cb)(int event, void *param, void *user_data);

typedef struct
{
    char *url;  // the url to download

    // Download URL data and save to file if it is not NULL. 
    // Choose one of file_name and data buffer
    char *file_name; 

    //Download URL data to the buffer if it is not NULL. 
    //Choose one of file_name and data buffer
    uint8_t *data;
    //Use with parameter data, the size of data buffer 
    uint32_t size;

    //Call the callback function 
    //while finish download if it is non-block mode.
    net_end_cb end_cb;

    net_event_cb event_cb;

    //The user data will pass back to user in callback function
    void *user_data;

    //blocked mode or none-block mode. The api 
    //return when download finished in block mode.
    bool block_mode;
} network_download_args_t;

typedef struct{
    char url[1024];
    char file_name[128];
    uint32_t file_length;
    uint8_t *data;
    uint32_t size;
    uint32_t data_pos;

    void *user_data;
    net_end_cb end_cb;
    net_event_cb event_cb;
    FILE *fp;
    uint8_t download_stop;
    pthread_t thread_id;
}NET_DOWNLOAD_PARAM_s;

static void *g_down_handle = NULL;

static uint32_t _curl_write_cb(void *data, uint32_t size, uint32_t nmemb, void *param)
{
    FILE* fp = NULL;  
    NET_DOWNLOAD_PARAM_s *down_param = (NET_DOWNLOAD_PARAM_s*)param;
    uint32_t realsize = size * nmemb;

    if (down_param->download_stop)
        return 0;

    //printf("%s(), line: %d. size:%d, nmemb:%d\n", __func__, __LINE__, size, nmemb);    
    //printf(".");
    fp = down_param->fp;
    if (fp)
    {
        fwrite(data, size, nmemb, fp);
    }
    else
    {        
        if (down_param->data && (down_param->data_pos + realsize <= down_param->size))
        {
            memcpy((down_param->data+down_param->data_pos), data, realsize);
        }
        else
        {
            printf("%s mem overlap\n", __func__);
            return 0; //stop download.
        }
    }

    //return the real size, else if network would not continue download ...
    down_param->data_pos += realsize;
    if (down_param->event_cb) {
        down_param->event_cb(NET_DOWNLOAD_EVENT_PROGRESS, (void*)(down_param->data_pos),
            down_param->user_data);
    }

    return realsize;  
}

static int _curl_progress_cb(void *param,
                    curl_off_t dltotal, curl_off_t dlnow,
                    curl_off_t ultotal, curl_off_t ulnow)
{
    NET_DOWNLOAD_PARAM_s *down_param = (NET_DOWNLOAD_PARAM_s*)param;

    //return 1, libcurl stop download
    if (down_param->download_stop)
        return 1;
    api_sleep_ms(1);    //yiet cpu 
    return 0;
}

static void *_network_data_down_task(void *param)
{
    FILE *fp = NULL;
    int fd=0;
    NET_DOWNLOAD_PARAM_s *down_param;
    CURL *curl_handle = NULL;
    CURLcode retCode;
    int curl_reload_time = 0;

    down_param = (NET_DOWNLOAD_PARAM_s*)param;
    
    curl_handle = curl_easy_init();
    if (!curl_handle)
    {
        printf("%s(), line: %d. , curl_easy_init fail\n", __func__, __LINE__);
        return NULL;
    }

    do {
        if (strlen(down_param->file_name))
        {
            fp = fopen(down_param->file_name, "wb+");
            if (!fp)
            {
                printf("%s(), line: %d. , open %s fail\n", __func__, __LINE__, down_param->file_name);    
                break;
            }
            down_param->fp = fp;
        }
        curl_easy_reset(curl_handle);

        curl_easy_setopt(curl_handle, CURLOPT_URL, down_param->url);

        /* send all data to this function  */
        curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, _curl_write_cb);
        /* we pass our 'down_param' struct to the callback function */
        curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void *)down_param);

        curl_easy_setopt(curl_handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl_handle, CURLOPT_XFERINFOFUNCTION, _curl_progress_cb);
        curl_easy_setopt(curl_handle, CURLOPT_XFERINFODATA, (void *)down_param);
        
        curl_easy_setopt(curl_handle, CURLOPT_ACCEPT_ENCODING, "gzip");

        curl_easy_setopt(curl_handle, CURLOPT_MAXREDIRS, 5);  
        curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1);  

        //do not vefificate host, else if curl_easy_perform return error: CURLE_PEER_FAILED_VERIFICATION
        curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 0);  
        curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYHOST, 0);  

        //enable log
        //curl_easy_setopt(curl_handle, CURLOPT_VERBOSE, 1L);

        curl_easy_setopt(curl_handle, CURLOPT_TIMEOUT, 300L);
        curl_easy_setopt(curl_handle, CURLOPT_CONNECTTIMEOUT, 30L);

        /* send a request */
        retCode = curl_easy_perform(curl_handle);

        if (fp){
            fflush(fp);
            fsync(fileno(fp));
            fclose(fp);
        }

        if (retCode)
        {
            const char* pError = curl_easy_strerror(retCode);        
            printf("%s(), pError:%s(%d)!\n", __func__, pError, retCode);
            if (down_param->event_cb)
                down_param->event_cb(NET_DOWNLOAD_EVENT_STATUS, 
                    (void*)retCode, down_param->user_data);

            if (CURLE_OPERATION_TIMEDOUT == retCode) {
                printf("%s(), download timeout!\n", __func__);
                down_param->download_stop = 1;
            }
        }
        else
        {
            if (down_param->end_cb)
                down_param->end_cb(down_param->user_data, down_param->data_pos);
            //printf("%s(), download OK, file length:%ld!\n", __func__, down_param->data_pos);  
        }

        curl_reload_time++;

    } while (retCode && (retCode != CURLE_ABORTED_BY_CALLBACK) && (curl_reload_time < 3));

    if (curl_handle)
        curl_easy_cleanup(curl_handle);

    return NULL;
}

static void *network_download_create(void)
{
    NET_DOWNLOAD_PARAM_s *down_param;
    down_param = malloc(sizeof(NET_DOWNLOAD_PARAM_s));
    if (!down_param)
        return NULL;

    memset(down_param, 0, sizeof(NET_DOWNLOAD_PARAM_s));
    return (void*)down_param; 
}

//Download URL to file or memory in block mode or none-block mode.
static int network_download_start(void *handle, network_download_args_t *down_args)
{
    NET_DOWNLOAD_PARAM_s *down_param = (NET_DOWNLOAD_PARAM_s*)handle;

    printf("%s(), url:%s\n", __func__, down_args->url);
    strncpy(down_param->url, down_args->url, sizeof(down_param->url));
    if (down_args->file_name) {
        strncpy(down_param->file_name, down_args->file_name, sizeof(down_param->file_name));
    }
    else {
        down_param->data = down_args->data;
        down_param->size = down_args->size;
    }
    down_param->end_cb = down_args->end_cb;
    down_param->event_cb = down_args->event_cb;
    down_param->user_data = down_args->user_data;

    if (down_args->block_mode)
    {    
        _network_data_down_task((void *)down_param);
    }
    else
    {
        pthread_t thread_id = 0;
        pthread_attr_t attr;

        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 0x4000);
        //pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
        if (pthread_create(&thread_id, &attr, _network_data_down_task, (void *)down_param)) {
            printf("pthread_create receive_cvbs_in_event_func fail\n");
            pthread_attr_destroy(&attr);
            return -1;
        }
        down_param->thread_id = thread_id;
        pthread_attr_destroy(&attr);
    }

    return 0;
}

static int network_download_get_data_length(void *handle)
{
    if (handle == NULL)
        return 0;

    NET_DOWNLOAD_PARAM_s *down_param = (NET_DOWNLOAD_PARAM_s*)handle;
    return down_param->data_pos;
}

int api_network_download_get_file_length(char *url)
{
    double file_size = 0;
    CURL *curl = curl_easy_init();
    if (!curl)
        return -1;

    curl_easy_reset(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "GET");
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    
    //do not vefificate host, else if curl_easy_perform return error: CURLE_PEER_FAILED_VERIFICATION
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0);  
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0);  
    
    CURLcode retCode = curl_easy_perform(curl);    
    if (retCode == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &file_size);
    } else {
        const char* pError = curl_easy_strerror(retCode);        
        printf("%s(), pError:%s(%d)!\n", __func__, pError, retCode);
    }

    curl_easy_cleanup(curl);

    return (file_size >= 0) ? (int)file_size : -1;
}

void api_network_download_flag_stop(void *handle)
{
    if (handle == NULL)
        return;
    NET_DOWNLOAD_PARAM_s *down_param;
    down_param = (NET_DOWNLOAD_PARAM_s*)handle;
    down_param->download_stop = 1;
}

static void network_download_pthread_stop(void *handle)
{
    if (handle == NULL)
        return;
    NET_DOWNLOAD_PARAM_s *down_param;
    down_param = (NET_DOWNLOAD_PARAM_s*)handle;
    if (down_param->thread_id)
        pthread_join(down_param->thread_id, NULL);
    free(down_param);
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

	printf("Curl: download config start.\n");
    void *handle = network_download_create();
    if (!handle)
        return -1;

	if (!network_download_start(handle, &down_args))
		length = network_download_get_data_length(handle);

	network_download_pthread_stop(handle);
	printf("Curl: download config done.\n");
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

    g_down_handle = network_download_create();
    if (!g_down_handle)
        return -1;

	if (network_download_start(g_down_handle, &down_args)) {
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
		printf("%s(), error!\n", __func__);
		return -1;
	}
	network_download_pthread_stop(g_down_handle);
    g_down_handle = NULL;

    printf("Curl: %s successful len: %ld\n", __func__, length);
    return 0;
}

static void *network_upg_thread(void *args)
{
    char* url = (char*)args;
    int file_length;

	printf("Curl: network upgrade start.\n");
    network_upg_send_ap_msg(MSG_TYPE_NET_UPGRADE, 0);

    file_length = api_network_download_get_file_length(url);
    if (file_length <= 0) {
        printf("%s(), get ota length fail!\n", __func__);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        network_upg_set_status(NETWORK_UPG_IDEL);
        //network_upgrade_flag_set(false);
        return NULL;
    }

    char *buf = api_upgrade_buffer_alloc(file_length);
    if(buf == NULL)
    {
        printf("%s malloc upgrade buf fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        //network_upgrade_flag_set(false);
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
    //network_upgrade_flag_set(false);
#endif
    return NULL;
}

#else

void network_upg_parse_url(const char *url, char *host, int *port, char *server_ip)
{
    int j = 0;
    int start = 0;
    *port = 80;
    char *patterns[] = {"http://", NULL};

    for (int i = 0; patterns[i]; i++)
        if (strncmp(url, patterns[i], strlen(patterns[i])) == 0)
            start = strlen(patterns[i]);

    //1.parse Host server name.
    for (int i = start; url[i] != '/' && url[i] != '\0'; i++, j++)
        host[j] = url[i];
    host[j] = '\0';

    //2.if has port num,parse it.
    char *pos = strstr(host, ":");
    if (pos)
    {
        sscanf(pos, ":%d", port);
        memcpy(server_ip,host,strlen(host));
        char* tmp = strstr(server_ip, ":");
        if(tmp)
        {
            *tmp = '\0';
        }
    }
    else
    {
        memcpy(server_ip,host,strlen(host));
    }
}

void network_upg_get_ip_addr(char *host_name, char *ip_addr)
{

    struct hostent *host = gethostbyname(host_name);
    if (!host)
    {
        ip_addr = NULL;
        return;
    }

    for (int i = 0; host->h_addr_list[i]; i++)
    {
        strcpy(ip_addr, inet_ntoa( * (struct in_addr*) host->h_addr_list[i]));
        break;
    }
}

int network_upg_send(int client_socket, char* buf, int len)
{
    int pos = 0;       
    int send_len = len;
    int ret = 0;

    if(buf == NULL)
    {
        return -1;
    }
    
    while(send_len)
    {
        ret = send(client_socket, buf, send_len, 0);
        if(ret < 0)
        {   
            if(errno == EINTR)
            {
                continue;
            }
            printf("%s send error.\n", __func__);
            return -1;
        }
        
        send_len -= ret;
        buf += ret;
    }

    return 0;
}

int network_upg_parse_hearder(int client_socket, int *status_code, unsigned int *content_len)
{
    int mem_size = 4096;
    int length = 0;
    int len = 0;
    int ret = 0;
    char *buf = NULL;
    char *response = NULL;

    if ((status_code == NULL) || (content_len == NULL))
    {
        return -1;
    }

    buf = (char *) malloc(mem_size * sizeof(char));
    if(buf == NULL)
    {
        ret = -1;
        goto error_handler;
    }
    
    response = (char *) malloc(mem_size * sizeof(char));
    if(response == NULL)
    {
        ret = -1;
        goto error_handler;
    }
    memset(response, 0, mem_size * sizeof(char));

    while(1)
    {
        len = read(client_socket, buf, 1);
        if(len <= 0)
        {
            if(errno == EINTR)
            {
                continue;
            }
            
            ret = -1;
            printf("%s read fail\n", __func__);
            goto error_handler;
        }
        else
        {
            if (length + len > mem_size)
            {
                mem_size *= 2;
                char * temp = (char *) realloc(response, sizeof(char) * mem_size);
                if (temp == NULL)
                {
                    ret = -1;
                    printf("%s realloc fail\n", __func__);
                    goto error_handler;
                }
                response = temp;
				memset(response, 0, mem_size * sizeof(char));
            }

            buf[len] = '\0';
            strcat(response, buf);


            int flag = 0;
            for (int i = strlen(response) - 1; response[i] == '\n' || response[i] == '\r'; i--, flag++);

            if (flag == 4)
                break;

            length += len;
        }
    }


    char *pos = strstr(response, "HTTP/");
    if (pos)
    {
        sscanf(pos, "%*s %d", status_code);
    }    

    pos = strstr(response, "Content-Length:");
    if (pos)
    {
        sscanf(pos, "%*s %u", content_len);
    }    

    return 0;

error_handler:

    if(response)
    {
        free(response);
    } 

    if(buf)
    {
        free(buf);
    }    

    return ret;        
}

//download url data(no http header) to buffer.
//return the length of download url data. return <=0, error happen
int network_upg_download_config(char *url, char *buffer, int buffer_len)
{
    char host[128] = {0};
    char server_name[128] = {0};
    char ip_addr[16] = {0};
    int port = 80;
    char header[2048] = {0};
    int client_socket = -1;
    int ret;
    int downloap_len = 0;
    int retry = 2;

    network_upg_parse_url(url, host, &port, server_name);
    printf("Host: %s\n",  host);
    printf("server_name: %s\n", server_name);
    printf("port: %d\n", port);

    network_upg_get_ip_addr(server_name, ip_addr);
    if (strlen(ip_addr) == 0)
    {
        printf("can not get remote server ip.\n");
        return -1;
    }

    sprintf(header, \
            "GET %s HTTP/1.1\r\n"\
            "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/webp,*/*;q=0.8\r\n"\
            "User-Agent: Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537(KHTML, like Gecko) Chrome/47.0.2526Safari/537.36\r\n"\
            "Host: %s\r\n"\
            "Connection: keep-alive\r\n"\
            "\r\n"\
            ,url, host);
            
RETRY:
    client_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client_socket < 0)
    {
        printf("create socket fail\n");
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = inet_addr(ip_addr);
    addr.sin_port = htons(port);

    int res = connect(client_socket, (struct sockaddr *) &addr, sizeof(addr));
    if (res < 0)
    {
        if(retry)
        {       
            printf("%s connect retry\n", __func__);
            retry --;
            close(client_socket);
            client_socket = -1;
            usleep(1000*1000);
            goto RETRY;
        }

        return -1;
    }

    //request HTTP GET.
    if(network_upg_send(client_socket, header, strlen(header)) < 0)
    {
        printf("send socket fail\n");
        close(client_socket);
        return -1;
    }

    http_res_header_t resp = {0};
    if(network_upg_parse_hearder(client_socket, &resp.status_code, &resp.content_length) < 0)
    {
        printf("network_upg_parse_hearder fail\n");
        close(client_socket);
        return -1;
    }

    printf("\tHTTP status_code: %d\n", resp.status_code);
    printf("\tHTTP file size: %ld\n", resp.content_length);


    unsigned int content_length = resp.content_length;
    //look weather ok or not.
    downloap_len = 0;

    char *buf = buffer;
    if(resp.status_code == 200)
    {
        if (0 == content_length)
        {
            int flags = fcntl(client_socket,F_GETFL,0);
            fcntl(client_socket, F_SETFL, flags|O_NONBLOCK);
        } 

        unsigned int left_len = content_length ? (content_length > buffer_len ? buffer_len : content_length) : buffer_len;
        while (left_len)
        {
            ret = read(client_socket, buf+downloap_len, left_len);
            if(ret > 0)
            {
                left_len -= ret;
                downloap_len += ret;
            }
            else if(ret <= 0) //it mean server connect close.
            {
                if(errno == EINTR)
                {
                    continue;
                }
                close(client_socket);
                return downloap_len;
            }
        }
        printf("net_upgrade_download_config successful!\n");
    }
    else
    {
        close(client_socket);
        return 0;
    }
    
    close(client_socket);

    return downloap_len;

}

void network_upg_download_firmware(int client_socket,  unsigned int content_length)
{
    int ret = 0;
    long left_len = content_length;
    int downloap_len = 0;
    int progress = 0;
    int ui_progress = 0;

    char *buf = api_upgrade_buffer_alloc(content_length);
    if(buf == NULL)
    {
        printf("%s malloc upgrade buf fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        return;
    }
    
    memset(buf, 0, content_length);

    while (left_len)
    {
        if(g_user_abort)
        {
            printf("user abort\n");
            network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_USER_STOP_DOWNLOAD); 
            network_upg_set_status(NETWORK_UPG_IDEL);
            api_upgrade_buffer_free(buf);
            return;
        }
    
        ret = recv(client_socket, buf+downloap_len, left_len, 0);
        if(ret > 0)
        {
            left_len -= ret;
            downloap_len += ret;
            progress = downloap_len*100/content_length;
            if(progress != ui_progress)
            {
                ui_progress = progress;
                network_upg_send_ap_msg(MSG_TYPE_UPG_DOWNLOAD_PROGRESS, ui_progress); 
            }
        }
        else if(ret <= 0) //it mean server connect close.
        {
            network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
            network_upg_set_status(NETWORK_UPG_IDEL);
            api_upgrade_buffer_free(buf);
            return;
        }

    }
    
    printf("%s successful len: %d\n", __func__, downloap_len);
    //callback to upper.
    network_upg_set_status(NETWORK_UPG_BURN);
    sys_upg_flash_burn(buf, content_length);
    network_upg_set_status(NETWORK_UPG_IDEL);

    if(buf)
    {
        api_upgrade_buffer_free(buf);
    }

}

static void *network_upg_thread(void *args)
{
    char* url = (char*)args;
    char host[128] = {0};
    char server_name[128] = {0};
    char ip_addr[16] = {0};
    int port = 80;
    char header[2048] = {0};
    int client_socket = -1;
    int retry = 2;
    int res = 0;

    network_upg_send_ap_msg(MSG_TYPE_NET_UPGRADE, 0);
    api_sleep_ms(500);

    network_upg_parse_url(url, host, &port, server_name);
    printf("%s Host: %s\n", __func__, host);
    printf("%s server_name: %s\n", __func__, server_name);
    printf("%s port: %d\n", __func__, port);

    network_upg_get_ip_addr(server_name, ip_addr);
    if (strlen(ip_addr) == 0)
    {
        printf("%s can not get remote server ip.\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL);
        return NULL;
    }

    printf("%s remote ip: %s\n", __func__, ip_addr);

    sprintf(header, \
            "GET %s HTTP/1.1\r\n"\
            "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/webp,*/*;q=0.8\r\n"\
            "User-Agent: Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537(KHTML, like Gecko) Chrome/47.0.2526Safari/537.36\r\n"\
            "Host: %s\r\n"\
            "Connection: keep-alive\r\n"\
            "\r\n"\
            ,url, host);

RETRY:
    client_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client_socket < 0)
    {
        printf("%s create socket fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL);
        return NULL;
    }


    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = inet_addr(ip_addr);
    addr.sin_port = htons(port);

    res = connect(client_socket, (struct sockaddr *) &addr, sizeof(addr));
    if (res < 0)
    {
    	if(retry)
    	{		
            printf("%s connect retry\n", __func__);
            retry --;
            close(client_socket);
            client_socket = -1;
            usleep(1000*1000);
            goto RETRY;
        }

        perror("connect fail:");
        network_upg_set_status(NETWORK_UPG_IDEL);
        close(client_socket);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL);
        return NULL;
    }
    printf("%s connect remote OK\n", __func__);

    //request HTTP GET.
    if(network_upg_send(client_socket, header, strlen(header)) < 0)
    {
        printf("%s send socket fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        close(client_socket);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        return NULL;
    }

    http_res_header_t resp;
    if(network_upg_parse_hearder(client_socket, &resp.status_code, &resp.content_length) < 0)
    {
        printf("%s network_upg_parse_hearder fail\n", __func__);
        network_upg_set_status(NETWORK_UPG_IDEL);
        close(client_socket);
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        return NULL;
    }

    printf("\tHTTP status_code: %d\n", resp.status_code);
    printf("\tHTTP file size: %ld\n", resp.content_length);

    //look weather ok or not.
    if(resp.status_code == 200)
    {
        network_upg_download_firmware(client_socket,resp.content_length);
    }
    else
    {
        network_upg_send_ap_msg(MSG_TYPE_UPG_STATUS, UPG_STATUS_SERVER_FAIL); 
        network_upg_set_status(NETWORK_UPG_IDEL);
    }
    
    close(client_socket);
    return NULL;
}

#endif

void network_upg_start(char *url)
{
    pthread_t pid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x3000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

    if(network_upg_get_status() != NETWORK_UPG_IDEL)
    {
        return;
    }

    memset(g_upgrade_url, 0, sizeof(g_upgrade_url));
    strcpy(g_upgrade_url, url);
    g_user_abort = 0;
    network_upg_set_status(NETWORK_UPG_DOWNLOAD);

    printf("beging to network_upg_start\n");
    if(pthread_create(&pid,&attr, network_upg_thread, (void*)g_upgrade_url) < 0)
    {
        printf("Create network_upg_thread error.\n");
        pthread_attr_destroy(&attr);
        return;
    }

    pthread_attr_destroy(&attr);
}
#endif
