//
// Created by Mariotaku on 2021/10/14.
//

#include "sdl_common.h"

#if USE_SDL || USE_SDL_GPU
#include "sdl_common_internal.h"

/*********************
 *      DEFINES
 *********************/

#ifndef KEYBOARD_BUFFER_SIZE
#define KEYBOARD_BUFFER_SIZE SDL_TEXTINPUTEVENT_TEXT_SIZE
#endif

/**********************
 *  STATIC PROTOTYPES
 **********************/


/**********************
 *  STATIC VARIABLES
 **********************/

volatile bool sdl_quit_qry = false;

static bool left_button_down = false;
static int16_t last_x = 0;
static int16_t last_y = 0;

static int16_t wheel_diff = 0;
static lv_indev_state_t wheel_state = LV_INDEV_STATE_RELEASED;

static uint32_t buf[KEYBOARD_BUFFER_SIZE];
static unsigned int buf_rd, buf_wr, buf_count;

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

static void input_queue_push(uint32_t key)
{
    if (buf_count == KEYBOARD_BUFFER_SIZE)
        return;
    buf[buf_wr] = key;
    buf_wr = (buf_wr + 1) % KEYBOARD_BUFFER_SIZE;
    buf_count++;
}

 static uint32_t input_queue_pop(void)
 {
    uint32_t key;
    key = buf[buf_rd];
    buf_rd = (buf_rd + 1) % KEYBOARD_BUFFER_SIZE;
    buf_count--;
    return key;
 }

/**
 * Get the current position and state of the mouse
 * @param indev_drv pointer to the related input device driver
 * @param data store the mouse data here
 */
void sdl_mouse_read(lv_indev_drv_t * indev_drv, lv_indev_data_t * data)
{
    (void) indev_drv;      /*Unused*/

    /*Store the collected data*/
    data->point.x = last_x;
    data->point.y = last_y;
    data->state = left_button_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}


/**
 * Get encoder (i.e. mouse wheel) ticks difference and pressed state
 * @param indev_drv pointer to the related input device driver
 * @param data store the read data here
 */
void sdl_mousewheel_read(lv_indev_drv_t * indev_drv, lv_indev_data_t * data)
{
    (void) indev_drv;      /*Unused*/

    data->state = wheel_state;
    data->enc_diff = wheel_diff;
    wheel_diff = 0;
}

/**
 * Get input from the keyboard.
 * @param indev_drv pointer to the related input device driver
 * @param data store the red data here
 */
void sdl_keyboard_read(lv_indev_drv_t * indev_drv, lv_indev_data_t * data)
{
    (void) indev_drv;      /*Unused*/

    static bool dummy_read = false;
    const size_t len = buf_count;

    /*Send a release manually*/
    if (dummy_read) {
        dummy_read = false;
        data->state = LV_INDEV_STATE_RELEASED;
        data->continue_reading = len > 0;
    }
    /*Send the pressed character*/
    else if (len > 0) {
        dummy_read = true;
        data->state = LV_INDEV_STATE_PRESSED;
        data->key = input_queue_pop();
        data->continue_reading = true;
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

int quit_filter(void * userdata, SDL_Event * event)
{
    (void)userdata;

    if(event->type == SDL_QUIT) {
        sdl_quit_qry = true;
    }

    return 1;
}

void mouse_handler(SDL_Event * event)
{
    switch(event->type) {
        case SDL_MOUSEBUTTONUP:
            if(event->button.button == SDL_BUTTON_LEFT)
                left_button_down = false;
            break;
        case SDL_MOUSEBUTTONDOWN:
            if(event->button.button == SDL_BUTTON_LEFT) {
                left_button_down = true;
                last_x = event->motion.x / SDL_ZOOM;
                last_y = event->motion.y / SDL_ZOOM;
            }
            break;
        case SDL_MOUSEMOTION:
            last_x = event->motion.x / SDL_ZOOM;
            last_y = event->motion.y / SDL_ZOOM;
            break;

        case SDL_FINGERUP:
            left_button_down = false;
            last_x = LV_HOR_RES * event->tfinger.x / SDL_ZOOM;
            last_y = LV_VER_RES * event->tfinger.y / SDL_ZOOM;
            break;
        case SDL_FINGERDOWN:
            left_button_down = true;
            last_x = LV_HOR_RES * event->tfinger.x / SDL_ZOOM;
            last_y = LV_VER_RES * event->tfinger.y / SDL_ZOOM;
            break;
        case SDL_FINGERMOTION:
            last_x = LV_HOR_RES * event->tfinger.x / SDL_ZOOM;
            last_y = LV_VER_RES * event->tfinger.y / SDL_ZOOM;
            break;
    }

}


/**
 * It is called periodically from the SDL thread to check mouse wheel state
 * @param event describes the event
 */
void mousewheel_handler(SDL_Event * event)
{
    switch(event->type) {
        case SDL_MOUSEWHEEL:
            // Scroll down (y = -1) means positive encoder turn,
            // so invert it
#ifdef __EMSCRIPTEN__
            /*Escripten scales it wrong*/
            if(event->wheel.y < 0) wheel_diff++;
            if(event->wheel.y > 0) wheel_diff--;
#else
            wheel_diff = -event->wheel.y;
#endif
            break;
        case SDL_MOUSEBUTTONDOWN:
            if(event->button.button == SDL_BUTTON_MIDDLE) {
                wheel_state = LV_INDEV_STATE_PRESSED;
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if(event->button.button == SDL_BUTTON_MIDDLE) {
                wheel_state = LV_INDEV_STATE_RELEASED;
            }
            break;
        default:
            break;
    }
}


/**
 * Called periodically from the SDL thread, store text input or control characters in the buffer.
 * @param event describes the event
 */
void keyboard_handler(SDL_Event * event)
{
    /* We only care about SDL_KEYDOWN and SDL_TEXTINPUT events */
    switch(event->type) {
        case SDL_KEYDOWN:                       /*Button press*/
        {
            const uint32_t ctrl_key = keycode_to_ctrl_key(event->key.keysym.sym);
            input_queue_push(ctrl_key);
            break;
        }
        case SDL_TEXTINPUT:                     /*Text input*/
        {
            const size_t len = buf_count + strlen(event->text.text);
            if (len < KEYBOARD_BUFFER_SIZE - 1) {
                for (int i = 0; i < strlen(event->text.text); i++)
                    input_queue_push(event->text.text[i]);
            }
        }
            break;
        default:
            break;

    }
}


/**
 * Convert a SDL key code to it's LV_KEY_* counterpart or return '\0' if it's not a control character.
 * @param sdl_key the key code
 * @return LV_KEY_* control character or '\0'
 */
uint32_t keycode_to_ctrl_key(SDL_Keycode sdl_key)
{
    /*Remap some key to LV_KEY_... to manage groups*/
    
    SDL_Keymod mode = SDL_GetModState();
    
    switch(sdl_key) {
        case SDLK_RIGHT:
        case SDLK_KP_PLUS:
            return LV_KEY_RIGHT;

        case SDLK_LEFT:
        case SDLK_KP_MINUS:
            return LV_KEY_LEFT;

        case SDLK_UP:
            return LV_KEY_UP;

        case SDLK_DOWN:
            return LV_KEY_DOWN;

        case SDLK_ESCAPE:
            return LV_KEY_ESC;

        case SDLK_BACKSPACE:
            return LV_KEY_BACKSPACE;

        case SDLK_DELETE:
            return LV_KEY_DEL;

        case SDLK_KP_ENTER:
        case '\r':
            return LV_KEY_ENTER;

        case SDLK_TAB:
            return (mode & KMOD_SHIFT)? LV_KEY_PREV: LV_KEY_NEXT;
            
        case SDLK_PAGEDOWN:
            return HVK_P_DOWN;

        case SDLK_PAGEUP:
            return HVK_P_UP;

        case SDLK_BACKQUOTE:                // `(~) ==> HVK_EXIT_ALL
            return HVK_EXIT_ALL;

        case SDLK_MUTE:                     // Mute ==> HVK_MUTE
            return HVK_MUTE;
            
        case SDLK_LALT:                     // left ALT ==> HVK_MUTE
            return HVK_MENU;

        case SDLK_u:                           // U ==> HVK_STATUS
            return HVK_STATUS;

        case SDLK_v:                           // V ==> HVK_TVRADIO
            return HVK_TVRADIO;

        case SDLK_o:                           // O ==> POWER
            return HVK_POWER;

        case SDLK_a:                           // A ==> AUDIO
            return HVK_AUDIO;

        case SDLK_k:                           // K ==> HVK_C_UP
            return HVK_C_UP;

        case SDLK_j:                           // J ==> HVK_C_DOWN
            return HVK_C_DOWN;

        case SDLK_VOLUMEUP:                 // VOLUME+ ==> HVK_V_UP
            return HVK_V_UP;

        case SDLK_VOLUMEDOWN:               // VOLUME- ==> HVK_V_DOWN
            return HVK_V_DOWN;

        case SDLK_LEFTBRACKET:              // [ ==> HVK_P_UP
            return HVK_P_UP;

        case SDLK_RIGHTBRACKET:             // ] ==> HVK_P_DOWN
            return HVK_P_DOWN;

        case SDLK_KP_0:                     // numpad0 ==> HVK_COLOR0
            return HVK_COLOR0;

        case SDLK_KP_1:                     // numpad1 ==> HVK_COLOR1
            return HVK_COLOR1;

        case SDLK_KP_2:                     // numpad2 ==> HVK_COLOR2
            return HVK_COLOR2;

        case SDLK_KP_3:                     // numpad23 ==> HVK_COLOR3
            return HVK_COLOR3;

        case SDLK_KP_4:                     // numpad24 ==> HVK_COLOR4
            return HVK_COLOR4;

        case SDLK_KP_5:                     // numpad5 ==> HVK_SUB
            return HVK_SUB;

        case SDLK_KP_6:                     // numpad6 ==> HVK_FAV
            return HVK_FAV;

        case SDLK_KP_7:                     // numpad7 ==> HVK_CONTRAST
            return HVK_CONTRAST;
            
        case SDLK_KP_8:                     // numpad8 ==> HVK_SLEEP
            return HVK_SLEEP;

        case SDLK_KP_9:                     // numpad9 ==> HVK_RF
            return HVK_RF;

        case SDLK_p:                           // P ==> HVK_PLAY
            return HVK_PLAY;

        case SDLK_s:                           // S ==> HVK_STOP
            return HVK_STOP;

        case SDLK_QUOTEDBL:                 // '(") ==> HVK_FF
            return HVK_FF;

        case SDLK_SEMICOLON:                // ;(:) ==> HVK_FB
            return HVK_FB;

        case SDLK_EQUALS:                   // +(=) ==> HVK_SF
            return HVK_SF;

        case SDLK_MINUS:                    // -(_) ==> HVK_SB
            return HVK_SB;

        case SDLK_COMMA:                    // ,(<) ==> HVK_PPREV
            return HVK_PPREV;

        case SDLK_PERIOD:                   // .(>) ==> HVK_PNEXT
            return HVK_PNEXT;

        case SDLK_t:                           // T ==> HVK_TIMESHIFT
            return HVK_TIMESHIFT;

        case SDLK_r:                           // R ==> HVK_RED
            return HVK_RED;

        case SDLK_g:                           // G ==> HVK_GREEN
            return HVK_GREEN;

        case SDLK_y:                           // Y ==> HVK_YELLOW
            return HVK_YELLOW;

        case SDLK_b:                           // B ==> HVK_BLUE
            return HVK_BLUE;

        case SDLK_i:                           // I ==> HVK_INFO
            return HVK_INFO;
            
        case SDLK_e:                           // E ==> HVK_EDIT
            return HVK_EDIT;

        case SDLK_x:                           // X ==> HVK_TEXT
            return HVK_TEXT;

        case SDLK_f:                           // F ==> HVK_FIND
            return HVK_FIND;

        case SDLK_c:                           // C ==> HVK_RECALL
            return HVK_RECALL;

        case SDLK_F1:                       // F1 ==> HVK_RECORD
            return HVK_RECORD;

        case SDLK_F2:                       // F2 ==> HVK_EPG
            return HVK_EPG;

        case SDLK_F3:                       // F3 ==> HVK_LIST
            return HVK_LIST;

        case SDLK_F5:                       // F5 ==> HVK_SWITCH
            return HVK_SWITCH;

        case SDLK_F6:                       // F6 ==> HVK_PAL_NTSC
            return HVK_PAL_NTSC;
            
        case SDLK_F7:                       // F7 ==> HVK_PREVIEW
            return HVK_PREVIEW;

        case SDLK_F8:                       // F8 ==> HVK_RESCAN
            return HVK_RESCAN;

        case SDLK_z:                           // Z ==> HVK_ZOOM
            return HVK_ZOOM;

        case SDLK_m:                           // M ==> HVK_MP
            return HVK_MP;

        case SDLK_l:                           // L ==> HVK_LAST
            return HVK_LAST;

        case SDLK_h:                           // H ==> HVK_ROTATE
            return HVK_ROTATE;

        case SDLK_n:                           // N ==> HVK_NULL
            return HVK_NULL;

        case '0':                           // digit0 ==> HVK_NUM_0
            return HVK_NUM_0;

        case '1':                           // digit1 ==> HVK_NUM_1
            return HVK_NUM_1;

        case '2':                           // digit2 ==> HVK_NUM_2
            return HVK_NUM_2;

        case '3':                           // digit3 ==> HVK_NUM_3
            return HVK_NUM_3;

        case '4':                           // digit4 ==> HVK_NUM_4
            return HVK_NUM_4;

        case '5':                           // digit5 ==> HVK_NUM_5
            return HVK_NUM_5;

        case '6':                           // digit6 ==> HVK_NUM_6
            return HVK_NUM_6;

        case '7':                           // digit7 ==> HVK_NUM_7
            return HVK_NUM_7;

        case '8':                           // digit8 ==> HVK_NUM_8
            return HVK_NUM_8;

        case '9':                           // digit9 ==> HVK_NUM_9
            return HVK_NUM_9;

    break;
        default:
            return '\0';
    }
}

void ui_user_event_write(uint32_t key)
{
        input_queue_push(key);
}

#endif  /* USE_SDL || USD_SDL_GPU */
