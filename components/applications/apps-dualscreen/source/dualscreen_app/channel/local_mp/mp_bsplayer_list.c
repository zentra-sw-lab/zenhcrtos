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
#include "win_media_list.h"
#include <hcuapi/vidmp.h>

#include "local_mp_ui.h"
#include "mp_mainpage.h"
#include "mp_subpage.h"
#include "mp_fspage.h"
#include "mp_ctrlbarpage.h"
#include "mp_ebook.h"
#include "src/font/lv_font.h"
#include "setup.h"
#include "factory_setting.h"

#include "mul_lang_text.h"

#include "mp_bsplayer_list.h"
#include "backstage_player.h"
#include "mp_playerinfo.h"

static lv_obj_t * mplist_item[MAX_MPLIST_ITEM] ={NULL};
static lv_obj_t * musiclist_obj=NULL; 
static lv_obj_t * lastfocus_obj = NULL;
static lv_obj_t * pageup_obj = NULL;
static lv_obj_t * pagedown_obj = NULL;

file_list_t bs_play_filelist={0};   //only use for file list 
obj_list_ctrl_t bs_listctrl={0};    //use for key ctrl to focus lvgl obj like dts sys
glist *player_url_glist=NULL;

// return checkbox ->label
static lv_obj_t* create_list_subbtn_with_checkbox(lv_obj_t *parent)
{
    lv_obj_t *list_btn;
    list_btn = lv_list_add_btn(parent, NULL,NULL);
    lv_obj_align(list_btn, LV_ALIGN_LEFT_MID, 0, 0);
    lv_group_remove_obj(list_btn);

    lv_obj_set_size(list_btn,LV_PCT(100),LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(list_btn,2,0);
    lv_obj_set_style_pad_hor(list_btn,0,0);
    lv_obj_set_style_border_opa(list_btn, LV_OPA_0, 0);

    lv_obj_set_style_bg_opa(list_btn, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(list_btn, LV_OPA_100,  LV_STATE_FOCUSED);
    lv_obj_set_style_bg_color(list_btn, lv_palette_main(LV_PALETTE_BLUE),  LV_STATE_FOCUSED);

    lv_obj_set_style_text_color(list_btn, lv_color_white(), 0);
    lv_obj_set_style_text_color(list_btn, lv_color_black(),  LV_STATE_FOCUSED);
    lv_obj_set_style_text_font(list_btn, &LISTFONT_3000, 0);
    lv_group_add_obj(lv_group_get_default(),list_btn);
    lv_obj_add_event_cb(list_btn, musiclist_win_event_cb, LV_EVENT_ALL, NULL);
    
    //add checkbox child id 0
    lv_obj_t * checkbox=lv_checkbox_create(list_btn);
    lv_group_remove_obj(checkbox);
    lv_obj_add_state(checkbox , LV_STATE_DISABLED);
    lv_obj_set_style_text_color(checkbox, lv_color_white(), 0);
    lv_checkbox_set_text(checkbox, ""); 
    lv_obj_align(checkbox, LV_ALIGN_LEFT_MID, 0, 0);

    //add label child id 1
    lv_obj_t * sublabel=lv_label_create(checkbox);
    lv_obj_set_width(sublabel,CHECKBOX_LAB_W);
    lv_obj_set_style_bg_opa(sublabel, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(sublabel, LV_OPA_100,  LV_STATE_FOCUSED);
    lv_obj_set_style_bg_color(sublabel, lv_palette_main(LV_PALETTE_BLUE),  LV_STATE_FOCUSED);

    lv_obj_set_style_text_color(sublabel, lv_color_white(), 0);
    lv_obj_set_style_text_color(sublabel, lv_color_black(),  LV_STATE_FOCUSED);
    lv_obj_set_style_text_font(sublabel, &LISTFONT_3000, 0);
    lv_obj_align(sublabel,LV_ALIGN_LEFT_MID,CHECKBOX_LAB_X_OFS,0); //off set 

    lv_label_set_long_mode(sublabel,  LV_LABEL_LONG_CLIP);
    return sublabel;

}

//create a subobj with style 
lv_obj_t* create_list_sub_text_obj2(lv_obj_t *parent,int w, int h)
{
    static lv_obj_t *list_label;
    list_label = lv_list_add_text(parent, " ");
    lv_obj_set_style_text_align(list_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_size(list_label,LV_PCT(w),LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(list_label,MPPLAYLIST_LAB_PANHOR,0);
    lv_obj_set_style_pad_ver(list_label,MPPLAYLIST_LAB_PADVER,0);

    lv_obj_set_style_border_width(list_label, 2, 0);
    lv_obj_set_style_border_color(list_label, lv_color_white(), 0);
    lv_obj_set_style_border_opa(list_label, LV_OPA_0, 0);
    // lv_obj_set_style_border_opa(list_label, LV_OPA_100, LV_STATE_CHECKED);

    lv_obj_set_style_bg_opa(list_label, LV_OPA_0, 0);
    lv_obj_set_style_bg_opa(list_label, LV_OPA_100, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(list_label, lv_palette_main(LV_PALETTE_BLUE), LV_STATE_CHECKED);

    lv_obj_set_style_text_color(list_label, lv_color_white(), 0);
    lv_obj_set_style_text_color(list_label, lv_color_black(), LV_STATE_CHECKED);

    lv_obj_set_style_text_font(list_label, &LISTFONT_3000, 0);
    lv_label_set_long_mode(list_label,  LV_LABEL_LONG_CLIP);

    return list_label;
}

void create_musiclist_subwin(lv_obj_t* p,int w ,int h,lv_obj_t* sub_btn)
{
    musiclist_obj=create_list_obj2(p,w,h);
#ifdef LVGL_RESOLUTION_240P_SUPPORT
    lv_obj_set_height(musiclist_obj,LV_PCT(80));
    lv_obj_add_flag(musiclist_obj,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(musiclist_obj, LV_OBJ_FLAG_SCROLL_ON_FOCUS);     /// Flags
#endif
    for(int i=0;i<MAX_MPLIST_ITEM;i++)
        mplist_item[i]=create_list_subbtn_with_checkbox(musiclist_obj);
    lastfocus_obj = sub_btn ;
    lv_obj_add_event_cb(musiclist_obj, musiclist_win_event_cb, LV_EVENT_ALL, sub_btn);
    lv_group_focus_obj(musiclist_obj);
}

bool find_checkbox_form_glist(char * fslist_string,glist* player_glist)
{
    glist* temp_glist=player_glist->next; //从第一项开始，第0项无数据
    while(temp_glist!=NULL&&temp_glist->data!=NULL){
        if(strcmp(fslist_string,temp_glist->data)==0)
            return true;
        else{
            temp_glist=temp_glist->next;
        }
    }
    return false;
}
int add_checkbox2_musiclist(file_list_t *file_list)
{
    int node_count=file_list->file_count+file_list->dir_count;
    for(int i=0;i<node_count;i++){
        file_node_t *file_node=file_mgr_get_file_node(&bs_play_filelist,i);
        char  path_fullname[1024]={0};
        file_mgr_get_fullname(path_fullname, bs_play_filelist.dir_path, file_node->name);
        if(find_checkbox_form_glist(path_fullname,player_url_glist)==true){
            file_node->user_data=1;
        }
        else{
            file_node->user_data=0;
        }
    }
    return 0;
}

int clear_musiclist(void)
{
    for(int i =0;i<MAX_MPLIST_ITEM;i++){
        lv_label_set_text(mplist_item[i]," ");
        //lv_obj_clear_state(lv_obj_get_parent(lv_obj_get_parent(mplist_item[i])),LV_STATE_FOCUSED);
        lv_obj_clear_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);
        lv_label_set_long_mode(mplist_item[i], LV_LABEL_LONG_CLIP);
    }
    return 0;
}

int draw_musiclist(void)
{
    file_node_t *file_node = NULL;
    int node_start = bs_listctrl.top;
    int foucus_idx = bs_play_filelist.item_index-node_start;
    clear_musiclist();
    for(int i =0;i<MAX_MPLIST_ITEM;i++){
        file_node=file_mgr_get_file_node(&bs_play_filelist,node_start);
        if(file_node==NULL)
           break;
        lv_label_set_text_fmt(mplist_item[i],"%s",file_node->name);
        if(file_node->user_data==1){
            lv_obj_add_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);
        }else{
            lv_obj_clear_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);            
        }
        node_start++;
    }
    lv_group_focus_obj(lv_obj_get_parent(lv_obj_get_parent(mplist_item[foucus_idx])));
    lv_label_set_long_mode(mplist_item[foucus_idx], LV_LABEL_LONG_SCROLL_CIRCULAR);
}

static void hidden_music_list_win(void)
{
    if( !lv_obj_has_flag(musiclist_obj, LV_OBJ_FLAG_HIDDEN)){
        lv_obj_add_flag(musiclist_obj, LV_OBJ_FLAG_HIDDEN);
    }

    if(pageup_obj){
        if( !lv_obj_has_flag(pageup_obj, LV_OBJ_FLAG_HIDDEN)){
            lv_obj_add_flag(pageup_obj, LV_OBJ_FLAG_HIDDEN);
        }
    }

    if(pagedown_obj){
        if( !lv_obj_has_flag(pagedown_obj, LV_OBJ_FLAG_HIDDEN)){
            lv_obj_add_flag(pagedown_obj, LV_OBJ_FLAG_HIDDEN);
        }
    }

}

static void clean_music_list_win(void)
{
    if(musiclist_obj){
        lv_obj_del(musiclist_obj);
        musiclist_obj = NULL;
    }

    if(pageup_obj){
        lv_obj_del(pageup_obj);
        pageup_obj = NULL;
    }

    if(pagedown_obj){
        lv_obj_del(pagedown_obj);
        pagedown_obj = NULL;
    }

}

int bs_player_add_in_glist(file_list_t *m_cur_file_list,glist* player_glist)
{
    char *m_play_path_name=(char *)malloc(1024);    //need to free all glist_t
    file_node_t *file_node = NULL;
    file_node = file_mgr_get_file_node(m_cur_file_list, m_cur_file_list->item_index);
    file_mgr_get_fullname(m_play_path_name, m_cur_file_list->dir_path, file_node->name);
    player_glist=glist_append(player_glist,m_play_path_name);
    return 0;
}
//find same name in glist and del them
static int bs_player_delnode_form_glist(glist* player_glist,char * string_to_find)
{
    glist* temp_glist=player_glist->next;//第0 项无数据，从第1项开始
    glist* glist_del=NULL;
    while(temp_glist){
        if(temp_glist!=NULL&&temp_glist->data!=NULL){
            if(strcmp(string_to_find,temp_glist->data)==0){
                glist_del=temp_glist;
                break;
            }
            else{
                temp_glist=temp_glist->next;
            }
                
        }
    }
    if(glist_del){
        if(glist_del->data){
            free(glist_del->data);
            glist_del->data=NULL;//free data 
        }
        player_glist=glist_delete_link(player_glist,glist_del);
        glist_del=NULL;
    }
    return 0;
} 

int musiclist_enter(int index)
{
    bool is_root = false;
    uint16_t file_idx;   
    char *cur_file_name = NULL;
    file_node_t *file_node = NULL;
    cur_file_name = calloc(1, MAX_FILE_NAME + 1);
    char * m_cur_fullname=(char *)malloc(1024);
    if(!cur_file_name){
	    printf("Not enough memory.\n");
    }
    is_root = win_media_is_root_dir(&bs_play_filelist);
    

    //handle fslist index
    if (index == 0){

        if (is_root)
        {

        } else {
        // go to upper dir.
            char *parent_dir;
            parent_dir = calloc(1, MAX_FILE_NAME);
            if(!parent_dir){
                if(cur_file_name)
                {
                    free(cur_file_name);
                    cur_file_name=NULL;
                }
                    
            }

            strcpy(cur_file_name, bs_play_filelist.dir_path);
            win_get_parent_dirname(parent_dir, bs_play_filelist.dir_path);
            file_mgr_create_list(&bs_play_filelist, parent_dir);

            file_idx = win_get_file_idx_fullname(&bs_play_filelist, cur_file_name);
            //  printf("%s(), line:%d, upper dir:%s, index:%d\n", __FUNCTION__, __LINE__, 
            //     parent_dir, file_idx);        
            if (INVALID_VALUE_16 == file_idx)
                file_idx = 0;
            //keep the upper directory's foucs 
            bs_play_filelist.item_index = file_idx;
            osd_list_ctrl_reset(&bs_listctrl, 12, 
                bs_play_filelist.dir_count + bs_play_filelist.file_count, file_idx);
            draw_musiclist();
	        free(parent_dir);
        }
        free(cur_file_name);
        cur_file_name=NULL;

    }
    else
    {
        file_node = file_mgr_get_file_node(&bs_play_filelist, index);
        if (NULL == file_node){
            printf("file_mgr_get_file_node() fail!\n");
            if(cur_file_name!=NULL){
                free(cur_file_name);
                cur_file_name=NULL;
            }else if (m_cur_fullname!=NULL)
            {
                free(m_cur_fullname);
                m_cur_fullname=NULL;
            }
            return -1;
        }   
        file_mgr_get_fullname(m_cur_fullname, bs_play_filelist.dir_path, file_node->name);
        if (file_node->type == FILE_DIR){
            //enter next dir
            // printf("%s(), line:%d, enter next dir: %s\n", __FUNCTION__, __LINE__, m_cur_fullname);        
            file_mgr_create_list(&bs_play_filelist, m_cur_fullname);
            //draw lvgl obj
            bs_play_filelist.item_index = 0;
            osd_list_ctrl_reset(&bs_listctrl, 12, 
            bs_play_filelist.dir_count + bs_play_filelist.file_count, 0);
            //had to check file node if has checkbox 
            add_checkbox2_musiclist(&bs_play_filelist);
            draw_musiclist();
        }
        else {
            int obj_index=index-bs_listctrl.top;//offset
            if(file_node->user_data==0)
            {
                lv_obj_add_state(lv_obj_get_parent(mplist_item[obj_index]),LV_STATE_CHECKED);
                bs_player_add_in_glist(&bs_play_filelist,player_url_glist);//glist 如果传参的是空指针，无法创建glist
                file_node->user_data=1; //mean has checkbox state  
            }
            else{
                lv_obj_clear_state(lv_obj_get_parent(mplist_item[obj_index]),LV_STATE_CHECKED);
                char * string_to_del=m_cur_fullname;
                bs_player_delnode_form_glist(player_url_glist,string_to_del);
                file_node->user_data=0; //mean has not checkbox state  
            }
        }
    }
    if (m_cur_fullname!=NULL)
    {
        free(m_cur_fullname);
        m_cur_fullname=NULL;
    }
    if(cur_file_name!=NULL)
    {
        free(cur_file_name);
        cur_file_name=NULL;
    }
       
    return 0;

}

int musiclist_win_add_data(void)
{
    // init once
    if(bs_play_filelist.list==NULL) {
        memset(&bs_play_filelist,0,sizeof(file_list_t));
        bs_play_filelist.media_type= MEDIA_TYPE_MUSIC;
        if ('\0' == bs_play_filelist.dir_path[0])
            strncpy(bs_play_filelist.dir_path, MOUNT_ROOT_DIR, MAX_FILE_NAME-1);
            // do something when insert sd& usb
        file_mgr_create_list(&bs_play_filelist,bs_play_filelist.dir_path);

    }
    if(player_url_glist==NULL)
    {
        player_url_glist=(glist*)malloc(sizeof(glist));
        memset(player_url_glist,0,sizeof(glist));
    }
    osd_list_ctrl_reset(&bs_listctrl, MAX_MPLIST_ITEM, 
    bs_play_filelist.dir_count + bs_play_filelist.file_count, bs_play_filelist.item_index); 
    draw_musiclist();
    return 0;
}
static int musiclist_ctrl_proc(obj_list_ctrl_t *list_ctrl, uint16_t vkey, uint16_t pos)
{
    int node_start;
    file_node_t *file_node = NULL;
    uint16_t item_new_pos = 0;
    if (osd_list_ctrl_update2(list_ctrl, vkey, pos, &item_new_pos))
    {
        node_start = list_ctrl->top;
        for (int i = 0; i < list_ctrl->depth; i ++){
            if (node_start < list_ctrl->count){
                file_node = file_mgr_get_file_node(&bs_play_filelist, node_start);
                lv_label_set_text_fmt(mplist_item[i], "%s" ,file_node->name);
                if(file_node->user_data==1)//pending
                    lv_obj_add_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);
                else if(file_node->user_data==0)
                    lv_obj_clear_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);
            }else{
                lv_label_set_text(mplist_item[i], "");
                lv_obj_clear_state(lv_obj_get_parent(mplist_item[i]),LV_STATE_CHECKED);
            }
            node_start ++;
        }
    }
   for(int j=0;j<list_ctrl->depth;j++){
        lv_label_set_long_mode(mplist_item[j], LV_LABEL_LONG_CLIP);
    }
    int focus_idx = item_new_pos - list_ctrl->top; 
    lv_group_focus_obj(lv_obj_get_parent(lv_obj_get_parent(mplist_item[focus_idx])));
    lv_label_set_long_mode(mplist_item[focus_idx], LV_LABEL_LONG_SCROLL_CIRCULAR);
    return item_new_pos; 
}

void musiclist_win_event_cb(lv_event_t * e )
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_target(e);
    lv_obj_t * user_data = lv_event_get_user_data(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(code ==LV_EVENT_KEY)
    {
        int vkey=0;
        uint16_t new_item_idx = 0;
        uint16_t old_item_idx = bs_play_filelist.item_index;
        uint16_t key = lv_indev_get_key(lv_indev_get_act());

        switch (key)
        {
            case LV_KEY_UP:
                vkey=V_KEY_UP;
                new_item_idx = musiclist_ctrl_proc(&bs_listctrl, vkey, old_item_idx);
                bs_play_filelist.item_index = new_item_idx;
                break;
            case LV_KEY_DOWN:
                vkey=V_KEY_DOWN;
                new_item_idx = musiclist_ctrl_proc(&bs_listctrl, vkey, old_item_idx);
                bs_play_filelist.item_index = new_item_idx;
                break;
            case LV_KEY_RIGHT:
                musiclist_enter(bs_play_filelist.item_index);
                break;
            case LV_KEY_LEFT:
                musiclist_enter(0);//index 0 mean back
                break;
            case LV_KEY_ENTER:
                musiclist_enter(bs_play_filelist.item_index);
                break;
            case LV_KEY_ESC:
                hidden_music_list_win();
                if(lastfocus_obj)
                {
                    lv_group_focus_obj(lastfocus_obj);
                }
                break;
            default :
                break;
        }
    }

    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            /* update ui focus obj then do media opt */
            int index = lv_obj_get_index(target);
            lv_group_focus_obj(target);

            int new_pos = bs_listctrl.top + index;
            osd_list_ctrl_update_by_index(&bs_listctrl, new_pos);
            bs_play_filelist.item_index = new_pos;
            musiclist_enter(bs_play_filelist.item_index);
        }
    }


}

static void music_list_pagebtn_event_handler(lv_event_t* e)
{
    int act_key = 0;
    uint16_t old_item_idx = bs_play_filelist.item_index; 
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * target = lv_event_get_target(e);
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());

    if(indev_type == LV_INDEV_TYPE_POINTER){
        if(code == LV_EVENT_CLICKED){
            if(target == pageup_obj){
                act_key = V_KEY_P_UP;
                bs_play_filelist.item_index = musiclist_ctrl_proc(&bs_listctrl, act_key, old_item_idx);
            }else if(target == pagedown_obj){
                act_key = V_KEY_P_UP;
                bs_play_filelist.item_index = musiclist_ctrl_proc(&bs_listctrl, act_key, old_item_idx);
            }
        }
    }

}


static void create_backstage_music_list_pagebtn_win(lv_obj_t * p)
{
    pageup_obj = lv_btn_create(p);
    lv_obj_set_style_bg_color(pageup_obj, lv_color_hex(0x323232), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(pageup_obj, lv_palette_main(LV_PALETTE_BLUE),  LV_STATE_FOCUSED);

    lv_obj_set_style_text_color(pageup_obj, lv_color_white(), 0);
    lv_obj_set_style_text_color(pageup_obj, lv_color_black(),  LV_STATE_FOCUSED);
    lv_obj_set_style_text_font(pageup_obj, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_align(pageup_obj, LV_ALIGN_CENTER, 0);

    lv_obj_set_style_shadow_opa(pageup_obj, 0, 0);

    lv_obj_set_size(pageup_obj, 80, 80);
    lv_obj_align_to(pageup_obj, musiclist_obj, LV_ALIGN_OUT_LEFT_TOP,-20, 0);
    lv_obj_add_event_cb(pageup_obj, music_list_pagebtn_event_handler, LV_EVENT_ALL, NULL);

    lv_obj_t* label = lv_label_create(pageup_obj);
    lv_obj_align(label, LV_ALIGN_CENTER,0,3);
    lv_label_set_text(label, LV_SYMBOL_UP);

    pagedown_obj = lv_btn_create(p);
    lv_obj_set_style_bg_color(pagedown_obj, lv_color_hex(0x323232), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(pagedown_obj, lv_palette_main(LV_PALETTE_BLUE),  LV_STATE_FOCUSED);

    lv_obj_set_style_text_color(pagedown_obj, lv_color_white(), 0);
    lv_obj_set_style_text_color(pagedown_obj, lv_color_black(),  LV_STATE_FOCUSED);
    lv_obj_set_style_text_font(pagedown_obj, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_align(pagedown_obj, LV_ALIGN_CENTER, 0);

    lv_obj_set_style_shadow_opa(pagedown_obj, 0, 0);

    lv_obj_set_size(pagedown_obj, 80, 80);
    lv_obj_align_to(pagedown_obj, musiclist_obj, LV_ALIGN_OUT_LEFT_BOTTOM, -20, 0);
    lv_obj_add_event_cb(pagedown_obj, music_list_pagebtn_event_handler, LV_EVENT_ALL, NULL);

    label = lv_label_create(pagedown_obj);
    lv_obj_align(label, LV_ALIGN_CENTER,0,6);
    lv_label_set_text(label, LV_SYMBOL_DOWN);

}


int create_musiclist_win(lv_obj_t* p,lv_obj_t* sub_btn)
{
    if(musiclist_obj && lv_obj_is_valid(musiclist_obj)){
        if(lv_obj_has_flag(musiclist_obj, LV_OBJ_FLAG_HIDDEN)){
            lv_obj_clear_flag(musiclist_obj, LV_OBJ_FLAG_HIDDEN);
        }

        if(pageup_obj && lv_obj_has_flag(pageup_obj, LV_OBJ_FLAG_HIDDEN)){
            lv_obj_clear_flag(pageup_obj, LV_OBJ_FLAG_HIDDEN);
        }

        if(pagedown_obj && lv_obj_has_flag(pagedown_obj, LV_OBJ_FLAG_HIDDEN)){
            lv_obj_clear_flag(pagedown_obj, LV_OBJ_FLAG_HIDDEN);
        }

        int node_start = bs_listctrl.top;
        int foucus_idx = bs_play_filelist.item_index-node_start;
        lv_group_focus_obj(lv_obj_get_parent(lv_obj_get_parent(mplist_item[foucus_idx])));

    }else{
        create_musiclist_subwin(p,BSLIST_WIN_W_PCT,69,sub_btn);
        musiclist_win_add_data();
        
        void * touchpad_handle = api_touchpad_evdev_handle_get();
        if(touchpad_handle){
            create_backstage_music_list_pagebtn_win(lv_scr_act());
        }
    }
    return 0;
}
void * get_bs_musiclist_t(void)
{
    return &bs_play_filelist;
} 
void * get_bs_osdlist_t(void)
{
    return &bs_listctrl;
} 
void* app_get_bsplayer_glist(void)
{
    return player_url_glist;
}

void* app_get_bsplayer_glist_addr(void)
{
    return &player_url_glist;
}
//for bs player stop bs music player and free glist$ file list 
int clear_all_bsplayer_mem(void)
{
    //for bs player stop bs music player and free glist$ file list 
    file_mgr_glist_free(app_get_bsplayer_glist());
    player_url_glist=NULL;
    file_mgr_free_list(get_bs_musiclist_t());
    return 0;     
}



int win_music_recources_ui_update(int argc ,void* argv)
{
    char * msg_code = (char *)argv;
    if(argc == MSG_TYPE_USB_UNMOUNT || argc == MSG_TYPE_USB_UNMOUNT_FAIL||
       argc == MSG_TYPE_SD_UNMOUNT || argc == MSG_TYPE_SD_UNMOUNT_FAIL){
        if(musiclist_obj && lv_obj_is_valid(musiclist_obj)){
            char* win_music_path = bs_play_filelist.dir_path;
            if(strcmp(win_music_path,MOUNT_ROOT_DIR) == 0){
                clear_all_bsplayer_mem();
                memset(&bs_play_filelist,0,sizeof(file_list_t));
                musiclist_win_add_data();
            }else{
                if(strstr(win_music_path,msg_code)){
                    clear_all_bsplayer_mem();
                    memset(&bs_play_filelist,0,sizeof(file_list_t));
                    clean_music_list_win();
                    lv_group_focus_obj(lastfocus_obj);
                }
            }
        }
    }
    return 0;
}

