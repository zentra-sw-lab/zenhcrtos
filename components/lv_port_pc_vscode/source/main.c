
/**
 * @file main
 *
 */

/*********************
 *      INCLUDES
 *********************/
#define _DEFAULT_SOURCE /* needed for usleep() */
#include <stdlib.h>
#include <unistd.h>
#define SDL_MAIN_HANDLED /*To fix SDL's "undefined reference to WinMain" issue*/
#include <SDL2/SDL.h>
#include "lvgl/lvgl.h"
#include "lvgl/examples/lv_examples.h"
#include "lvgl/demos/lv_demos.h"
#include "lv_drivers/sdl/sdl.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include "ui.h"
#include "actions_common.h"
#define LV_USE_FOUCS_TRACKER 1
/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/
static void hal_init(void);

/**********************
 *  STATIC VARIABLES
 **********************/

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *      VARIABLES
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/* Wrapper function to ensure proper execution order:
 * 1. eez_flow_tick() - process flow system
 * 2. action_process_pending_screen_change() - execute pending screen changes
 * 3. tick_screen() - tick current screen (needs to run after screen change)
 *
 * This wrapper ensures screen changes happen at the right time.
 * The key is that action_process_pending_screen_change() must be called
 * AFTER eez_flow_tick() but BEFORE tick_screen().
 */
static void ui_tick_wrapper(void)
{
  extern void eez_flow_tick(void);
  extern void tick_screen(int screen_index);
  extern int16_t g_currentScreen;

  /* Step 1: Process flow system */
  eez_flow_tick();

  /* Step 2: Process pending screen changes (must be after eez_flow_tick, before tick_screen) */
  action_process_pending_screen_change();

  /* Step 3: Tick current screen (needs to run after screen change) */
  tick_screen(g_currentScreen);
}

unsigned int ui_tick_count;
void *ui_thread(void *arg)
{
   /*Initialize LVGL*/
  lv_init();

  /*Initialize the HAL (display, input devices, tick) for LVGL*/
  hal_init();
  ui_init();
  while(1) {
    /* Periodically call the lv_task handler.
     * It could be done in a timer interrupt or an OS task too.*/
    ui_tick_wrapper();
    lv_timer_handler();
    ui_tick_count++;
    usleep(5 * 1000);
    //  lv_example_switch_1();
//  lv_example_calendar_1();
//  lv_example_btnmatrix_2();
//  lv_example_checkbox_1();
//  lv_example_colorwheel_1();
//  lv_example_chart_6();
//  lv_example_table_2();
//  lv_example_scroll_2();
//  lv_example_textarea_1();
//  lv_example_msgbox_1();
//  lv_example_dropdown_2();
//  lv_example_btn_1();
//  lv_example_scroll_1();
//  lv_example_tabview_1();
//  lv_example_tabview_1();
//  lv_example_flex_3();
//  lv_example_label_1();

    // lv_demo_widgets();

  // while(1) {
  //     /* Periodically call the lv_task handler.
  //      * It could be done in a timer interrupt or an OS task too.*/
  //     ui_tick();
  //     lv_timer_handler();
  //     usleep(5 * 1000);
  // }
  }
}

#include <pthread.h>
extern int SAMGR_BootstrapInit(void);

int main(int argc, char **argv)
{
  (void)argc; /*Unused*/
  (void)argv; /*Unused*/

#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

  int ui_pid = pthread_create(NULL, NULL, ui_thread, NULL);
  pthread_detach(ui_pid);

#ifdef USE_LOCAL_SAMGR
  SAMGR_BootstrapInit();
#endif
#ifdef USE_CONSOLE
  #include <kernel/lib/console.h>
  console_init();
  console_start();
#endif
  while (1) {
    sleep(1);
  }

  return 0;
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/**
 * Initialize the Hardware Abstraction Layer (HAL) for the LVGL graphics
 * library
 */
#include <stdio.h>
static lv_indev_t *kb_indev;
static lv_indev_t * enc_indev;
static lv_indev_t *mouse_indev;
static void hal_init(void)
{
  /* Use the 'monitor' driver which creates window on PC's monitor to simulate a display*/
  sdl_init();

  /*Create a display buffer*/
  static lv_disp_draw_buf_t disp_buf1;
  static lv_color_t buf1_1[SDL_HOR_RES * 100];
  lv_disp_draw_buf_init(&disp_buf1, buf1_1, NULL, SDL_HOR_RES * 100);

  /*Create a display*/
  static lv_disp_drv_t disp_drv;
  lv_disp_drv_init(&disp_drv); /*Basic initialization*/
  disp_drv.draw_buf = &disp_buf1;
  disp_drv.flush_cb = sdl_display_flush;
  disp_drv.hor_res = SDL_HOR_RES;
  disp_drv.ver_res = SDL_VER_RES;

  lv_disp_t * disp = lv_disp_drv_register(&disp_drv);

  lv_theme_t * th = lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED), LV_THEME_DEFAULT_DARK, LV_FONT_DEFAULT);
  lv_disp_set_theme(disp, th);

  lv_disp_set_bg_color(NULL, lv_color_black());

  lv_group_t * g = lv_group_create();
  lv_group_set_default(g);

  /* Add the mouse as input device
   * Use the 'mouse' driver which reads the PC's mouse*/
  static lv_indev_drv_t indev_drv_1;
  lv_indev_drv_init(&indev_drv_1); /*Basic initialization*/
  indev_drv_1.type = LV_INDEV_TYPE_POINTER;

  /*This function will be called periodically (by the library) to get the mouse position and state*/
  indev_drv_1.read_cb = sdl_mouse_read;
  mouse_indev = lv_indev_drv_register(&indev_drv_1);
  /*Set a cursor for the mouse*/
  // LV_IMG_DECLARE(mouse_cursor_icon); /*Declare the image file.*/
  // lv_obj_t * cursor_obj = lv_img_create(lv_scr_act()); /*Create an image object for the cursor */
  // lv_img_set_src(cursor_obj, &mouse_cursor_icon);           /*Set the image source*/
  // lv_indev_set_cursor(mouse_indev, cursor_obj);             /*Connect the image  object to the driver*/

  static lv_indev_drv_t indev_drv_2;
  lv_indev_drv_init(&indev_drv_2); /*Basic initialization*/
  indev_drv_2.type = LV_INDEV_TYPE_KEYPAD;
  indev_drv_2.read_cb = sdl_keyboard_read;
  kb_indev = lv_indev_drv_register(&indev_drv_2);
  lv_indev_set_group(kb_indev, g);

  static lv_indev_drv_t indev_drv_3;
  lv_indev_drv_init(&indev_drv_3); /*Basic initialization*/
  indev_drv_3.type = LV_INDEV_TYPE_ENCODER;
  indev_drv_3.read_cb = sdl_mousewheel_read;
  enc_indev = lv_indev_drv_register(&indev_drv_3);
  lv_indev_set_group(enc_indev, g);

#if LV_USE_FOUCS_TRACKER
  #include "utils/focus_tracker.h"
  focus_monitor_init(kb_indev);
#endif
}

void ui_input_keypad_set_group(lv_group_t *group)
{
    lv_indev_set_group(kb_indev, group);
}

void ui_input_enc_set_group(lv_group_t *group)
{
    lv_indev_set_group(enc_indev, group);
}
