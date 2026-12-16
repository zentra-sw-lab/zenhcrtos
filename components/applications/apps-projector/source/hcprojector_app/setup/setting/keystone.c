#include "app_config.h"

#ifdef KEYSTONE_SUPPORT

#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <hcuapi/dis.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <hcuapi/input-event-codes.h>
#include <stdlib.h>
#include <unistd.h>
#include "hcuapi/fb.h"
#include "setup.h"
#include "screen.h"
#include "factory_setting.h"
#include "../../mul_lang_text.h"
#include "../../app_config.h"
#include "com_api.h"
#include "osd_com.h"
#include "lv_drivers/display/fbdev.h"
#include "keystone_4p_core.h"

LV_IMG_DECLARE(img_idb_left_arrow);
LV_IMG_DECLARE(img_idb_right_arrow);
LV_IMG_DECLARE(img_idb_keystone_angle);

#ifdef PROJECTOR_VMOTOR_SUPPORT
 #define KEYSTONE_ADJUST_BAR_LEN 33 
#else 
  #define KEYSTONE_ADJUST_BAR_LEN 11
#endif

#ifdef LVGL_RESOLUTION_240P_SUPPORT
    #define KEYSTONE_FONT lv_font_montserrat_10
    #define KEYSTONE_LEFT_WIDTH_PCT LV_SIZE_CONTENT
#else
    #define KEYSTONE_FONT lv_font_montserrat_40
    #define KEYSTONE_LEFT_WIDTH_PCT 23
#endif

#define KEYSTONE_TOP          0
#define KEYSTONE_BOTTOM  1
#define KEYSTONE_STEP    8 // adjust step of display area_width
#define KEYSTONE_MIN_WIDTH   (DIS_SOURCE_FULL_W*1/4)//400

//Enable keystone 4p angle
//#define KEYSTONE_4P_ANGLE_ENABLE

lv_obj_t* keystone_scr;
//lv_group_t * keysone_g;
lv_obj_t* keystone_list;

static int m_fd_dis = -1;
static int16_t  width_top = 0, width_bottom = 0,max_width = 0;

extern lv_timer_t *timer_setting;
extern lv_obj_t *slave_scr_obj;
extern lv_obj_t *tab_btns;
extern lv_obj_t *setup_slave_root;
extern uint16_t tabv_act_id;
extern SCREEN_TYPE_E cur_scr;

static int keystone_set(int dir, uint16_t step);

static void keystone_init(void)
{	
	struct dis_screen_info dis_info;
	struct dis_keystone_param vhance;
	memset(&vhance, 0, sizeof(vhance));
	if(m_fd_dis < 0) {
    	m_fd_dis = open("/dev/dis" , O_RDWR);
    	if(m_fd_dis < 0) {
    		return ;
    	}
    }

    dis_info.distype = DIS_TYPE_HD;
    if(ioctl(m_fd_dis, DIS_GET_SCREEN_INFO, &dis_info)!=0){
    	perror("ioctl(get screeninfo)");
    }
    
    max_width = dis_info.area.w;
    width_bottom = width_top = dis_info.area.w;  
	if(0== projector_get_some_sys_param(P_KEYSTONE_TOP) || 0xff == projector_get_some_sys_param(P_KEYSTONE_TOP)){
        projector_set_some_sys_param(P_KEYSTONE_TOP, width_top);
        projector_set_some_sys_param(P_KEYSTONE_BOTTOM, width_bottom);
        projector_sys_param_save();
	}

}


#ifdef KEYSTONE_STRETCH_SUPPORT

#define MAX_KEYSTONE_WIDTH   1920
#define MAX_KEYSTONE_HEIGHT  1080

#if 0
//manual caculate the keystone height ratio by top_with and bottom_width
//the return ratio is 0 < ratio <= 100. <=0 is fail
static int m_height_ratio = -1;
static int keystone_height_ratio_cal(int top_w, int bottom_w)
{
    int ratio = -1;
    do {
        if (top_w == bottom_w){
            ratio = 100;
            break;
        }
        else if ((top_w < MAX_KEYSTONE_WIDTH && bottom_w < MAX_KEYSTONE_WIDTH) || 
                (top_w > MAX_KEYSTONE_WIDTH) || 
                (bottom_w > MAX_KEYSTONE_WIDTH)){
            ratio = -1;
            break;
        }

        if (top_w < MAX_KEYSTONE_WIDTH)
            ratio = (top_w * 100 / MAX_KEYSTONE_WIDTH);
        else if (bottom_w < MAX_KEYSTONE_WIDTH)
            ratio = (bottom_w * 100 / MAX_KEYSTONE_WIDTH);
        else 
            ratio = -1;
    } while (0);

    m_height_ratio = ratio;
    return ratio;
}

static int keystone_height_ratio_get(void)
{
    return m_height_ratio;
}

static int keystone_dis_height_get(int ori_height)
{
    //The customer can return/set the keystone height themselves
    if (-1 == keystone_height_ratio_get())
        return ori_height;

    return ori_height*keystone_height_ratio_get() / 100;
}

static int keystone_fb_height_get(int ori_height)
{
    //The customer can return/set the keystone height themselves
    if (-1 == keystone_height_ratio_get())
        return ori_height;

    return ori_height*keystone_height_ratio_get() / 100;
}

//Input the x,y,w,h of keystone, calculate and output the position and height(shorten) 
// of keystone, so that avoid the output image being draw high.
static int keystone_rect_transform(int *x, int *y, int *w, int *h)
{
    (void)x;
    (void)w;
    dis_screen_info_t screen_info = {0};

    api_get_screen_info(&screen_info);
    *h = keystone_fb_height_get(*h);
    *y = (screen_info.area.h - *h)/2;

    return 0;
}
#endif

//Input the x,y,w,h of keystone, calculate and output the position and height(shorten) 
// of keystone, so that avoid the output image being draw high.
static int keystone_rect_transform(int *x, int *y, int *w, int *h)
{
    struct dis_keystone_rect keystone_rect = { 0 };
    if (m_fd_dis < 0) {
        m_fd_dis = open("/dev/dis" , O_RDWR);
        if (m_fd_dis < 0) {
            return -1;
        }
    }

    keystone_rect.distype = DIS_TYPE_HD;
    keystone_rect.ori_area.x = *x;
    keystone_rect.ori_area.y = *y;
    keystone_rect.ori_area.w = *w;
    keystone_rect.ori_area.h = *h;

    printf("%s(), before: %d %d %d %d\n", __func__, *x, *y, *w, *h);

    //Input the x,y,w,h of keystone, calculate the position and height(shorten) of keystone, so that
    //avoid the output image being draw high.
    if (ioctl(m_fd_dis , DIS_GET_DST_RECT_OF_KEYSTONE , &keystone_rect) != 0) {
        perror("ioctl(get key stone rect)");
        return -1;
    }

    *x = keystone_rect.dst_area.x;
    *y = keystone_rect.dst_area.y;
    *w = keystone_rect.dst_area.w;
    *h = keystone_rect.dst_area.h;

    printf("%s(), after: %d %d %d %d\n", __func__, *x, *y, *w, *h);

    return 0;
}

void keystone_fb_viewport_scale(void)
{
    int fd = open(DEV_FB , O_RDWR);
    if (fd < 0) {
        printf("%s(), line:%d. open device: %s error!\n", 
            __func__, __LINE__, DEV_FB);
        return;
    }

    int x;
    int y;
    int w;
    int h;

    x = get_cur_osd_x();
    y = get_cur_osd_y();
    w = get_cur_osd_h();
    h = get_cur_osd_v();

    keystone_rect_transform(&x, &y, &w, &h);

    hcfb_viewport_t viewport = { 0 };
    hcfb_scale_t fb_scale;  
    dis_screen_info_t screen_info = {0};

    viewport.x = x;
    viewport.y = y;
    viewport.width = w;
    viewport.height = h;
    viewport.apply_now = true;
    viewport.enable = true;

    api_get_screen_info(&screen_info);
    fb_scale.h_div = screen_info.area.w >= screen_info.area.h ?  OSD_MAX_WIDTH : OSD_MAX_HEIGHT; 
    fb_scale.v_div = screen_info.area.w >= screen_info.area.h ?  OSD_MAX_HEIGHT : OSD_MAX_WIDTH; 
    fb_scale.h_mul = w;
    fb_scale.v_mul = h;

#ifdef CONFIG_LV_HC_KEYSTONE_EQUAL_SCALE
    //support anti-aliasing of bevel edge while keystone enable, but should
    //add more one screen frame buffer for fb (extra-buffer-size).
    //and the xres/yres for fb0 DTS must be screen really size.
    fbdev_set_viewport(&viewport);
#else
    ioctl(fd, HCFBIOSET_SCALE, &fb_scale); 
    ioctl(fd, HCFBIOSET_SET_VIEWPORT, &viewport);
#endif

    printf("viewport: %d %d %d %d\n", 
        viewport.x, viewport.y, viewport.width, viewport.height);

    close(fd);

    fb_zoom_t fb_zoom = {0,};
    fb_zoom.left = viewport.x;
    fb_zoom.top = viewport.y;
    fb_zoom.h_div = fb_scale.h_div;
    fb_zoom.v_div = fb_scale.v_div;
    fb_zoom.h_mul = fb_scale.h_mul;
    fb_zoom.v_mul = fb_scale.v_mul;
    api_fb_set_zoom_arg(&fb_zoom);

}

#endif //endif of KEYSTONE_STRETCH_SUPPORT


//Set the mininal threshold width of keystone to avoid
//the OSD/fb to be distorted.
#define KEYSTONE_WIDTH_MIN_PER  60
void set_keystone(int top_w, int bottom_w)
{
    if(m_fd_dis == -1)
    {
    	m_fd_dis = open("/dev/dis" , O_RDWR);
    	if(m_fd_dis < 0) {
    		return;
    	}
	}

    if (0 == max_width) {
        struct dis_screen_info dis_info = { 0, };
        dis_info.distype = DIS_TYPE_HD;
        if (!ioctl(m_fd_dis, DIS_GET_SCREEN_INFO, &dis_info)) 
            max_width = dis_info.area.w;
    }
    if (max_width) {
		int width_min = max_width*KEYSTONE_WIDTH_MIN_PER/100;
        if(top_w < width_min || bottom_w < width_min){
            return;
        }
    }

    struct dis_keystone_param vhance;
    memset(&vhance, 0, sizeof(vhance));
    vhance.distype = DIS_TYPE_HD;
    vhance.info.enable = 1;
    vhance.info.bg_enable = 0;
    vhance.info.width_up = top_w;
    vhance.info.width_down = bottom_w;

#ifdef KEYSTONE_STRETCH_SUPPORT
    static int top_w_bak = -1;
    static int bottom_w_bak = -1;

  #if 0
    //manual set the height of dis keystone
    int height_ratio = keystone_height_ratio_cal(top_w, bottom_w);
    if (height_ratio > 0){
        vhance.info.height = keystone_dis_height_get(MAX_KEYSTONE_HEIGHT);
        vhance.info.offset = (MAX_KEYSTONE_HEIGHT-vhance.info.height)/2;
    }

  #endif

    int set_dis_first = 1;
    if (top_w_bak != -1){
        if (top_w > top_w_bak || bottom_w > bottom_w_bak)
            set_dis_first = 0;
        else
            set_dis_first = 1;
    }

    if (set_dis_first){
        ioctl(m_fd_dis , DIS_SET_KEYSTONE_PARAM , &vhance);
        usleep(60*1000);
        keystone_fb_viewport_scale();    
    } else {
        //Our UI is full screen, when enlarge keystone, we should enlarge fb keystone first
        // to mask the video edge, because video keytone is also enlarging.
        
        //DE keystone do not take effect, only calcute the keystone parameters for
        //fb/OSD, fb set the ketstone first, then DE keysonte take effcet.
        vhance.info.enable = 0;
        ioctl(m_fd_dis , DIS_SET_KEYSTONE_PARAM , &vhance);
        keystone_fb_viewport_scale();   
        lv_refr_now(lv_disp_get_default()); 

        //DE set keystone, take effect at once.
        vhance.info.enable = 1;
        ioctl(m_fd_dis , DIS_SET_KEYSTONE_PARAM , &vhance);

    }
    top_w_bak = top_w;
    bottom_w_bak = bottom_w;
#else
    ioctl(m_fd_dis , DIS_SET_KEYSTONE_PARAM , &vhance);
#endif    


    projector_set_some_sys_param(P_KEYSTONE_TOP, top_w);
    projector_set_some_sys_param(P_KEYSTONE_BOTTOM, bottom_w);
    //projector_sys_param_save();
    printf("%s(), top width:  %d, bottom width: %d\n", __func__, 
        (int)vhance.info.width_up, (int)vhance.info.width_down);
}

static int keystone_set(int dir, uint16_t step)
{
    width_top = projector_get_some_sys_param(P_KEYSTONE_TOP);
    width_bottom = projector_get_some_sys_param(P_KEYSTONE_BOTTOM);
    max_width = width_top > width_bottom ? width_top : width_bottom;

    if(dir == KEYSTONE_TOP)
    {
        if(width_bottom  < max_width)
        {
            width_bottom  += step;
            width_bottom = width_bottom>max_width?max_width:width_bottom;
            width_top = max_width;
        }
        else
        {
            width_top -= step;  
            if(width_top < KEYSTONE_MIN_WIDTH)
                width_top  = KEYSTONE_MIN_WIDTH;
            width_bottom = max_width;
        }
    }
    else if(dir == KEYSTONE_BOTTOM)
    {
        if(width_top  < max_width)
        {
            width_top  += step;
            width_top = width_top>max_width?max_width:width_top;
            width_bottom = max_width;
        }
        else
        {
            width_bottom -= step;                  
            if(width_bottom < KEYSTONE_MIN_WIDTH)
                width_bottom = KEYSTONE_MIN_WIDTH;
            width_top = max_width;
        }
    }

    set_keystone(width_top, width_bottom);

	return 0;
}

static int sel_id = 0;

extern void keystone_4p_window_create(lv_obj_t *parent);

static lv_obj_t *g_angle_label_yaw = NULL;
static lv_obj_t *g_angle_label_pitch = NULL;
static lv_obj_t *g_angle_label_roll = NULL;

static void format_angle_to_string(int angle_x100, char *buffer, size_t size)
{
    int integer_part = angle_x100 / 100;
    int decimal_part = angle_x100 % 100;
    
    if (decimal_part < 0) {
        decimal_part = -decimal_part;
    }
    
    decimal_part = decimal_part / 10;
    
    if (angle_x100 < 0 && integer_part == 0) {
        snprintf(buffer, size, "-0.%01d", decimal_part);
    } else {
        snprintf(buffer, size, "%d.%01d", integer_part, decimal_part);
    }
}

static void update_angle_display(void)
{
    int yaw_x100, pitch_x100, roll_x100;
    char angle_str[16];
    
    if (keystone_4p_get_angle(&yaw_x100, &pitch_x100, &roll_x100) == 0) {
        if (g_angle_label_yaw) {
            format_angle_to_string(yaw_x100, angle_str, sizeof(angle_str));
            lv_label_set_text(g_angle_label_yaw, angle_str);
        }
        if (g_angle_label_pitch) {
            format_angle_to_string(pitch_x100, angle_str, sizeof(angle_str));
            lv_label_set_text(g_angle_label_pitch, angle_str);
        }
        if (g_angle_label_roll) {
            format_angle_to_string(roll_x100, angle_str, sizeof(angle_str));
            lv_label_set_text(g_angle_label_roll, angle_str);
        }
    }
}

static void create_angle_adjust_button(lv_obj_t *parent, int index, int str_id, lv_obj_t **angle_label_ptr)
{
    lv_obj_t *btn = lv_list_add_text(parent, " ");
    if (!btn) return;
    
    lv_obj_set_style_text_align(btn, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_size(btn, LV_PCT(100), LV_PCT(KEYSTONE_ADJUST_BAR_LEN));
    lv_obj_set_style_pad_ver(btn, 5, 0);
    lv_obj_set_style_pad_top(btn, 0, 0);
    lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_FULL, LV_STATE_CHECKED);
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_border_color(btn, lv_color_white(), 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_0, 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_100, LV_STATE_CHECKED);
    
    lv_obj_set_style_bg_opa(btn, LV_OPA_0, 0);  //transparent
    lv_obj_set_style_bg_opa(btn, LV_OPA_100, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(btn, lv_palette_main(LV_PALETTE_BLUE), LV_STATE_CHECKED);
    
    lv_obj_set_style_text_color(btn, lv_color_white(), 0);
    lv_obj_set_style_text_color(btn, lv_color_black(), LV_STATE_CHECKED);
    
    lv_obj_t *title_label = lv_obj_get_child(btn, 0);
    if (title_label && lv_obj_check_type(title_label, &lv_label_class)) {
        set_label_text2(title_label, str_id, FONT_NORMAL);
        lv_obj_align(title_label, LV_ALIGN_LEFT_MID, LV_PCT(1), 0);
    } else {
        title_label = lv_label_create(btn);
        set_label_text2(title_label, str_id, FONT_NORMAL);
        lv_obj_align(title_label, LV_ALIGN_LEFT_MID, LV_PCT(1), 0);
    }
    
    lv_obj_t *img_left = lv_img_create(btn);
    lv_img_set_src(img_left, &img_idb_left_arrow);
    lv_obj_set_style_bg_opa(img_left, LV_OPA_0, 0);
    lv_obj_align(img_left, LV_ALIGN_LEFT_MID, LV_PCT(40), 0);
    
    lv_obj_t *label_reset = lv_label_create(btn);
    lv_obj_set_size(label_reset, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(label_reset, LV_OPA_0, 0);
    set_label_text2(label_reset, STR_KEYSTONE_OK_RESET, FONT_NORMAL);
    lv_obj_align(label_reset, LV_ALIGN_LEFT_MID, LV_PCT(52), 0);
    
    lv_obj_t *img_right = lv_img_create(btn);
    lv_img_set_src(img_right, &img_idb_right_arrow);
    lv_obj_set_style_bg_opa(img_right, LV_OPA_0, 0);
    lv_obj_align(img_right, LV_ALIGN_LEFT_MID, LV_PCT(75), 0);
    
    lv_obj_t *img_angle = lv_img_create(btn);
    lv_img_set_src(img_angle, &img_idb_keystone_angle);
    lv_obj_set_style_bg_opa(img_angle, LV_OPA_0, 0);
    lv_obj_align(img_angle, LV_ALIGN_LEFT_MID, LV_PCT(82), 0);
    
    *angle_label_ptr = lv_label_create(btn);
    lv_obj_set_size(*angle_label_ptr, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(*angle_label_ptr, LV_OPA_0, 0);
    lv_label_set_text(*angle_label_ptr, "0");
    lv_obj_set_style_text_font(*angle_label_ptr, osd_font_get(FONT_NORMAL), 0);
    lv_obj_align(*angle_label_ptr, LV_ALIGN_LEFT_MID, LV_PCT(88), 0);
}

static void event_handle(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t * target = lv_event_get_target(e);
    chip_id_e chip_id = api_get_chip_id();
    
    //lv_obj_t *btn = lv_event_get_user_data(e);
    if(code == LV_EVENT_PRESSED) {
        if (chip_id == CHIP_ID_HC17XX) {
            if(sel_id == 0) {
                lv_obj_t *parent = slave_scr_obj;
                if (!parent) {
                    parent = setup_slave_root;
                }
                if (!parent) {
                    printf("[Keystone] Error: Both slave_scr_obj and setup_slave_root are NULL\n");
                    return;
                }
                lv_obj_add_flag(setup_root, LV_OBJ_FLAG_HIDDEN);
                keystone_4p_window_create(parent);
            }
        } else {
            if(sel_id == 0) //up
            {
                keystone_set(KEYSTONE_TOP, KEYSTONE_STEP);
            }
            else if(sel_id==1){// reset keystone
                set_keystone(max_width, max_width);
                width_top = width_bottom = max_width;
            }
            else if(sel_id==2)
            {
                keystone_set(KEYSTONE_BOTTOM, KEYSTONE_STEP);
            }
        }
		lv_group_focus_obj(lv_group_get_focused(lv_group_get_default()));
    }
    else if(code == LV_EVENT_KEY){
        if(timer_setting)
            lv_timer_pause(timer_setting);
        uint32_t key = lv_indev_get_key(lv_indev_get_act());
        if(key == LV_KEY_HOME){
            turn_to_main_scr();
            return;
        }else if(key == LV_KEY_ESC){
            turn_to_main_scr();
            return;
        }

        if(timer_setting){
            lv_timer_reset(timer_setting);
            lv_timer_resume(timer_setting);
        }
        
        if (chip_id == CHIP_ID_HC17XX && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT)) {
            keystone_angle_dir_e dir = (key == LV_KEY_LEFT) ? KEYSTONE_ANGLE_DIR_DOWN : KEYSTONE_ANGLE_DIR_UP;
            
            if(sel_id == 1) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_YAW, dir);
                update_angle_display();
            } else if(sel_id == 2) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_PITCH, dir);
                update_angle_display();
            } else if(sel_id == 3) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_ROLL, dir);
                update_angle_display();
            }
            return;
        }
        
        if (chip_id == CHIP_ID_HC17XX && key == LV_KEY_ENTER) {
            if(sel_id == 1) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_YAW, KEYSTONE_ANGLE_DIR_RESET);
                update_angle_display();
            } else if(sel_id == 2) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_PITCH, KEYSTONE_ANGLE_DIR_RESET);
                update_angle_display();
            } else if(sel_id == 3) {
                keystone_4p_adjust_angle(KEYSTONE_ANGLE_ROLL, KEYSTONE_ANGLE_DIR_RESET);
                update_angle_display();
            }
        }
        
        if(key == LV_KEY_UP || key == LV_KEY_LEFT){
            lv_obj_t *old_btn = lv_obj_get_child(target, sel_id);
            if (old_btn) {
                lv_obj_clear_state(old_btn, LV_STATE_CHECKED);
            }
            sel_id -= 1;
            if(sel_id<0){
                lv_group_focus_obj(tab_btns);
                return;
            }
            lv_obj_t *new_btn = lv_obj_get_child(target, sel_id);
            if (new_btn) {
                lv_obj_add_state(new_btn, LV_STATE_CHECKED);
            }
        }else if(key == LV_KEY_DOWN || key == LV_KEY_RIGHT){
            lv_obj_t *old_btn = lv_obj_get_child(target, sel_id);
            if (old_btn) {
                lv_obj_clear_state(old_btn, LV_STATE_CHECKED);
            }
            sel_id += 1;
            if(sel_id>=lv_obj_get_child_cnt(target)){
                lv_group_focus_next(lv_group_get_default());
                return;
            }
            lv_obj_t *new_btn = lv_obj_get_child(target, sel_id);
            if (new_btn) {
                lv_obj_add_state(new_btn, LV_STATE_CHECKED);
            }
        }
    }else if(code == LV_EVENT_FOCUSED){
         if(act_key_code == KEY_UP){
            sel_id = lv_obj_get_child_cnt(target)-1;
        }else if(act_key_code == KEY_DOWN){
            sel_id = 0;
        }
        if(sel_id>-1) {
            lv_obj_t *btn = lv_obj_get_child(target, sel_id);
            if (btn) {
                lv_obj_add_state(btn, LV_STATE_CHECKED);
            }
        }
        update_angle_display();
    }else if(code == LV_EVENT_DEFOCUSED){
        if(sel_id<lv_obj_get_child_cnt(target)) {
            lv_obj_t *btn = lv_obj_get_child(target, sel_id);
            if (btn) {
                lv_obj_clear_state(btn, LV_STATE_CHECKED);
            }
        }
        sel_id = 0;
    }
}

void keystone_adjust(void)
{   
    //tv system is changed, it may adjust the
    //keystone parametes
    if (api_get_chip_id() == CHIP_ID_HC17XX) {
        keystone_4p_restore_on_boot();
        return;
    }

    struct dis_screen_info dis_info;
    struct dis_keystone_param vhance;
    memset(&vhance, 0, sizeof(vhance));
    uint16_t keystone_top;
    uint16_t keystone_bottom;
    int fd_dis = -1;

    if (0 == max_width)
        return;

    dis_info.distype = DIS_TYPE_HD;
    if (m_fd_dis < 0){
        fd_dis = open("/dev/dis" , O_RDWR);
        if(fd_dis < 0) {
            return ;
        }
        ioctl(fd_dis, DIS_GET_SCREEN_INFO, &dis_info);
    } else {
        ioctl(m_fd_dis, DIS_GET_SCREEN_INFO, &dis_info);
        close(fd_dis);
    }

    keystone_top = projector_get_some_sys_param(P_KEYSTONE_TOP);
    keystone_bottom = projector_get_some_sys_param(P_KEYSTONE_BOTTOM);
    if (keystone_top == dis_info.area.w || keystone_bottom == dis_info.area.w)
    {
        //Not change screen parameter and Not set keystone. do not need set keystone
        printf("%s(), line:%d. same keystone width:%d, not need set!\n", 
            __func__, __LINE__, dis_info.area.w);
        return;
    }

    if (keystone_top != dis_info.area.w)
        keystone_top = keystone_top*dis_info.area.w/max_width;

    if (keystone_bottom != dis_info.area.w)
        keystone_bottom = keystone_bottom*dis_info.area.w/max_width;

    max_width = dis_info.area.w;
    set_keystone(keystone_top, keystone_bottom);
}

void keystone_screen_init(lv_obj_t *parent)
{
    chip_id_e chip_id = api_get_chip_id();
    lv_obj_t *label;
    
#ifdef PROJECTOR_VMOTOR_SUPPORT
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_set_size(obj, LV_PCT(85), LV_PCT(40));
    lv_obj_set_style_pad_left(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_0, 0);

    label = lv_label_create(obj);
    lv_obj_set_size(label, LV_PCT(KEYSTONE_LEFT_WIDTH_PCT), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(label, 0, 0);
    set_label_text2(label,  STR_KEYSTONE, FONT_NORMAL);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);

    keystone_list = create_list_obj1(obj, 77, 100);
#else
    keystone_list = create_list_obj1(parent, 100, 100);
#endif

    if (chip_id == CHIP_ID_HC17XX) {
        lv_obj_t *obj_ks_manual = create_list_sub_text_obj4(keystone_list, 100, KEYSTONE_ADJUST_BAR_LEN, STR_KEYSTONE_4P_MANUAL);
        lv_obj_set_style_text_color(obj_ks_manual, lv_color_white(), 0);
        lv_obj_set_style_text_font(lv_obj_get_child(keystone_list, 0), &KEYSTONE_FONT, 0);
        
    #ifdef KEYSTONE_4P_ANGLE_ENABLE
	    create_angle_adjust_button(keystone_list, 1, STR_KEYSTONE_YAW, &g_angle_label_yaw);

        create_angle_adjust_button(keystone_list, 2, STR_KEYSTONE_PITCH, &g_angle_label_pitch);

        create_angle_adjust_button(keystone_list, 3, STR_KEYSTONE_ROLL, &g_angle_label_roll);
    #endif
        
        //update_angle_display();
    } else {
        // HC15/16
        
        // Button 0: ио "+"
        create_list_sub_text_obj3(keystone_list,100, KEYSTONE_ADJUST_BAR_LEN, "+");
        lv_obj_set_style_text_font(lv_obj_get_child(keystone_list, 0), &KEYSTONE_FONT,0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 0));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, "<");
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 0));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, ">");
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);

        // Button 1: reset
        create_list_sub_text_obj4(keystone_list, 100,  KEYSTONE_ADJUST_BAR_LEN, STR_RESET);
        lv_obj_set_style_text_font(lv_obj_get_child(keystone_list, 1), &KEYSTONE_FONT,0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 1));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, "<");
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 1));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, ">");
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);

        // Button 2:"-"
        create_list_sub_text_obj3(keystone_list,100,KEYSTONE_ADJUST_BAR_LEN , "-");
        lv_obj_set_style_text_font(lv_obj_get_child(keystone_list, 2), &KEYSTONE_FONT,0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 2));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, "<");
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);
        label = lv_label_create(lv_obj_get_child(keystone_list, 2));
        lv_obj_set_size(label, LV_PCT(15), LV_PCT(100));
        lv_obj_set_style_bg_opa(label, LV_OPA_0, 0);
        lv_label_set_text(label, ">");
        lv_obj_set_style_text_font(label, &KEYSTONE_FONT,0);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(keystone_list, 2), &KEYSTONE_FONT,0);
    }
    
    lv_obj_add_event_cb(keystone_list, event_handle, LV_EVENT_ALL, NULL);
    
    if (chip_id != CHIP_ID_HC17XX) {
        keystone_init();
    }
}

void change_keystone(void){
#ifdef KEYSTONE_SUPPORT
     tabv_act_id = TAB_KEYSTONE;
#endif
    change_screen(SCREEN_SETUP);
}

#endif
