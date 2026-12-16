/*
sys_upgrade.c
 */


#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <signal.h>
#include <dirent.h>
#include <sys/stat.h>
#include <hcfota.h>
#include "com_api.h"
#include "hotplug_mgr.h"
#include "data_mgr.h"

#define ROOT_DIR    "/media"
#define USB_UPG_FILE_WILDCARD	"HCFOTA"//"hc_upgrade"
#define MAX_UPG_LENGTH      16*1024*1024
#define READ_LENGTH      200*1024

volatile int m_usb_upgrade = 0;

static bool sys_usb_dev_wait_plugout(uint32_t timeout)
{
    int check_count = timeout/500;

#if 1
    do{
        if (USB_STAT_MOUNT != hotplug_usb_get())
            return true;
        api_sleep_ms(500);
    }while(check_count --);

    return false;
#else    
    DIR *dirp = NULL;
    struct dirent *entry = NULL;
    int sub_dev_found = 0;

    do{
        sub_dev_found = 0;
        if ((dirp = opendir(ROOT_DIR)) == NULL) {
            printf("%s(), line: %d. open dir:%s error!\n", __func__, __LINE__, ROOT_DIR);
            return true;
        }
        
        for(;;){
            entry = readdir(dirp);
            if (!entry)
                break;

            if(!strcmp(entry->d_name, ".") ||
                !strcmp(entry->d_name, "..")){
                //skip the upper dir
                continue;
            }

            if (strlen(entry->d_name) && entry->d_type == 4){ //dir
                printf("%s(), line: %d. found USB device: %s!\n", __func__, __LINE__,entry->d_name);        
                sub_dev_found = 1;
                break;
            }

        }
        if (dirp)
            closedir(dirp);

        if (!sub_dev_found)
            return true;

        api_sleep_ms(500);
    }while(check_count --);
    return false;
#endif

}

/*
Get the USB updreade file
*/

static int upgrade_file_get(const char *dir_path, char *out_upgrade, int length)
{
    const char *upgrade_files[] = 
    {
        BR2_EXTERNAL_HCFOTA_FILENAME,
        "spinorflash.bin",
    };

    int i;
    int upgrade_cnt;
    struct stat st; 

    upgrade_cnt = sizeof(upgrade_files)/sizeof(upgrade_files[0]);
    for (i = 0; i < upgrade_cnt; i++)
    {
        snprintf(out_upgrade, length, "%s/%s", (char *)dir_path, upgrade_files[i]);
        if (-1 != stat(out_upgrade, &st))
            return 0;
    }

    return -1;
}

static int sys_upg_usb_filepath_get(uint32_t timeout, char *file_path, int length)
{
    int check_count;
    DIR *dirp = NULL;
    struct dirent *entry = NULL;
    check_count = timeout/100;
    char usb_path[512];
    int ret = API_FAILURE;
    int usb_dev_found = 0;

    unsigned int local_version;
    sys_data_t* sys_data = data_mgr_sys_get();

    local_version = (unsigned int)sys_data->firmware_version;
    
    //step 1: get valid upgreade file
    while(check_count --)
    {
        if ((dirp = opendir(ROOT_DIR)) == NULL) 
        {
            api_sleep_ms(100);
            continue;
        }

        while (1) 
        {
            entry = readdir(dirp);
            if (!entry)
                break;

            if(!strcmp(entry->d_name, ".") ||
                !strcmp(entry->d_name, ".."))
            {
                //skip the upper dir
                continue;
            }

            if (strlen(entry->d_name) && entry->d_type == 4)
            { //dir
                sprintf(usb_path, "%s/%s", ROOT_DIR, entry->d_name);
                if (0 == upgrade_file_get(usb_path, file_path, length))
                {
                    usb_dev_found = 1;
                    printf("%s(), line: %d. found USB device: %s!\n", __func__, __LINE__,usb_path);        
                    break;
                }
            }
        }
        closedir(dirp);
        dirp = NULL;

        if (usb_dev_found)
            break;
        api_sleep_ms(100);
    }
    if (check_count <= 0){
        printf("%s(), line: %d. No USB device!\n", __func__, __LINE__);        
        ret = API_FAILURE;
        goto usb_check_exit;
    }

    //step: check if can be upgrade
    char read_buff[0x70];
    struct hcfota_header *fw_header = NULL;
    FILE* fp = NULL;
    int header_len = sizeof(struct hcfota_header);
    int file_len;
    int len;
    uint32_t    version = 0;
    uint8_t     *product_id = NULL;
    uint8_t ignore_version_check = 0;

    printf("%s(), line: %d. file_path:%s!\n", __func__, __LINE__,file_path);
    fp = fopen(file_path, "rb+");
    if(fp == NULL)
    {
        printf("%s fopen:%s error.\n", __func__,file_path);
        goto usb_check_exit;
    }

    fseek(fp,0,SEEK_END);
    file_len = ftell(fp);
    fseek(fp,0,SEEK_SET);

    fw_header = (struct hcfota_header *)read_buff;
    if(file_len > header_len)
    {
        int read_cnt = 0;
        int read_total;
        int read_len = header_len > sizeof(read_buff) ? header_len : sizeof(read_buff);

        read_total = read_len;
        while(read_len)
        {
            len = fread(fw_header+read_cnt, 1, read_len, fp);
            if (len <= 0)
            {
                break;
            }

            read_cnt += len;
            read_len -= len;
        }

        if (read_cnt != read_total) 
        {
            printf("%s fw header len not match.\n", __func__);
            fclose(fp);
            goto usb_check_exit; 
        }

    }
    else
    {
        printf("%s fw header len error.\n", __func__);
        fclose(fp);
        goto usb_check_exit; 
    }
    fclose(fp);

    if (*(unsigned int *)&fw_header->board[0] == 0x5a5aa5a5) 
    {
        //the upgrade file is raw spinorflash file.
        version = *(uint32_t *)&read_buff[0x50];
        product_id = (uint8_t *)&read_buff[0x60];
        ignore_version_check = 0;
    } 
    else 
    {
        version = fw_header->version;
        product_id = fw_header->board;
        ignore_version_check = fw_header->ignore_version_check;
    }

    printf("local product:%s, fw product:%s\n",sys_data->product_id, (char*)product_id);
    printf("local version:%u, fw version:%u\n",local_version, (unsigned int)version);

    if (memcmp(product_id, (char *)sys_data->product_id, sizeof(fw_header->board)) == 0) 
    {
        if(ignore_version_check || 
            (version != local_version))        
        {
            ret = API_SUCCESS;
            goto usb_check_exit;
        }
    } 

usb_check_exit:
    if (dirp)
        closedir(dirp);
            
    return ret;
}


static int mtd_upgrade_callback(hcfota_report_event_e event, unsigned long param, unsigned long usrdata)
{
    control_msg_t msg = {0};

    if (HCFOTA_REPORT_EVENT_UPGRADE_PROGRESS == event){
        msg.msg_type = MSG_TYPE_UPG_BURN_PROGRESS;
        msg.msg_code = (uint32_t)param;
        api_control_send_msg(&msg);
        printf("burning %d ...\n", (int)param);

    }else if (HCFOTA_REPORT_EVENT_DOWNLOAD_PROGRESS == event){
        printf("download %d ...\n", (int)param);
    }
    return 0;
}

static void *sys_upg_usb_task(void *arg)
{
	uint32_t timeout = (uint32_t)arg;
    char file_path[512];
    uint32_t file_len = 0;
    char *upg_buf = NULL;
    uint32_t read_len;
    FILE *fp = NULL;

    control_msg_t msg = {0};

	//step 1: checking if exit USB file.
    if (API_FAILURE == sys_upg_usb_filepath_get(timeout, file_path, sizeof(file_path)))
	   goto usb_upg_ext;	

    msg.msg_type = MSG_TYPE_USB_UPGRADE;
    api_control_send_msg(&msg);
    api_sleep_ms(500);

    //step 2: read USB data to memory
    fp = fopen(file_path, "rb+");
    if (NULL == fp) {
        printf("%s(), line: %d. open %s fail!\n", __func__, __LINE__, file_path);
        msg.msg_type = MSG_TYPE_UPG_STATUS;
        msg.msg_code = UPG_STATUS_USB_OPEN_FILE_ERR;
        api_control_send_msg(&msg);
        goto usb_upg_ext;
    }
    fseek(fp,0,SEEK_END);
    file_len = ftell(fp);
    printf("%s(), line: %d. file length: %d\n", __func__, __LINE__, (int)file_len);
    if (file_len >= MAX_UPG_LENGTH){
        printf("%s(), line: %d. file too big!\n", __func__, __LINE__);
        msg.msg_type = MSG_TYPE_UPG_STATUS;
        msg.msg_code = UPG_STATUS_USB_FILE_TOO_LARGE;
        api_control_send_msg(&msg);
        goto usb_upg_ext;
    }
    upg_buf = api_upgrade_buffer_alloc(file_len);    
    if (NULL == upg_buf){
        printf("%s(), line: %d. malloc %d buffer fail!\n", 
            __func__, __LINE__, (int)file_len);
        goto usb_upg_ext;
    }

    fseek(fp,0,SEEK_SET);
    read_len = 0;
    int read_cnt = 0;
    while(read_len < file_len){
        read_cnt = fread(upg_buf+read_len, 1, READ_LENGTH, fp);
        if (read_cnt <= 0){
            break;
        }

        read_len += read_cnt;
        //here send message to show
        msg.msg_type = MSG_TYPE_UPG_DOWNLOAD_PROGRESS;
        msg.msg_code = read_len * 100 / file_len;
        api_control_send_msg(&msg);

        api_sleep_ms(50);
        printf("read %d(%d%%)\n",(int)read_len, (int)msg.msg_code);
    }
    if (read_len < file_len){
        printf("%s(), line: %d. read ugrade file error, length: %d/%d!\n", 
            __func__, __LINE__, (int)read_len, (int)file_len);    
        msg.msg_type = MSG_TYPE_UPG_STATUS;
        msg.msg_code = UPG_STATUS_USB_READ_ERR;
        api_control_send_msg(&msg);
        goto usb_upg_ext;

    }
    printf("%s(), line: %d. read ugrade file done: %d!\n", __func__, __LINE__, (int)read_len);


    //step 3: burn USB data to flash
    sys_upg_flash_burn(upg_buf, file_len);

usb_upg_ext:
    if (fp)
        fclose(fp);
    if(upg_buf)
        api_upgrade_buffer_free(upg_buf);

    printf("%s(), line: %d. exit!\n", __func__, __LINE__);    
    m_usb_upgrade = 0;

    return NULL;
}


static int sys_upg_fail_proc(int fail_ret)
{
    control_msg_t msg = {0};

    if (!fail_ret)
        return API_SUCCESS;

    msg.msg_type = MSG_TYPE_UPG_STATUS;

    switch (fail_ret)
    {
    case HCFOTA_ERR_PRODUCT:
         msg.msg_code = UPG_STATUS_PRODUCT_ID_MISMATCH;
         break;
    case HCFOTA_ERR_VERSION:
        msg.msg_code = UPG_STATUS_VERSION_IS_OLD;
        break;
    case HCFOTA_ERR_HEADER_CRC:
        msg.msg_code = UPG_STATUS_FILE_CRC_ERROR;
        break;
    case HCFOTA_ERR_PAYLOAD_CRC:
        msg.msg_code = UPG_STATUS_FILE_CRC_ERROR;
        break;
    case HCFOTA_ERR_DECOMPRESSS:
        msg.msg_code = UPG_STATUS_FILE_UNZIP_ERROR;
        break;
    case HCFOTA_ERR_UPGRADE:
        msg.msg_code = UPG_STATUS_BURN_FAIL;
        break;
    // case HCFOTA_ERR_DOWNLOAD:
    //     break;
    // case HCFOTA_ERR_LOADFOTA:
    //     break;
    default:
        break;
    }

    printf("%s(), line: %d. ugrade fail:%d\n", __func__, __LINE__, fail_ret);
    if (msg.msg_code){
        api_control_send_msg(&msg);
#if 0
        if (HCFOTA_ERR_UPGRADE == fail_ret){
            api_sleep_ms(3000);        
            api_system_reboot();
        }
#endif        
    }

    return API_SUCCESS;
}

int sys_upg_flash_burn(char *buff, uint32_t length)
{
    int ret;
    control_msg_t msg = {0};

    msg.msg_type = MSG_TYPE_UPG_STATUS;
    msg.msg_code = UPG_STATUS_BURN_START;
    api_control_send_msg(&msg);
    api_sleep_ms(200);

    //burn USB data to flash
#ifdef APPMANAGER_SUPPORT //only support in linux
    (void)buff;
    (void)length;
    api_upgrade_buffer_sync();
    ret = hcfota_url_checkonly(UPGRADE_APP_TEMP_OTA_BIN, 0);
#else
    ret = hcfota_memory_checkonly(buff, length, 0);
#endif

    if (0 == ret) {
    #ifdef APPMANAGER_SUPPORT //only support in linux
        ret = api_app_command_upgrade(UPGRADE_APP_TEMP_OTA_BIN);
        if (0 == ret){
            //send upgrade command OK, entering upgrade app.
            while(1)
                sleep(1);
        }
    #else
        ret = hcfota_memory(buff, length, mtd_upgrade_callback, 0);
    #endif        

    }

    //burn USB data to flash
    msg.msg_type = MSG_TYPE_UPG_STATUS;
    if (0 == ret){
        if (m_usb_upgrade){
            printf("%s(), line: %d. ugrade OK. Plugout U-disk, then reboot ...\n", __func__, __LINE__);
            msg.msg_code = UPG_STATUS_BURN_OK;
            api_control_send_msg(&msg);

            //sys_usb_dev_wait_plugout(30000); //wait 30s timeout
            api_sleep_ms(3000);        
            api_system_reboot();
        }else{
            printf("%s(), line: %d. ugrade OK, reboot now ......\n", __func__, __LINE__);
            msg.msg_code = UPG_STATUS_BURN_OK;
            api_control_send_msg(&msg);
            api_sleep_ms(3000);        
            api_system_reboot();
        }
    }else{
        ret = sys_upg_fail_proc(ret);
    }

    return ret;

}

int sys_upg_usb_check(uint32_t timeout)
{
    pthread_t thread_id = 0;
    pthread_attr_t attr;

    if (m_usb_upgrade){
        printf("%s(), line: %d. usb uprade task is running!\n", __func__, __LINE__);
        return API_SUCCESS;
    }
    //create the message task
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
    if(pthread_create(&thread_id, &attr, sys_upg_usb_task, (void*)timeout)) {
        pthread_attr_destroy(&attr);
        return API_FAILURE;
    }
    
    m_usb_upgrade = 1;
    pthread_attr_destroy(&attr);
    return API_SUCCESS;
}
