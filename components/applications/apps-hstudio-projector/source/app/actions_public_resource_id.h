#define PUBLIC_TIMER_SETTING_MENU_EXIT "menu_exit"
#define PUBLIC_TIMER_AUTO_SLEEP "auto_sleep"
#define PUBLIC_TIMER_IPTV_VIDEO_EXIT "iptv_video_exit"

#define SCREEN_ID_IDD_MAX (0x0fffUL)                        // The first 4 bits are used for flags

#define TIMER_DOMAIN (SCREEN_ID_IDD_MAX - 1)

#define ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT   ACTION_USER_EVENT(TIMER_DOMAIN, 0)
#define ACTION_TIMER_USER_EVENT_AUTO_SLEEP          ACTION_USER_EVENT(TIMER_DOMAIN, 1)