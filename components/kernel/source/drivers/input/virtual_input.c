/*
 * virtual_input.c - HCRTOS virtual input driver
 *
 * 作用: 接收用户空间写入的 input 数据(按键/触摸/joystick/传感器/触摸按键/
 *       传感器按键/鼠标按键/键盘按键/旋转编码等), 解析后注入内核 input 子系统,
 *       由 input core 通过 /dev/input/eventX 广播给用户空间监听者.
 *
 * 设备节点:
 *   /dev/virtual_input  - 用户注入入口(本驱动注册, write-only)
 *   /dev/input/eventX   - input core 注册的两个事件设备:
 *                         virtual_tp  (触摸, tap/swipe 命令)
 *                         virtual_key (按键及其他, keyevent/二进制注入)
 *                         应用按设备名匹配后 poll/read 读取注入的事件
 *
 * 文本命令(对齐 android adb input 命令格式, 键码支持十进制数值或
 * input-event-codes.h 中的 KEY_ / BTN_ 系列名称):
 *   keyevent <键值码> [持续时间(ms)]
 *                              - 模拟按键: 按下 -> 持续 -> 抬起
 *   keyevent --longpress <键值码1> [键值码2] ...
 *                              - 长按/组合按键: 只按下不抬起, 保持按住状态;
 *                                再发普通 "keyevent <键值码>" 可释放该键
 *   tap <x> <y>                - 模拟屏幕点击
 *   swipe <x1> <y1> <x2> <y2> [持续时间(ms)]
 *                              - 模拟滑动; 起止坐标相同 + 长时间即长按
 *   size <width> <height>      - 配置触摸坐标范围(默认 1280x720)
 *
 * 示例:
 *   (1). 模拟按下音量减键(KEY_VOLUMEDOWN)
 *        echo "keyevent 114" > /dev/virtual_input
 *        echo "keyevent KEY_VOLUMEDOWN" > /dev/virtual_input
 *   (2). 模拟长按音量加键(KEY_VOLUMEUP) 2 秒
 *        echo "keyevent 115 2000" > /dev/virtual_input
 *        echo "keyevent KEY_VOLUMEUP 2000" > /dev/virtual_input
 *   (3). 点击屏幕坐标 (500, 1000)
 *        echo "tap 500 1000" > /dev/virtual_input
 *   (4). 从 (300, 1000) 向上滑到 (300, 500), 耗时 300ms
 *        echo "swipe 300 1000 300 500 300" > /dev/virtual_input
 *   (5). 在 (500, 1000) 长按 2 秒(起止坐标相同)
 *        echo "swipe 500 1000 500 1000 2000" > /dev/virtual_input
 *   (6). 按住电源键不松开(长按)
 *        echo "keyevent --longpress 116" > /dev/virtual_input
 *        echo "keyevent --longpress KEY_POWER" > /dev/virtual_input
 *   (7). 组合按键 Ctrl+C 同时按下
 *        echo "keyevent --longpress KEY_LEFTCTRL KEY_C" > /dev/virtual_input
 *        echo "keyevent --longpress 29 46" > /dev/virtual_input
 *   (8). 配置触摸坐标范围为 1920x1080
 *        echo "size 1920 1080" > /dev/virtual_input
 *
 * 二进制格式(应用程序使用, 首字节非字母即按二进制解析):
 *   struct virtual_input_event { uint16_t type; uint16_t code;
 *                                int32_t value; }            12 字节/条
 *   或与 read(/dev/input/eventX) 相同的 struct input_event    16 字节/条
 *   (头部 8 字节时间戳被忽略, 由 input core 重新填写)
 *   触摸类事件(ABS_MT_* / ABS_X / ABS_Y / BTN_TOUCH / BTN_TOOL_*)
 *   注入 virtual_tp 设备, 其余事件注入 virtual_key 设备
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>

#include <kernel/module.h>
#include <kernel/vfs.h>
#include <kernel/drivers/input.h>
#include <hcuapi/input.h>
#include <hcuapi/input-event-codes.h>

#define VINPUT_DEV_PATH		"/dev/virtual_input"
/*
 * 注册两个 input 设备, 对齐平台真实硬件的呈现方式(触摸与按键分离)及
 * hstudio 应用的输入绑定约定:
 *   virtual_tp  - 触摸设备(tap/swipe). 指针输入线程(ui-input-pointer.c)
 *                 按 strstr(name, "tp") 匹配, 平台惯例 gt911_tp/axs_tp/
 *                 ft5x06_tp 等, 故命名必须包含 "tp".
 *   virtual_key - 按键设备(keyevent 及二进制注入的其他事件). keypad 输入
 *                 线程(ui-input-keypad.c) 按 strstr(name, "key") 匹配,
 *                 命名包含 "key" 后注入按键可直达应用(归类为 GPIO 按键).
 * 注入入口 /dev/virtual_input 节点名不变, 驱动内部按命令/事件类型分发.
 */
#define VINPUT_TP_NAME		"virtual_tp"
#define VINPUT_KEY_NAME		"virtual_key"
#define VINPUT_MAX_SLOTS	5
#define VINPUT_DEF_WIDTH	1280
#define VINPUT_DEF_HEIGHT	720
#define VINPUT_TEXT_MAX		512

#define VINPUT_MAX_ARGC		12	/* 命令最大参数个数 */
#define VINPUT_MAX_KEYS		8	/* --longpress 组合键最大个数 */
#define VINPUT_TAP_DELAY_MS	50	/* tap 按下持续时间 */
#define VINPUT_SWIPE_DEF_MS	300	/* swipe 默认持续时间 */
#define VINPUT_SWIPE_STEP_MS	16	/* swipe 插值步进间隔(约 60Hz) */
#define VINPUT_SWIPE_MAX_STEPS	100	/* swipe 最大插值步数, 防止 write 长阻塞 */

/* 用户注入的紧凑事件格式: 12 字节, 不含时间戳 */
struct virtual_input_event {
	uint16_t type;
	uint16_t code;
	int32_t value;
};

struct virtual_input {
	struct input_dev *tp;	/* 触摸事件设备 */
	struct input_dev *key;	/* 按键及其他事件设备 */
	u32 width;
	u32 height;
};

/* 键名查找表: input-event-codes.h 中全部 KEY_ / BTN_ 系列键名(共 606 项) */
static const struct {
	const char *name;
	uint16_t code;
} vinput_keymap[] = {
	{ "KEY_ESC",                       KEY_ESC },
	{ "KEY_1",                         KEY_1 },
	{ "KEY_2",                         KEY_2 },
	{ "KEY_3",                         KEY_3 },
	{ "KEY_4",                         KEY_4 },
	{ "KEY_5",                         KEY_5 },
	{ "KEY_6",                         KEY_6 },
	{ "KEY_7",                         KEY_7 },
	{ "KEY_8",                         KEY_8 },
	{ "KEY_9",                         KEY_9 },
	{ "KEY_0",                         KEY_0 },
	{ "KEY_MINUS",                     KEY_MINUS },
	{ "KEY_EQUAL",                     KEY_EQUAL },
	{ "KEY_BACKSPACE",                 KEY_BACKSPACE },
	{ "KEY_TAB",                       KEY_TAB },
	{ "KEY_Q",                         KEY_Q },
	{ "KEY_W",                         KEY_W },
	{ "KEY_E",                         KEY_E },
	{ "KEY_R",                         KEY_R },
	{ "KEY_T",                         KEY_T },
	{ "KEY_Y",                         KEY_Y },
	{ "KEY_U",                         KEY_U },
	{ "KEY_I",                         KEY_I },
	{ "KEY_O",                         KEY_O },
	{ "KEY_P",                         KEY_P },
	{ "KEY_LEFTBRACE",                 KEY_LEFTBRACE },
	{ "KEY_RIGHTBRACE",                KEY_RIGHTBRACE },
	{ "KEY_ENTER",                     KEY_ENTER },
	{ "KEY_LEFTCTRL",                  KEY_LEFTCTRL },
	{ "KEY_A",                         KEY_A },
	{ "KEY_S",                         KEY_S },
	{ "KEY_D",                         KEY_D },
	{ "KEY_F",                         KEY_F },
	{ "KEY_G",                         KEY_G },
	{ "KEY_H",                         KEY_H },
	{ "KEY_J",                         KEY_J },
	{ "KEY_K",                         KEY_K },
	{ "KEY_L",                         KEY_L },
	{ "KEY_SEMICOLON",                 KEY_SEMICOLON },
	{ "KEY_APOSTROPHE",                KEY_APOSTROPHE },
	{ "KEY_GRAVE",                     KEY_GRAVE },
	{ "KEY_LEFTSHIFT",                 KEY_LEFTSHIFT },
	{ "KEY_BACKSLASH",                 KEY_BACKSLASH },
	{ "KEY_Z",                         KEY_Z },
	{ "KEY_X",                         KEY_X },
	{ "KEY_C",                         KEY_C },
	{ "KEY_V",                         KEY_V },
	{ "KEY_B",                         KEY_B },
	{ "KEY_N",                         KEY_N },
	{ "KEY_M",                         KEY_M },
	{ "KEY_COMMA",                     KEY_COMMA },
	{ "KEY_DOT",                       KEY_DOT },
	{ "KEY_SLASH",                     KEY_SLASH },
	{ "KEY_RIGHTSHIFT",                KEY_RIGHTSHIFT },
	{ "KEY_KPASTERISK",                KEY_KPASTERISK },
	{ "KEY_LEFTALT",                   KEY_LEFTALT },
	{ "KEY_SPACE",                     KEY_SPACE },
	{ "KEY_CAPSLOCK",                  KEY_CAPSLOCK },
	{ "KEY_F1",                        KEY_F1 },
	{ "KEY_F2",                        KEY_F2 },
	{ "KEY_F3",                        KEY_F3 },
	{ "KEY_F4",                        KEY_F4 },
	{ "KEY_F5",                        KEY_F5 },
	{ "KEY_F6",                        KEY_F6 },
	{ "KEY_F7",                        KEY_F7 },
	{ "KEY_F8",                        KEY_F8 },
	{ "KEY_F9",                        KEY_F9 },
	{ "KEY_F10",                       KEY_F10 },
	{ "KEY_NUMLOCK",                   KEY_NUMLOCK },
	{ "KEY_SCROLLLOCK",                KEY_SCROLLLOCK },
	{ "KEY_KP7",                       KEY_KP7 },
	{ "KEY_KP8",                       KEY_KP8 },
	{ "KEY_KP9",                       KEY_KP9 },
	{ "KEY_KPMINUS",                   KEY_KPMINUS },
	{ "KEY_KP4",                       KEY_KP4 },
	{ "KEY_KP5",                       KEY_KP5 },
	{ "KEY_KP6",                       KEY_KP6 },
	{ "KEY_KPPLUS",                    KEY_KPPLUS },
	{ "KEY_KP1",                       KEY_KP1 },
	{ "KEY_KP2",                       KEY_KP2 },
	{ "KEY_KP3",                       KEY_KP3 },
	{ "KEY_KP0",                       KEY_KP0 },
	{ "KEY_KPDOT",                     KEY_KPDOT },
	{ "KEY_ZENKAKUHANKAKU",            KEY_ZENKAKUHANKAKU },
	{ "KEY_102ND",                     KEY_102ND },
	{ "KEY_F11",                       KEY_F11 },
	{ "KEY_F12",                       KEY_F12 },
	{ "KEY_RO",                        KEY_RO },
	{ "KEY_KATAKANA",                  KEY_KATAKANA },
	{ "KEY_HIRAGANA",                  KEY_HIRAGANA },
	{ "KEY_HENKAN",                    KEY_HENKAN },
	{ "KEY_KATAKANAHIRAGANA",          KEY_KATAKANAHIRAGANA },
	{ "KEY_MUHENKAN",                  KEY_MUHENKAN },
	{ "KEY_KPJPCOMMA",                 KEY_KPJPCOMMA },
	{ "KEY_KPENTER",                   KEY_KPENTER },
	{ "KEY_RIGHTCTRL",                 KEY_RIGHTCTRL },
	{ "KEY_KPSLASH",                   KEY_KPSLASH },
	{ "KEY_SYSRQ",                     KEY_SYSRQ },
	{ "KEY_RIGHTALT",                  KEY_RIGHTALT },
	{ "KEY_LINEFEED",                  KEY_LINEFEED },
	{ "KEY_HOME",                      KEY_HOME },
	{ "KEY_UP",                        KEY_UP },
	{ "KEY_PAGEUP",                    KEY_PAGEUP },
	{ "KEY_LEFT",                      KEY_LEFT },
	{ "KEY_RIGHT",                     KEY_RIGHT },
	{ "KEY_END",                       KEY_END },
	{ "KEY_DOWN",                      KEY_DOWN },
	{ "KEY_PAGEDOWN",                  KEY_PAGEDOWN },
	{ "KEY_INSERT",                    KEY_INSERT },
	{ "KEY_DELETE",                    KEY_DELETE },
	{ "KEY_MACRO",                     KEY_MACRO },
	{ "KEY_MUTE",                      KEY_MUTE },
	{ "KEY_VOLUMEDOWN",                KEY_VOLUMEDOWN },
	{ "KEY_VOLUMEUP",                  KEY_VOLUMEUP },
	{ "KEY_POWER",                     KEY_POWER },
	{ "KEY_KPEQUAL",                   KEY_KPEQUAL },
	{ "KEY_KPPLUSMINUS",               KEY_KPPLUSMINUS },
	{ "KEY_PAUSE",                     KEY_PAUSE },
	{ "KEY_SCALE",                     KEY_SCALE },
	{ "KEY_KPCOMMA",                   KEY_KPCOMMA },
	{ "KEY_HANGEUL",                   KEY_HANGEUL },
	{ "KEY_HANGUEL",                   KEY_HANGUEL },
	{ "KEY_HANJA",                     KEY_HANJA },
	{ "KEY_YEN",                       KEY_YEN },
	{ "KEY_LEFTMETA",                  KEY_LEFTMETA },
	{ "KEY_RIGHTMETA",                 KEY_RIGHTMETA },
	{ "KEY_COMPOSE",                   KEY_COMPOSE },
	{ "KEY_STOP",                      KEY_STOP },
	{ "KEY_AGAIN",                     KEY_AGAIN },
	{ "KEY_PROPS",                     KEY_PROPS },
	{ "KEY_UNDO",                      KEY_UNDO },
	{ "KEY_FRONT",                     KEY_FRONT },
	{ "KEY_COPY",                      KEY_COPY },
	{ "KEY_OPEN",                      KEY_OPEN },
	{ "KEY_PASTE",                     KEY_PASTE },
	{ "KEY_FIND",                      KEY_FIND },
	{ "KEY_CUT",                       KEY_CUT },
	{ "KEY_HELP",                      KEY_HELP },
	{ "KEY_MENU",                      KEY_MENU },
	{ "KEY_CALC",                      KEY_CALC },
	{ "KEY_SETUP",                     KEY_SETUP },
	{ "KEY_SLEEP",                     KEY_SLEEP },
	{ "KEY_WAKEUP",                    KEY_WAKEUP },
	{ "KEY_FILE",                      KEY_FILE },
	{ "KEY_SENDFILE",                  KEY_SENDFILE },
	{ "KEY_DELETEFILE",                KEY_DELETEFILE },
	{ "KEY_XFER",                      KEY_XFER },
	{ "KEY_PROG1",                     KEY_PROG1 },
	{ "KEY_PROG2",                     KEY_PROG2 },
	{ "KEY_WWW",                       KEY_WWW },
	{ "KEY_MSDOS",                     KEY_MSDOS },
	{ "KEY_COFFEE",                    KEY_COFFEE },
	{ "KEY_SCREENLOCK",                KEY_SCREENLOCK },
	{ "KEY_ROTATE_DISPLAY",            KEY_ROTATE_DISPLAY },
	{ "KEY_DIRECTION",                 KEY_DIRECTION },
	{ "KEY_CYCLEWINDOWS",              KEY_CYCLEWINDOWS },
	{ "KEY_MAIL",                      KEY_MAIL },
	{ "KEY_BOOKMARKS",                 KEY_BOOKMARKS },
	{ "KEY_COMPUTER",                  KEY_COMPUTER },
	{ "KEY_BACK",                      KEY_BACK },
	{ "KEY_FORWARD",                   KEY_FORWARD },
	{ "KEY_CLOSECD",                   KEY_CLOSECD },
	{ "KEY_EJECTCD",                   KEY_EJECTCD },
	{ "KEY_EJECTCLOSECD",              KEY_EJECTCLOSECD },
	{ "KEY_NEXTSONG",                  KEY_NEXTSONG },
	{ "KEY_PLAYPAUSE",                 KEY_PLAYPAUSE },
	{ "KEY_PREVIOUSSONG",              KEY_PREVIOUSSONG },
	{ "KEY_STOPCD",                    KEY_STOPCD },
	{ "KEY_RECORD",                    KEY_RECORD },
	{ "KEY_REWIND",                    KEY_REWIND },
	{ "KEY_PHONE",                     KEY_PHONE },
	{ "KEY_ISO",                       KEY_ISO },
	{ "KEY_CONFIG",                    KEY_CONFIG },
	{ "KEY_HOMEPAGE",                  KEY_HOMEPAGE },
	{ "KEY_REFRESH",                   KEY_REFRESH },
	{ "KEY_EXIT",                      KEY_EXIT },
	{ "KEY_MOVE",                      KEY_MOVE },
	{ "KEY_EDIT",                      KEY_EDIT },
	{ "KEY_SCROLLUP",                  KEY_SCROLLUP },
	{ "KEY_SCROLLDOWN",                KEY_SCROLLDOWN },
	{ "KEY_KPLEFTPAREN",               KEY_KPLEFTPAREN },
	{ "KEY_KPRIGHTPAREN",              KEY_KPRIGHTPAREN },
	{ "KEY_NEW",                       KEY_NEW },
	{ "KEY_REDO",                      KEY_REDO },
	{ "KEY_F13",                       KEY_F13 },
	{ "KEY_F14",                       KEY_F14 },
	{ "KEY_F15",                       KEY_F15 },
	{ "KEY_F16",                       KEY_F16 },
	{ "KEY_F17",                       KEY_F17 },
	{ "KEY_F18",                       KEY_F18 },
	{ "KEY_F19",                       KEY_F19 },
	{ "KEY_F20",                       KEY_F20 },
	{ "KEY_F21",                       KEY_F21 },
	{ "KEY_F22",                       KEY_F22 },
	{ "KEY_F23",                       KEY_F23 },
	{ "KEY_F24",                       KEY_F24 },
	{ "KEY_PLAYCD",                    KEY_PLAYCD },
	{ "KEY_PAUSECD",                   KEY_PAUSECD },
	{ "KEY_PROG3",                     KEY_PROG3 },
	{ "KEY_PROG4",                     KEY_PROG4 },
	{ "KEY_DASHBOARD",                 KEY_DASHBOARD },
	{ "KEY_SUSPEND",                   KEY_SUSPEND },
	{ "KEY_CLOSE",                     KEY_CLOSE },
	{ "KEY_PLAY",                      KEY_PLAY },
	{ "KEY_FASTFORWARD",               KEY_FASTFORWARD },
	{ "KEY_BASSBOOST",                 KEY_BASSBOOST },
	{ "KEY_PRINT",                     KEY_PRINT },
	{ "KEY_HP",                        KEY_HP },
	{ "KEY_CAMERA",                    KEY_CAMERA },
	{ "KEY_SOUND",                     KEY_SOUND },
	{ "KEY_QUESTION",                  KEY_QUESTION },
	{ "KEY_EMAIL",                     KEY_EMAIL },
	{ "KEY_CHAT",                      KEY_CHAT },
	{ "KEY_SEARCH",                    KEY_SEARCH },
	{ "KEY_CONNECT",                   KEY_CONNECT },
	{ "KEY_FINANCE",                   KEY_FINANCE },
	{ "KEY_SPORT",                     KEY_SPORT },
	{ "KEY_SHOP",                      KEY_SHOP },
	{ "KEY_ALTERASE",                  KEY_ALTERASE },
	{ "KEY_CANCEL",                    KEY_CANCEL },
	{ "KEY_BRIGHTNESSDOWN",            KEY_BRIGHTNESSDOWN },
	{ "KEY_BRIGHTNESSUP",              KEY_BRIGHTNESSUP },
	{ "KEY_MEDIA",                     KEY_MEDIA },
	{ "KEY_SWITCHVIDEOMODE",           KEY_SWITCHVIDEOMODE },
	{ "KEY_KBDILLUMTOGGLE",            KEY_KBDILLUMTOGGLE },
	{ "KEY_KBDILLUMDOWN",              KEY_KBDILLUMDOWN },
	{ "KEY_KBDILLUMUP",                KEY_KBDILLUMUP },
	{ "KEY_SEND",                      KEY_SEND },
	{ "KEY_REPLY",                     KEY_REPLY },
	{ "KEY_FORWARDMAIL",               KEY_FORWARDMAIL },
	{ "KEY_SAVE",                      KEY_SAVE },
	{ "KEY_DOCUMENTS",                 KEY_DOCUMENTS },
	{ "KEY_BATTERY",                   KEY_BATTERY },
	{ "KEY_BLUETOOTH",                 KEY_BLUETOOTH },
	{ "KEY_WLAN",                      KEY_WLAN },
	{ "KEY_UWB",                       KEY_UWB },
	{ "KEY_UNKNOWN",                   KEY_UNKNOWN },
	{ "KEY_VIDEO_NEXT",                KEY_VIDEO_NEXT },
	{ "KEY_VIDEO_PREV",                KEY_VIDEO_PREV },
	{ "KEY_BRIGHTNESS_CYCLE",          KEY_BRIGHTNESS_CYCLE },
	{ "KEY_BRIGHTNESS_AUTO",           KEY_BRIGHTNESS_AUTO },
	{ "KEY_BRIGHTNESS_ZERO",           KEY_BRIGHTNESS_ZERO },
	{ "KEY_DISPLAY_OFF",               KEY_DISPLAY_OFF },
	{ "KEY_WWAN",                      KEY_WWAN },
	{ "KEY_WIMAX",                     KEY_WIMAX },
	{ "KEY_RFKILL",                    KEY_RFKILL },
	{ "KEY_MICMUTE",                   KEY_MICMUTE },
	{ "BTN_0",                         BTN_0 },
	{ "BTN_1",                         BTN_1 },
	{ "BTN_2",                         BTN_2 },
	{ "BTN_3",                         BTN_3 },
	{ "BTN_4",                         BTN_4 },
	{ "BTN_5",                         BTN_5 },
	{ "BTN_6",                         BTN_6 },
	{ "BTN_7",                         BTN_7 },
	{ "BTN_8",                         BTN_8 },
	{ "BTN_9",                         BTN_9 },
	{ "BTN_MOUSE",                     BTN_MOUSE },
	{ "BTN_LEFT",                      BTN_LEFT },
	{ "BTN_RIGHT",                     BTN_RIGHT },
	{ "BTN_MIDDLE",                    BTN_MIDDLE },
	{ "BTN_SIDE",                      BTN_SIDE },
	{ "BTN_EXTRA",                     BTN_EXTRA },
	{ "BTN_FORWARD",                   BTN_FORWARD },
	{ "BTN_BACK",                      BTN_BACK },
	{ "BTN_TASK",                      BTN_TASK },
	{ "BTN_JOYSTICK",                  BTN_JOYSTICK },
	{ "BTN_TRIGGER",                   BTN_TRIGGER },
	{ "BTN_THUMB",                     BTN_THUMB },
	{ "BTN_THUMB2",                    BTN_THUMB2 },
	{ "BTN_TOP",                       BTN_TOP },
	{ "BTN_TOP2",                      BTN_TOP2 },
	{ "BTN_PINKIE",                    BTN_PINKIE },
	{ "BTN_BASE",                      BTN_BASE },
	{ "BTN_BASE2",                     BTN_BASE2 },
	{ "BTN_BASE3",                     BTN_BASE3 },
	{ "BTN_BASE4",                     BTN_BASE4 },
	{ "BTN_BASE5",                     BTN_BASE5 },
	{ "BTN_BASE6",                     BTN_BASE6 },
	{ "BTN_DEAD",                      BTN_DEAD },
	{ "BTN_SOUTH",                     BTN_SOUTH },
	{ "BTN_A",                         BTN_A },
	{ "BTN_EAST",                      BTN_EAST },
	{ "BTN_B",                         BTN_B },
	{ "BTN_C",                         BTN_C },
	{ "BTN_NORTH",                     BTN_NORTH },
	{ "BTN_X",                         BTN_X },
	{ "BTN_WEST",                      BTN_WEST },
	{ "BTN_Y",                         BTN_Y },
	{ "BTN_Z",                         BTN_Z },
	{ "BTN_TL",                        BTN_TL },
	{ "BTN_TR",                        BTN_TR },
	{ "BTN_TL2",                       BTN_TL2 },
	{ "BTN_TR2",                       BTN_TR2 },
	{ "BTN_SELECT",                    BTN_SELECT },
	{ "BTN_START",                     BTN_START },
	{ "BTN_MODE",                      BTN_MODE },
	{ "BTN_THUMBL",                    BTN_THUMBL },
	{ "BTN_THUMBR",                    BTN_THUMBR },
	{ "BTN_TOOL_PEN",                  BTN_TOOL_PEN },
	{ "BTN_TOOL_RUBBER",               BTN_TOOL_RUBBER },
	{ "BTN_TOOL_BRUSH",                BTN_TOOL_BRUSH },
	{ "BTN_TOOL_PENCIL",               BTN_TOOL_PENCIL },
	{ "BTN_TOOL_AIRBRUSH",             BTN_TOOL_AIRBRUSH },
	{ "BTN_TOOL_FINGER",               BTN_TOOL_FINGER },
	{ "BTN_TOOL_MOUSE",                BTN_TOOL_MOUSE },
	{ "BTN_TOOL_LENS",                 BTN_TOOL_LENS },
	{ "BTN_TOOL_QUINTTAP",             BTN_TOOL_QUINTTAP },
	{ "BTN_STYLUS3",                   BTN_STYLUS3 },
	{ "BTN_TOUCH",                     BTN_TOUCH },
	{ "BTN_STYLUS",                    BTN_STYLUS },
	{ "BTN_STYLUS2",                   BTN_STYLUS2 },
	{ "BTN_TOOL_DOUBLETAP",            BTN_TOOL_DOUBLETAP },
	{ "BTN_TOOL_TRIPLETAP",            BTN_TOOL_TRIPLETAP },
	{ "BTN_TOOL_QUADTAP",              BTN_TOOL_QUADTAP },
	{ "BTN_GEAR_DOWN",                 BTN_GEAR_DOWN },
	{ "BTN_GEAR_UP",                   BTN_GEAR_UP },
	{ "KEY_OK",                        KEY_OK },
	{ "KEY_SELECT",                    KEY_SELECT },
	{ "KEY_GOTO",                      KEY_GOTO },
	{ "KEY_CLEAR",                     KEY_CLEAR },
	{ "KEY_POWER2",                    KEY_POWER2 },
	{ "KEY_OPTION",                    KEY_OPTION },
	{ "KEY_INFO",                      KEY_INFO },
	{ "KEY_TIME",                      KEY_TIME },
	{ "KEY_VENDOR",                    KEY_VENDOR },
	{ "KEY_ARCHIVE",                   KEY_ARCHIVE },
	{ "KEY_PROGRAM",                   KEY_PROGRAM },
	{ "KEY_CHANNEL",                   KEY_CHANNEL },
	{ "KEY_FAVORITES",                 KEY_FAVORITES },
	{ "KEY_EPG",                       KEY_EPG },
	{ "KEY_PVR",                       KEY_PVR },
	{ "KEY_MHP",                       KEY_MHP },
	{ "KEY_LANGUAGE",                  KEY_LANGUAGE },
	{ "KEY_TITLE",                     KEY_TITLE },
	{ "KEY_SUBTITLE",                  KEY_SUBTITLE },
	{ "KEY_ANGLE",                     KEY_ANGLE },
	{ "KEY_FULL_SCREEN",               KEY_FULL_SCREEN },
	{ "KEY_ZOOM",                      KEY_ZOOM },
	{ "KEY_MODE",                      KEY_MODE },
	{ "KEY_KEYBOARD",                  KEY_KEYBOARD },
	{ "KEY_ASPECT_RATIO",              KEY_ASPECT_RATIO },
	{ "KEY_SCREEN",                    KEY_SCREEN },
	{ "KEY_PC",                        KEY_PC },
	{ "KEY_TV",                        KEY_TV },
	{ "KEY_TV2",                       KEY_TV2 },
	{ "KEY_VCR",                       KEY_VCR },
	{ "KEY_VCR2",                      KEY_VCR2 },
	{ "KEY_SAT",                       KEY_SAT },
	{ "KEY_SAT2",                      KEY_SAT2 },
	{ "KEY_CD",                        KEY_CD },
	{ "KEY_TAPE",                      KEY_TAPE },
	{ "KEY_RADIO",                     KEY_RADIO },
	{ "KEY_TUNER",                     KEY_TUNER },
	{ "KEY_PLAYER",                    KEY_PLAYER },
	{ "KEY_TEXT",                      KEY_TEXT },
	{ "KEY_DVD",                       KEY_DVD },
	{ "KEY_AUX",                       KEY_AUX },
	{ "KEY_MP3",                       KEY_MP3 },
	{ "KEY_AUDIO",                     KEY_AUDIO },
	{ "KEY_VIDEO",                     KEY_VIDEO },
	{ "KEY_DIRECTORY",                 KEY_DIRECTORY },
	{ "KEY_LIST",                      KEY_LIST },
	{ "KEY_MEMO",                      KEY_MEMO },
	{ "KEY_CALENDAR",                  KEY_CALENDAR },
	{ "KEY_RED",                       KEY_RED },
	{ "KEY_GREEN",                     KEY_GREEN },
	{ "KEY_YELLOW",                    KEY_YELLOW },
	{ "KEY_BLUE",                      KEY_BLUE },
	{ "KEY_CHANNELUP",                 KEY_CHANNELUP },
	{ "KEY_CHANNELDOWN",               KEY_CHANNELDOWN },
	{ "KEY_FIRST",                     KEY_FIRST },
	{ "KEY_LAST",                      KEY_LAST },
	{ "KEY_AB",                        KEY_AB },
	{ "KEY_NEXT",                      KEY_NEXT },
	{ "KEY_RESTART",                   KEY_RESTART },
	{ "KEY_SLOW",                      KEY_SLOW },
	{ "KEY_SHUFFLE",                   KEY_SHUFFLE },
	{ "KEY_BREAK",                     KEY_BREAK },
	{ "KEY_PREVIOUS",                  KEY_PREVIOUS },
	{ "KEY_DIGITS",                    KEY_DIGITS },
	{ "KEY_TEEN",                      KEY_TEEN },
	{ "KEY_TWEN",                      KEY_TWEN },
	{ "KEY_VIDEOPHONE",                KEY_VIDEOPHONE },
	{ "KEY_GAMES",                     KEY_GAMES },
	{ "KEY_ZOOMIN",                    KEY_ZOOMIN },
	{ "KEY_ZOOMOUT",                   KEY_ZOOMOUT },
	{ "KEY_ZOOMRESET",                 KEY_ZOOMRESET },
	{ "KEY_WORDPROCESSOR",             KEY_WORDPROCESSOR },
	{ "KEY_EDITOR",                    KEY_EDITOR },
	{ "KEY_SPREADSHEET",               KEY_SPREADSHEET },
	{ "KEY_GRAPHICSEDITOR",            KEY_GRAPHICSEDITOR },
	{ "KEY_PRESENTATION",              KEY_PRESENTATION },
	{ "KEY_DATABASE",                  KEY_DATABASE },
	{ "KEY_NEWS",                      KEY_NEWS },
	{ "KEY_VOICEMAIL",                 KEY_VOICEMAIL },
	{ "KEY_ADDRESSBOOK",               KEY_ADDRESSBOOK },
	{ "KEY_MESSENGER",                 KEY_MESSENGER },
	{ "KEY_DISPLAYTOGGLE",             KEY_DISPLAYTOGGLE },
	{ "KEY_BRIGHTNESS_TOGGLE",         KEY_BRIGHTNESS_TOGGLE },
	{ "KEY_SPELLCHECK",                KEY_SPELLCHECK },
	{ "KEY_LOGOFF",                    KEY_LOGOFF },
	{ "KEY_DOLLAR",                    KEY_DOLLAR },
	{ "KEY_EURO",                      KEY_EURO },
	{ "KEY_FRAMEBACK",                 KEY_FRAMEBACK },
	{ "KEY_FRAMEFORWARD",              KEY_FRAMEFORWARD },
	{ "KEY_CONTEXT_MENU",              KEY_CONTEXT_MENU },
	{ "KEY_MEDIA_REPEAT",              KEY_MEDIA_REPEAT },
	{ "KEY_10CHANNELSUP",              KEY_10CHANNELSUP },
	{ "KEY_10CHANNELSDOWN",            KEY_10CHANNELSDOWN },
	{ "KEY_IMAGES",                    KEY_IMAGES },
	{ "KEY_NOTIFICATION_CENTER",       KEY_NOTIFICATION_CENTER },
	{ "KEY_PICKUP_PHONE",              KEY_PICKUP_PHONE },
	{ "KEY_HANGUP_PHONE",              KEY_HANGUP_PHONE },
	{ "KEY_DEL_EOL",                   KEY_DEL_EOL },
	{ "KEY_DEL_EOS",                   KEY_DEL_EOS },
	{ "KEY_INS_LINE",                  KEY_INS_LINE },
	{ "KEY_DEL_LINE",                  KEY_DEL_LINE },
	{ "KEY_FN",                        KEY_FN },
	{ "KEY_FN_ESC",                    KEY_FN_ESC },
	{ "KEY_FN_F1",                     KEY_FN_F1 },
	{ "KEY_FN_F2",                     KEY_FN_F2 },
	{ "KEY_FN_F3",                     KEY_FN_F3 },
	{ "KEY_FN_F4",                     KEY_FN_F4 },
	{ "KEY_FN_F5",                     KEY_FN_F5 },
	{ "KEY_FN_F6",                     KEY_FN_F6 },
	{ "KEY_FN_F7",                     KEY_FN_F7 },
	{ "KEY_FN_F8",                     KEY_FN_F8 },
	{ "KEY_FN_F9",                     KEY_FN_F9 },
	{ "KEY_FN_F10",                    KEY_FN_F10 },
	{ "KEY_FN_F11",                    KEY_FN_F11 },
	{ "KEY_FN_F12",                    KEY_FN_F12 },
	{ "KEY_FN_1",                      KEY_FN_1 },
	{ "KEY_FN_2",                      KEY_FN_2 },
	{ "KEY_FN_D",                      KEY_FN_D },
	{ "KEY_FN_E",                      KEY_FN_E },
	{ "KEY_FN_F",                      KEY_FN_F },
	{ "KEY_FN_S",                      KEY_FN_S },
	{ "KEY_FN_B",                      KEY_FN_B },
	{ "KEY_FN_RIGHT_SHIFT",            KEY_FN_RIGHT_SHIFT },
	{ "KEY_BRL_DOT1",                  KEY_BRL_DOT1 },
	{ "KEY_BRL_DOT2",                  KEY_BRL_DOT2 },
	{ "KEY_BRL_DOT3",                  KEY_BRL_DOT3 },
	{ "KEY_BRL_DOT4",                  KEY_BRL_DOT4 },
	{ "KEY_BRL_DOT5",                  KEY_BRL_DOT5 },
	{ "KEY_BRL_DOT6",                  KEY_BRL_DOT6 },
	{ "KEY_BRL_DOT7",                  KEY_BRL_DOT7 },
	{ "KEY_BRL_DOT8",                  KEY_BRL_DOT8 },
	{ "KEY_BRL_DOT9",                  KEY_BRL_DOT9 },
	{ "KEY_BRL_DOT10",                 KEY_BRL_DOT10 },
	{ "KEY_NUMERIC_0",                 KEY_NUMERIC_0 },
	{ "KEY_NUMERIC_1",                 KEY_NUMERIC_1 },
	{ "KEY_NUMERIC_2",                 KEY_NUMERIC_2 },
	{ "KEY_NUMERIC_3",                 KEY_NUMERIC_3 },
	{ "KEY_NUMERIC_4",                 KEY_NUMERIC_4 },
	{ "KEY_NUMERIC_5",                 KEY_NUMERIC_5 },
	{ "KEY_NUMERIC_6",                 KEY_NUMERIC_6 },
	{ "KEY_NUMERIC_7",                 KEY_NUMERIC_7 },
	{ "KEY_NUMERIC_8",                 KEY_NUMERIC_8 },
	{ "KEY_NUMERIC_9",                 KEY_NUMERIC_9 },
	{ "KEY_NUMERIC_STAR",              KEY_NUMERIC_STAR },
	{ "KEY_NUMERIC_POUND",             KEY_NUMERIC_POUND },
	{ "KEY_NUMERIC_A",                 KEY_NUMERIC_A },
	{ "KEY_NUMERIC_B",                 KEY_NUMERIC_B },
	{ "KEY_NUMERIC_C",                 KEY_NUMERIC_C },
	{ "KEY_NUMERIC_D",                 KEY_NUMERIC_D },
	{ "KEY_CAMERA_FOCUS",              KEY_CAMERA_FOCUS },
	{ "KEY_WPS_BUTTON",                KEY_WPS_BUTTON },
	{ "KEY_TOUCHPAD_TOGGLE",           KEY_TOUCHPAD_TOGGLE },
	{ "KEY_TOUCHPAD_ON",               KEY_TOUCHPAD_ON },
	{ "KEY_TOUCHPAD_OFF",              KEY_TOUCHPAD_OFF },
	{ "KEY_CAMERA_ZOOMIN",             KEY_CAMERA_ZOOMIN },
	{ "KEY_CAMERA_ZOOMOUT",            KEY_CAMERA_ZOOMOUT },
	{ "KEY_CAMERA_UP",                 KEY_CAMERA_UP },
	{ "KEY_CAMERA_DOWN",               KEY_CAMERA_DOWN },
	{ "KEY_CAMERA_LEFT",               KEY_CAMERA_LEFT },
	{ "KEY_CAMERA_RIGHT",              KEY_CAMERA_RIGHT },
	{ "KEY_ATTENDANT_ON",              KEY_ATTENDANT_ON },
	{ "KEY_ATTENDANT_OFF",             KEY_ATTENDANT_OFF },
	{ "KEY_ATTENDANT_TOGGLE",          KEY_ATTENDANT_TOGGLE },
	{ "KEY_LIGHTS_TOGGLE",             KEY_LIGHTS_TOGGLE },
	{ "BTN_DPAD_UP",                   BTN_DPAD_UP },
	{ "BTN_DPAD_DOWN",                 BTN_DPAD_DOWN },
	{ "BTN_DPAD_LEFT",                 BTN_DPAD_LEFT },
	{ "BTN_DPAD_RIGHT",                BTN_DPAD_RIGHT },
	{ "KEY_ALS_TOGGLE",                KEY_ALS_TOGGLE },
	{ "KEY_ROTATE_LOCK_TOGGLE",        KEY_ROTATE_LOCK_TOGGLE },
	{ "KEY_BUTTONCONFIG",              KEY_BUTTONCONFIG },
	{ "KEY_TASKMANAGER",               KEY_TASKMANAGER },
	{ "KEY_JOURNAL",                   KEY_JOURNAL },
	{ "KEY_CONTROLPANEL",              KEY_CONTROLPANEL },
	{ "KEY_APPSELECT",                 KEY_APPSELECT },
	{ "KEY_SCREENSAVER",               KEY_SCREENSAVER },
	{ "KEY_VOICECOMMAND",              KEY_VOICECOMMAND },
	{ "KEY_ASSISTANT",                 KEY_ASSISTANT },
	{ "KEY_KBD_LAYOUT_NEXT",           KEY_KBD_LAYOUT_NEXT },
	{ "KEY_BRIGHTNESS_MIN",            KEY_BRIGHTNESS_MIN },
	{ "KEY_BRIGHTNESS_MAX",            KEY_BRIGHTNESS_MAX },
	{ "KEY_KBDINPUTASSIST_PREV",       KEY_KBDINPUTASSIST_PREV },
	{ "KEY_KBDINPUTASSIST_NEXT",       KEY_KBDINPUTASSIST_NEXT },
	{ "KEY_KBDINPUTASSIST_PREVGROUP",  KEY_KBDINPUTASSIST_PREVGROUP },
	{ "KEY_KBDINPUTASSIST_NEXTGROUP",  KEY_KBDINPUTASSIST_NEXTGROUP },
	{ "KEY_KBDINPUTASSIST_ACCEPT",     KEY_KBDINPUTASSIST_ACCEPT },
	{ "KEY_KBDINPUTASSIST_CANCEL",     KEY_KBDINPUTASSIST_CANCEL },
	{ "KEY_RIGHT_UP",                  KEY_RIGHT_UP },
	{ "KEY_RIGHT_DOWN",                KEY_RIGHT_DOWN },
	{ "KEY_LEFT_UP",                   KEY_LEFT_UP },
	{ "KEY_LEFT_DOWN",                 KEY_LEFT_DOWN },
	{ "KEY_ROOT_MENU",                 KEY_ROOT_MENU },
	{ "KEY_MEDIA_TOP_MENU",            KEY_MEDIA_TOP_MENU },
	{ "KEY_NUMERIC_11",                KEY_NUMERIC_11 },
	{ "KEY_NUMERIC_12",                KEY_NUMERIC_12 },
	{ "KEY_AUDIO_DESC",                KEY_AUDIO_DESC },
	{ "KEY_3D_MODE",                   KEY_3D_MODE },
	{ "KEY_NEXT_FAVORITE",             KEY_NEXT_FAVORITE },
	{ "KEY_STOP_RECORD",               KEY_STOP_RECORD },
	{ "KEY_PAUSE_RECORD",              KEY_PAUSE_RECORD },
	{ "KEY_VOD",                       KEY_VOD },
	{ "KEY_UNMUTE",                    KEY_UNMUTE },
	{ "KEY_FASTREVERSE",               KEY_FASTREVERSE },
	{ "KEY_SLOWREVERSE",               KEY_SLOWREVERSE },
	{ "KEY_DATA",                      KEY_DATA },
	{ "KEY_ONSCREEN_KEYBOARD",         KEY_ONSCREEN_KEYBOARD },
	{ "KEY_PRIVACY_SCREEN_TOGGLE",     KEY_PRIVACY_SCREEN_TOGGLE },
	{ "KEY_SELECTIVE_SCREENSHOT",      KEY_SELECTIVE_SCREENSHOT },
	{ "KEY_MACRO1",                    KEY_MACRO1 },
	{ "KEY_MACRO2",                    KEY_MACRO2 },
	{ "KEY_MACRO3",                    KEY_MACRO3 },
	{ "KEY_MACRO4",                    KEY_MACRO4 },
	{ "KEY_MACRO5",                    KEY_MACRO5 },
	{ "KEY_MACRO6",                    KEY_MACRO6 },
	{ "KEY_MACRO7",                    KEY_MACRO7 },
	{ "KEY_MACRO8",                    KEY_MACRO8 },
	{ "KEY_MACRO9",                    KEY_MACRO9 },
	{ "KEY_MACRO10",                   KEY_MACRO10 },
	{ "KEY_MACRO11",                   KEY_MACRO11 },
	{ "KEY_MACRO12",                   KEY_MACRO12 },
	{ "KEY_MACRO13",                   KEY_MACRO13 },
	{ "KEY_MACRO14",                   KEY_MACRO14 },
	{ "KEY_MACRO15",                   KEY_MACRO15 },
	{ "KEY_MACRO16",                   KEY_MACRO16 },
	{ "KEY_MACRO17",                   KEY_MACRO17 },
	{ "KEY_MACRO18",                   KEY_MACRO18 },
	{ "KEY_MACRO19",                   KEY_MACRO19 },
	{ "KEY_MACRO20",                   KEY_MACRO20 },
	{ "KEY_MACRO21",                   KEY_MACRO21 },
	{ "KEY_MACRO22",                   KEY_MACRO22 },
	{ "KEY_MACRO23",                   KEY_MACRO23 },
	{ "KEY_MACRO24",                   KEY_MACRO24 },
	{ "KEY_MACRO25",                   KEY_MACRO25 },
	{ "KEY_MACRO26",                   KEY_MACRO26 },
	{ "KEY_MACRO27",                   KEY_MACRO27 },
	{ "KEY_MACRO28",                   KEY_MACRO28 },
	{ "KEY_MACRO29",                   KEY_MACRO29 },
	{ "KEY_MACRO30",                   KEY_MACRO30 },
	{ "KEY_MACRO_RECORD_START",        KEY_MACRO_RECORD_START },
	{ "KEY_MACRO_RECORD_STOP",         KEY_MACRO_RECORD_STOP },
	{ "KEY_MACRO_PRESET_CYCLE",        KEY_MACRO_PRESET_CYCLE },
	{ "KEY_MACRO_PRESET1",             KEY_MACRO_PRESET1 },
	{ "KEY_MACRO_PRESET2",             KEY_MACRO_PRESET2 },
	{ "KEY_MACRO_PRESET3",             KEY_MACRO_PRESET3 },
	{ "KEY_KBD_LCD_MENU1",             KEY_KBD_LCD_MENU1 },
	{ "KEY_KBD_LCD_MENU2",             KEY_KBD_LCD_MENU2 },
	{ "KEY_KBD_LCD_MENU3",             KEY_KBD_LCD_MENU3 },
	{ "KEY_KBD_LCD_MENU4",             KEY_KBD_LCD_MENU4 },
	{ "KEY_KBD_LCD_MENU5",             KEY_KBD_LCD_MENU5 },
	{ "BTN_TRIGGER_HAPPY1",            BTN_TRIGGER_HAPPY1 },
	{ "BTN_TRIGGER_HAPPY2",            BTN_TRIGGER_HAPPY2 },
	{ "BTN_TRIGGER_HAPPY3",            BTN_TRIGGER_HAPPY3 },
	{ "BTN_TRIGGER_HAPPY4",            BTN_TRIGGER_HAPPY4 },
	{ "BTN_TRIGGER_HAPPY5",            BTN_TRIGGER_HAPPY5 },
	{ "BTN_TRIGGER_HAPPY6",            BTN_TRIGGER_HAPPY6 },
	{ "BTN_TRIGGER_HAPPY7",            BTN_TRIGGER_HAPPY7 },
	{ "BTN_TRIGGER_HAPPY8",            BTN_TRIGGER_HAPPY8 },
	{ "BTN_TRIGGER_HAPPY9",            BTN_TRIGGER_HAPPY9 },
	{ "BTN_TRIGGER_HAPPY10",           BTN_TRIGGER_HAPPY10 },
	{ "BTN_TRIGGER_HAPPY11",           BTN_TRIGGER_HAPPY11 },
	{ "BTN_TRIGGER_HAPPY12",           BTN_TRIGGER_HAPPY12 },
	{ "BTN_TRIGGER_HAPPY13",           BTN_TRIGGER_HAPPY13 },
	{ "BTN_TRIGGER_HAPPY14",           BTN_TRIGGER_HAPPY14 },
	{ "BTN_TRIGGER_HAPPY15",           BTN_TRIGGER_HAPPY15 },
	{ "BTN_TRIGGER_HAPPY16",           BTN_TRIGGER_HAPPY16 },
	{ "BTN_TRIGGER_HAPPY17",           BTN_TRIGGER_HAPPY17 },
	{ "BTN_TRIGGER_HAPPY18",           BTN_TRIGGER_HAPPY18 },
	{ "BTN_TRIGGER_HAPPY19",           BTN_TRIGGER_HAPPY19 },
	{ "BTN_TRIGGER_HAPPY20",           BTN_TRIGGER_HAPPY20 },
	{ "BTN_TRIGGER_HAPPY21",           BTN_TRIGGER_HAPPY21 },
	{ "BTN_TRIGGER_HAPPY22",           BTN_TRIGGER_HAPPY22 },
	{ "BTN_TRIGGER_HAPPY23",           BTN_TRIGGER_HAPPY23 },
	{ "BTN_TRIGGER_HAPPY24",           BTN_TRIGGER_HAPPY24 },
	{ "BTN_TRIGGER_HAPPY25",           BTN_TRIGGER_HAPPY25 },
	{ "BTN_TRIGGER_HAPPY26",           BTN_TRIGGER_HAPPY26 },
	{ "BTN_TRIGGER_HAPPY27",           BTN_TRIGGER_HAPPY27 },
	{ "BTN_TRIGGER_HAPPY28",           BTN_TRIGGER_HAPPY28 },
	{ "BTN_TRIGGER_HAPPY29",           BTN_TRIGGER_HAPPY29 },
	{ "BTN_TRIGGER_HAPPY30",           BTN_TRIGGER_HAPPY30 },
	{ "BTN_TRIGGER_HAPPY31",           BTN_TRIGGER_HAPPY31 },
	{ "BTN_TRIGGER_HAPPY32",           BTN_TRIGGER_HAPPY32 },
	{ "BTN_TRIGGER_HAPPY33",           BTN_TRIGGER_HAPPY33 },
	{ "BTN_TRIGGER_HAPPY34",           BTN_TRIGGER_HAPPY34 },
	{ "BTN_TRIGGER_HAPPY35",           BTN_TRIGGER_HAPPY35 },
	{ "BTN_TRIGGER_HAPPY36",           BTN_TRIGGER_HAPPY36 },
	{ "BTN_TRIGGER_HAPPY37",           BTN_TRIGGER_HAPPY37 },
	{ "BTN_TRIGGER_HAPPY38",           BTN_TRIGGER_HAPPY38 },
	{ "BTN_TRIGGER_HAPPY39",           BTN_TRIGGER_HAPPY39 },
	{ "BTN_TRIGGER_HAPPY40",           BTN_TRIGGER_HAPPY40 },
};

/* 注入单个事件; SYN_REPORT 前先做 MT 帧同步(自动产生 BTN_TOUCH/ABS_X/Y 指针模拟) */
static void virtual_input_inject(struct input_dev *input, unsigned int type,
				 unsigned int code, int value)
{
	if (type == EV_SYN && code == SYN_REPORT)
		input_mt_sync_frame(input);	/* 内部对无 mt 设备 NULL 安全 */
	input_event(input, type, code, value);
}

/*
 * 同步帧: 一组事件结束. 两个设备各自同步, 无事件一侧的空 SYN 会被
 * input core 的重复 SYN_REPORT 过滤丢弃, 不会产生多余事件.
 */
static void vinput_sync(struct virtual_input *vin)
{
	virtual_input_inject(vin->tp, EV_SYN, SYN_REPORT, 0);
	virtual_input_inject(vin->key, EV_SYN, SYN_REPORT, 0);
}

/*
 * 单点触摸上报(MT slot 0)并同步. active 非 0 为按下/移动(同时上报坐标),
 * 0 为抬起(只上报 tracking id -1, BTN_TOUCH/ABS_X/ABS_Y 指针模拟事件
 * 由 vinput_sync 内的 input_mt_sync_frame 自动产生).
 */
static void vinput_touch(struct virtual_input *vin, int x, int y, int active)
{
	struct input_dev *input = vin->tp;

	input_mt_slot(input, 0);
	/* 自动上报 ABS_MT_TRACKING_ID(按下分配新 id/抬起报 -1)及 TOOL_TYPE */
	input_mt_report_slot_state(input, MT_TOOL_FINGER, active);
	if (active) {
		input_report_abs(input, ABS_MT_POSITION_X, x);
		input_report_abs(input, ABS_MT_POSITION_Y, y);
	}
	vinput_sync(vin);
}

/* 原地分词(空格/tab 分隔), 返回参数个数 */
static int vinput_split(char *line, char *argv[], int max_argc)
{
	int argc = 0;

	while (*line && argc < max_argc) {
		while (*line == ' ' || *line == '\t')
			line++;
		if (!*line)
			break;
		argv[argc++] = line;
		while (*line && *line != ' ' && *line != '\t')
			line++;
		if (*line)
			*line++ = '\0';
	}

	return argc;
}

/* 解析非负十进制整数, 失败返回 -1 */
static int vinput_atoi(const char *s)
{
	char *end;
	long v = strtol(s, &end, 0);

	if (end == s || *end != '\0' || v < 0 || v > 0x7fffffff)
		return -1;
	return (int)v;
}

/*
 * 解析键码参数: 支持十进制/十六进制数值("114"/"0x72")或键名
 * ("KEY_VOLUMEDOWN"/"KEY_C"/"KEY_F5"/"BTN_LEFT" 等, 全部键名见
 * vinput_keymap 表, 对应 input-event-codes.h).
 * 成功返回键码, 失败返回 -1.
 */
static int vinput_keycode(const char *arg)
{
	char *end;
	long code;
	size_t i;

	/* 纯数值键码 */
	code = strtol(arg, &end, 0);
	if (end != arg && *end == '\0')
		return (code >= 0 && code < KEY_CNT) ? (int)code : -1;

	/* 键名查找表 */
	for (i = 0; i < sizeof(vinput_keymap) / sizeof(vinput_keymap[0]); i++)
		if (!strcmp(arg, vinput_keymap[i].name))
			return vinput_keymap[i].code;

	return -1;
}

/*
 * keyevent <键值码> [持续时间(ms)]
 * keyevent --longpress <键值码1> [键值码2] ...
 */
static int vinput_cmd_keyevent(struct virtual_input *vin, int argc,
			       char *argv[])
{
	struct input_dev *input = vin->key;
	int codes[VINPUT_MAX_KEYS];
	int ncodes = 0, duration = 0, first, last, i;

	if (argc < 2)
		return -EINVAL;

	if (!strcmp(argv[1], "--longpress")) {
		/* 长按/组合按键: 每个参数都是键码 */
		first = 2;
		last = argc;
	} else {
		if (argc > 3)
			return -EINVAL;
		first = 1;
		last = argc;
		if (argc == 3) {
			/* 可选持续时间参数(毫秒) */
			duration = vinput_atoi(argv[2]);
			if (duration < 0)
				return -EINVAL;
			last = 2;
		}
	}

	for (i = first; i < last && ncodes < VINPUT_MAX_KEYS; i++) {
		int code = vinput_keycode(argv[i]);

		if (code < 0)
			return -EINVAL;
		codes[ncodes++] = code;
	}
	if (!ncodes)
		return -EINVAL;

	/* 全部按下 */
	for (i = 0; i < ncodes; i++)
		input_report_key(input, codes[i], 1);
	vinput_sync(vin);

	if (first == 2)
		return 0;	/* --longpress: 保持按住, 不上报抬起 */

	if (duration > 0)
		usleep(duration * 1000);

	for (i = 0; i < ncodes; i++)
		input_report_key(input, codes[i], 0);
	vinput_sync(vin);

	return 0;
}

/* tap <x> <y> */
static int vinput_cmd_tap(struct virtual_input *vin, int argc, char *argv[])
{
	int x, y;

	if (argc != 3)
		return -EINVAL;

	x = vinput_atoi(argv[1]);
	y = vinput_atoi(argv[2]);
	if (x < 0 || y < 0)
		return -EINVAL;

	vinput_touch(vin, x, y, 1);
	usleep(VINPUT_TAP_DELAY_MS * 1000);
	vinput_touch(vin, x, y, 0);

	return 0;
}

/*
 * swipe <x1> <y1> <x2> <y2> [持续时间(ms)]
 * 按固定步进(~16ms)线性插值移动; 起止坐标相同 + 长时间即长按.
 */
static int vinput_cmd_swipe(struct virtual_input *vin, int argc,
			    char *argv[])
{
	int x1, y1, x2, y2, duration = VINPUT_SWIPE_DEF_MS;
	int steps, wait_us, dx, dy, i;

	if (argc < 5 || argc > 6)
		return -EINVAL;

	x1 = vinput_atoi(argv[1]);
	y1 = vinput_atoi(argv[2]);
	x2 = vinput_atoi(argv[3]);
	y2 = vinput_atoi(argv[4]);
	if (x1 < 0 || y1 < 0 || x2 < 0 || y2 < 0)
		return -EINVAL;

	if (argc == 6) {
		duration = vinput_atoi(argv[5]);
		if (duration < 0)
			return -EINVAL;
	}

	vinput_touch(vin, x1, y1, 1);		/* 按下 */

	if (duration > 0) {
		steps = duration / VINPUT_SWIPE_STEP_MS;
		if (steps < 1)
			steps = 1;
		if (steps > VINPUT_SWIPE_MAX_STEPS)
			steps = VINPUT_SWIPE_MAX_STEPS;
		wait_us = duration * 1000 / steps;
		dx = x2 - x1;
		dy = y2 - y1;

		/* i==steps 时插值结果即终点(x2, y2) */
		for (i = 1; i <= steps; i++) {
			usleep(wait_us);
			vinput_touch(vin, x1 + dx * i / steps,
				     y1 + dy * i / steps, 1);
		}
	} else {
		/* 持续时间为 0: 直接在终点释放 */
		vinput_touch(vin, x2, y2, 1);
	}

	vinput_touch(vin, x2, y2, 0);		/* 抬起 */

	return 0;
}

/* size <width> <height> - 配置触摸坐标范围 */
static int vinput_cmd_size(struct virtual_input *vin, int argc, char *argv[])
{
	struct input_dev *input = vin->tp;
	int w, h;

	if (argc != 3)
		return -EINVAL;

	w = vinput_atoi(argv[1]);
	h = vinput_atoi(argv[2]);
	if (w <= 0 || h <= 0)
		return -EINVAL;

	vin->width = w;
	vin->height = h;
	/* 同步更新 MT 多点坐标与单点 ABS_X/Y 坐标范围(input_set_abs_params 幂等) */
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, w - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, h - 1, 0, 0);
	input_set_abs_params(input, ABS_X, 0, w - 1, 0, 0);
	input_set_abs_params(input, ABS_Y, 0, h - 1, 0, 0);

	return 0;
}

/* 解析并执行一行文本命令, 成功返回 0 */
static int virtual_input_parse_line(struct virtual_input *vin, char *line)
{
	char *argv[VINPUT_MAX_ARGC];
	int argc;

	argc = vinput_split(line, argv, VINPUT_MAX_ARGC);
	if (argc < 1)
		return -EINVAL;

	if (!strcmp(argv[0], "keyevent"))
		return vinput_cmd_keyevent(vin, argc, argv);
	if (!strcmp(argv[0], "tap"))
		return vinput_cmd_tap(vin, argc, argv);
	if (!strcmp(argv[0], "swipe"))
		return vinput_cmd_swipe(vin, argc, argv);
	if (!strcmp(argv[0], "size"))
		return vinput_cmd_size(vin, argc, argv);

	return -EINVAL;
}

static ssize_t virtual_input_write_text(struct virtual_input *vin,
					const char *buffer, size_t buflen)
{
	char buf[VINPUT_TEXT_MAX];
	char *line, *next;
	size_t len = buflen < sizeof(buf) - 1 ? buflen : sizeof(buf) - 1;
	size_t linelen;

	memcpy(buf, buffer, len);
	buf[len] = '\0';

	for (line = buf; line && *line; line = next) {
		next = strchr(line, '\n');
		if (next)
			*next++ = '\0';

		linelen = strlen(line);
		if (linelen && line[linelen - 1] == '\r')
			line[linelen - 1] = '\0';
		while (*line == ' ' || *line == '\t')
			line++;
		if (!*line)		/* 跳过空行 */
			continue;

		if (virtual_input_parse_line(vin, line) < 0) {
			printf("virtual_input: bad command \"%s\"\n", line);
			return -EINVAL;
		}
	}

	return buflen;
}

/*
 * 二进制注入的事件路由: 触摸类事件(ABS_MT_* / ABS_X / ABS_Y /
 * BTN_TOUCH / BTN_TOOL_*) 发往 virtual_tp, 其余发往 virtual_key.
 * (MT 轴判定与 input core 的 is_mt_axis 一致; ABS_X/Y 为单点指针模拟轴)
 */
static struct input_dev *vinput_route(struct virtual_input *vin,
				      unsigned int type, unsigned int code)
{
	if (type == EV_ABS && (code == ABS_X || code == ABS_Y ||
			       (code >= ABS_MT_FIRST && code <= ABS_MT_LAST)))
		return vin->tp;
	if (type == EV_KEY && code >= BTN_TOOL_PEN && code <= BTN_TOUCH)
		return vin->tp;
	return vin->key;
}

/*
 * 二进制解析: 兼容 12 字节紧凑格式与 16 字节 struct input_event,
 * 两种布局的末尾 12 字节均为 type/code/value, 用 memcpy 保证非对齐安全.
 */
static ssize_t virtual_input_write_binary(struct virtual_input *vin,
					  const char *buffer, size_t buflen)
{
	size_t recsz, off;
	uint16_t type, code;
	int32_t value;

	if (buflen % sizeof(struct virtual_input_event) == 0)
		recsz = sizeof(struct virtual_input_event);
	else if (buflen % sizeof(struct input_event) == 0)
		recsz = sizeof(struct input_event);
	else {
		printf("virtual_input: bad binary length %u\n",
			(unsigned int)buflen);
		return -EINVAL;
	}

	for (off = 0; off + recsz <= buflen; off += recsz) {
		const char *p = buffer + off + recsz -
			sizeof(struct virtual_input_event);

		memcpy(&type, p, sizeof(type));
		memcpy(&code, p + 2, sizeof(code));
		memcpy(&value, p + 4, sizeof(value));

		if (type == EV_SYN && code == SYN_REPORT)
			vinput_sync(vin);
		else
			input_event(vinput_route(vin, type, code),
				    type, code, value);
	}

	return buflen;
}

static int virtual_input_open(struct file *filep)
{
	return 0;
}

static int virtual_input_close(struct file *filep)
{
	return 0;
}

static ssize_t virtual_input_write(struct file *filep, const char *buffer,
				   size_t buflen)
{
	struct inode *inode = filep->f_inode;
	struct virtual_input *vin = inode->i_private;
	char c;

	if (!vin || !buffer || !buflen)
		return -EINVAL;

	/* 首字节为字母则按文本命令解析, 否则按二进制事件流解析 */
	c = buffer[0];
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return virtual_input_write_text(vin, buffer, buflen);

	return virtual_input_write_binary(vin, buffer, buflen);
}

static const struct file_operations virtual_input_fops = {
	.open = virtual_input_open,
	.close = virtual_input_close,
	.write = virtual_input_write,
};

/* virtual_tp 设备能力: MT 触摸(type B) + 单点指针模拟轴 */
static void virtual_tp_set_capability(struct virtual_input *vin)
{
	struct input_dev *input = vin->tp;

	__set_bit(EV_SYN, input->evbit);
	__set_bit(EV_KEY, input->evbit);	/* BTN_TOUCH */
	__set_bit(EV_ABS, input->evbit);

	/* 先设 MT 坐标范围, 再初始化 slot(type B 协议) */
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, vin->width - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, vin->height - 1, 0, 0);
	input_set_abs_params(input, ABS_MT_PRESSURE, 0, 255, 0, 0);
	/* 自动设置 ABS_MT_SLOT/ABS_MT_TRACKING_ID 参数与 BTN_TOUCH,
	 * 并把 ABS_MT_POSITION_X/Y 范围拷贝到单点 ABS_X/Y */
	input_mt_init_slots(input, VINPUT_MAX_SLOTS, INPUT_MT_DIRECT);
}

/* virtual_key 设备能力: 全键位 + 相对轴 + joystick 绝对轴 */
static void virtual_key_set_capability(struct virtual_input *vin)
{
	struct input_dev *input = vin->key;

	__set_bit(EV_SYN, input->evbit);
	__set_bit(EV_KEY, input->evbit);
	__set_bit(EV_ABS, input->evbit);
	__set_bit(EV_REL, input->evbit);
	__set_bit(EV_REP, input->evbit);

	/* 全键位: 覆盖键盘按键/鼠标按键(BTN_LEFT/RIGHT/MIDDLE)/遥控/触摸按键等 */
	memset(input->keybit, 0xff, sizeof(input->keybit));

	/* 鼠标/旋转编码: 相对位移与滚轮 */
	__set_bit(REL_X, input->relbit);
	__set_bit(REL_Y, input->relbit);
	__set_bit(REL_Z, input->relbit);
	__set_bit(REL_RX, input->relbit);
	__set_bit(REL_RY, input->relbit);
	__set_bit(REL_RZ, input->relbit);
	__set_bit(REL_WHEEL, input->relbit);
	__set_bit(REL_HWHEEL, input->relbit);

	/* joystick 轴 */
	input_set_abs_params(input, ABS_Z, 0, 255, 0, 0);
	input_set_abs_params(input, ABS_RX, -32768, 32767, 0, 0);
	input_set_abs_params(input, ABS_RY, -32768, 32767, 0, 0);
	input_set_abs_params(input, ABS_RZ, -32768, 32767, 0, 0);
	input_set_abs_params(input, ABS_HAT0X, -1, 1, 0, 0);
	input_set_abs_params(input, ABS_HAT0Y, -1, 1, 0, 0);
	input_set_abs_params(input, ABS_PRESSURE, 0, 255, 0, 0);
}

static int virtual_input_probe(void)
{
	struct virtual_input *vin;
	int ret;

	vin = kzalloc(sizeof(*vin), GFP_KERNEL);
	if (!vin)
		return -ENOMEM;

	vin->width = VINPUT_DEF_WIDTH;
	vin->height = VINPUT_DEF_HEIGHT;

	vin->tp = input_allocate_device();
	if (!vin->tp) {
		ret = -ENOMEM;
		goto err_free;
	}

	vin->key = input_allocate_device();
	if (!vin->key) {
		ret = -ENOMEM;
		goto err_tp_free;
	}

	vin->tp->name = VINPUT_TP_NAME;
	vin->tp->__id.bustype = BUS_VIRTUAL;
	vin->tp->__id.vendor = 0x0001;
	vin->tp->__id.product = 0x0001;
	vin->tp->__id.version = 0x0100;
	input_set_drvdata(vin->tp, vin);
	virtual_tp_set_capability(vin);

	vin->key->name = VINPUT_KEY_NAME;
	vin->key->__id.bustype = BUS_VIRTUAL;
	vin->key->__id.vendor = 0x0001;
	vin->key->__id.product = 0x0002;
	vin->key->__id.version = 0x0100;
	input_set_drvdata(vin->key, vin);
	virtual_key_set_capability(vin);

	ret = input_register_device(vin->tp);
	if (ret < 0)
		goto err_free_devices;

	ret = input_register_device(vin->key);
	if (ret < 0)
		goto err_key_free;

	ret = register_driver(VINPUT_DEV_PATH, &virtual_input_fops, 0666, vin);
	if (ret < 0)
		goto err_key_unregister;

	printf("virtual_input: inject via %s (keyevent/tap/swipe/size),"
		" tp=/dev/input/event%d, key=/dev/input/event%d,"
		" touch %ux%u, %d slots\n",
		VINPUT_DEV_PATH, vin->tp->id, vin->key->id, vin->width,
		vin->height, VINPUT_MAX_SLOTS);

	return 0;

err_key_unregister:
	input_unregister_device(vin->key);
err_key_free:
	input_free_device(vin->key);
	input_unregister_device(vin->tp);
	input_free_device(vin->tp);
	goto err_free;

err_free_devices:
	input_free_device(vin->key);
	input_free_device(vin->tp);
	goto err_free;

err_tp_free:
	input_free_device(vin->tp);

err_free:
	kfree(vin);
	return ret;
}

static int virtual_input_init(void)
{
	return virtual_input_probe();
}

module_driver(virtual_input, virtual_input_init, NULL, 2)
