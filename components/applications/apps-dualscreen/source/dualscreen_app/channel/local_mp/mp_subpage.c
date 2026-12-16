/*
 * @Description: 
 * @Autor: Yanisin.chen
 * @Date: 2022-12-29 10:53:06
 */
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <time.h>

#include "file_mgr.h"
#include "com_api.h"
#include "osd_com.h"
#include "key_event.h"

#include "media_player.h"
#include <dirent.h>
#include "glist.h"
#include <sys/stat.h>

#include "local_mp_ui.h"
#include "local_mp_ui_helpers.h"
#include "mp_subpage.h"
#include "mp_mainpage.h"

#include "screen.h"
#include "setup.h"
#include "factory_setting.h"
#include "mp_fspage.h"
#include "com_api.h"

extern SCREEN_SUBMP_E screen_submp;
static int g_disk_focus_index = 1;
/* default focus on first disk */

static void _mp_subpage_event_hander_proc(lv_event_t * e)
{
    lv_obj_t * target = lv_event_get_target(e);

    if(lv_obj_get_index(lv_obj_get_parent(target))==0){
        _ui_screen_change(ui_mainpage, 0, 0);
    }else{

        int obj_cont_index = lv_obj_get_index(lv_obj_get_parent(target));
        g_disk_focus_index = obj_cont_index;
        partition_info_t * cur_temp_partition = mmp_get_partition_info();
        api_set_partition_info(obj_cont_index-1);
        file_list_t* filelist = app_get_file_list();

        /* media_filelist record media_list absolute path when into media list 
        * if user access other partition, reset media_filelist and rebuild it,
        * else user access same partition , remain media_filelist */
        if(filelist)
        {
            if(strncmp(filelist->dir_path, cur_temp_partition->used_dev, strlen(cur_temp_partition->used_dev)) != 0)
            {
                app_media_list_all_free();
            }
        }

        _ui_screen_change(ui_fspage, 0, 0);  
    }

}


void sub_page_keyinput_event_cb(lv_event_t *event)
{
    lv_event_code_t code = lv_event_get_code(event);
    lv_obj_t * target = lv_event_get_target(event);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if(code == LV_EVENT_KEY)
    {
        int keypad_value = lv_indev_get_key(lv_indev_get_act());
        switch(keypad_value){
            case LV_KEY_UP:
                lv_group_focus_next(lv_group_get_default());
                break;
            case LV_KEY_DOWN:
                lv_group_focus_prev(lv_group_get_default());
                break;
            case LV_KEY_LEFT:
                lv_group_focus_prev(lv_group_get_default());
                break;
            case LV_KEY_RIGHT:
                lv_group_focus_next(lv_group_get_default());
                break;
            case LV_KEY_ESC:
                _ui_screen_change(ui_mainpage, 0, 0);
                break;
            case LV_KEY_ENTER:
                _mp_subpage_event_hander_proc(event);
            default :
                break;
        }
    }

    if(indev_type == LV_INDEV_TYPE_POINTER)
    {
        if(code == LV_EVENT_CLICKED){
            _mp_subpage_event_hander_proc(event);
        }
    }
}


static void _disk_partition_foucs_handle(void)
{
    lv_obj_t* container = lv_obj_get_child(ui_subpage,1);
    /* ui container widget = ui_return_widget + ui_disk_widget */
    int container_count = lv_obj_get_child_cnt(container);
    g_disk_focus_index = g_disk_focus_index > container_count-1 ? container_count -1 : g_disk_focus_index ; 

    for(int i = 0; i < g_disk_focus_index; i++){
        lv_group_focus_next(lv_group_get_default());
    }

    return ;
}



void subpage_open(void)
{
    sub_group= lv_group_create();
    key_set_group(sub_group);
    create_subpage_scr();
    screen_submp=SCREEN_SUBMP1;
    _disk_partition_foucs_handle();
}

void subpage_close(void)
{
    lv_group_remove_all_objs(sub_group);
    lv_group_del(sub_group);
    clear_subpage_scr();
}

static int win_partition_disk_ui_update(void)
{
    int child_index = 0;
    partition_info_t * part_info = mmp_get_partition_info();
    lv_obj_t* container = lv_obj_get_child(ui_subpage,1);
    /* ui container widget = ui_return_widget + ui_disk_widget */
    int ui_disk_count = lv_obj_get_child_cnt(container) - 1;
    
    for(int i = 0 ; i < ui_disk_count; i++)
    {
        child_index = lv_obj_get_child_cnt(container) - 1;
        lv_obj_del(lv_obj_get_child(container,child_index));
        /* 
         * after obj del ,parent obj ->child obj index change
         * so get current child cnd and child index which you
         * want to del
         * */
    }

    if(part_info->count == 0){
        return -1;
    }

    partition_disk_widget_update(container, part_info->count);
    
    return 0;
}

/* need partition disk check ,cover disk into and disk exit case */
static void partition_hotplug_msg_handle(control_msg_t* ctl_msg)
{
    if(ctl_msg->msg_type == MSG_TYPE_USB_MOUNT 
         ||ctl_msg->msg_type == MSG_TYPE_SD_MOUNT){
        win_partition_disk_ui_update();
    }else if(ctl_msg->msg_type == MSG_TYPE_USB_UNMOUNT
          || ctl_msg->msg_type == MSG_TYPE_USB_UNMOUNT_FAIL
          || ctl_msg->msg_type == MSG_TYPE_SD_UNMOUNT
          || ctl_msg->msg_type == MSG_TYPE_SD_UNMOUNT_FAIL){
        int ret = win_partition_disk_ui_update();
        if(ret == -1){
            _ui_screen_change(ui_mainpage, 0, 0);
        }
    }

}

void subpage_sys_message_control(void *arg1, void *arg2)
{
    (void)arg2;
    control_msg_t *ctl_msg = (control_msg_t*)arg1;
    if(ctl_msg->msg_type == MSG_TYPE_USB_MOUNT 
         ||ctl_msg->msg_type == MSG_TYPE_USB_UNMOUNT
         ||ctl_msg->msg_type == MSG_TYPE_USB_UNMOUNT_FAIL
         ||ctl_msg->msg_type == MSG_TYPE_SD_MOUNT
         ||ctl_msg->msg_type == MSG_TYPE_SD_UNMOUNT
         ||ctl_msg->msg_type == MSG_TYPE_SD_UNMOUNT_FAIL){
        partition_hotplug_msg_handle(ctl_msg);   
    }
}
