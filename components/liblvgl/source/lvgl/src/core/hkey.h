#ifndef _COMMON_HKEY_H
#define _COMMON_HKEY_H

#ifdef __cplusplus
extern "C" {
#endif

#define HVK_ANY              0x00 //

#define HVK_BACK             0x08 // Backspace
#define HVK_TAB              0x09 // Tab
#define HVK_ENTER            0x0A // LV_KEY_ENTER
#define HVK_PREV             0x0B // LV_KEY_PREV
#define HVK_CLEAR            0x0C // Clear
#define HVK_RETURN           0x0D // Enter
/*
 * 0x0E - 0x0F: unassigned
 */
#define HVK_SHIFT            0x10 // shift
#define HVK_UP               0X11 // Up
#define HVK_DOWN             0x12 // Down
#define HVK_RIGHT            0x13 // Right
#define HVK_LEFT             0x14 // Left
#define HVK_ESCAPE           0x1B // Esc

#define HVK_SPACE            0x20 // Space
#define HVK_EXCLAMATION      0x21 // !
#define HVK_DOUBLE_QUOTATION 0x22 // "
#define HVK_NUMBER           0x23 // #
#define HVK_DOLLAR           0x24 // $
#define HVK_PERCENT          0x25 // %
#define HVK_AND              0x26 // &
#define HVK_SINGLE_QUOTATION 0x27 // '
#define HVK_LROUND           0x28 // (
#define HVK_RROUND           0x29 // )
#define HVK_STAR             0x2A // *
#define HVK_PLUS             0x2B // +
#define HVK_COMMA            0x2C // ,
#define HVK_MINUS            0x2D // -
#define HVK_PERIOD           0x2E // .
#define HVK_SLASH            0x2F // "/"


/*
 * HVK_0 - HVK_9 are the same as ASCII '0' - '9' (0x30 - 0x39)
*/

#define HVK_NUM_0                0x30
#define HVK_NUM_1                0x31
#define HVK_NUM_2                0x32
#define HVK_NUM_3                0x33
#define HVK_NUM_4                0x34
#define HVK_NUM_5                0x35
#define HVK_NUM_6                0x36
#define HVK_NUM_7                0x37
#define HVK_NUM_8                0x38
#define HVK_NUM_9                0x39

#define HVK_COLON            0x3A // :
#define HVK_SEMICOLON        0x3B // ;
#define HVK_LESS             0x3C // <
#define HVK_EUQAL            0x3D // =
#define HVK_MORE             0x3E // >
#define HVK_QUESTION         0x3F // ?
#define HVK_AT               0x40 // @

/*
 * HVK_A - HVK_Z are the same as ASCII 'A' - 'Z' (0x41 - 0x5A)
 */

#define HVK_A                0x41
#define HVK_B                0X42
#define HVK_C                0x43
#define HVK_D                0x44
#define HVK_E                0x45
#define HVK_F                0x46
#define HVK_G                0x47
#define HVK_H                0x48
#define HVK_I                0x49
#define HVK_J                0x4A
#define HVK_K                0x4B
#define HVK_L                0x4C
#define HVK_M                0x4D
#define HVK_N                0x4E
#define HVK_O                0x4F
#define HVK_P                0x50
#define HVK_Q                0x51
#define HVK_R                0x52
#define HVK_S                0x53
#define HVK_T                0x54
#define HVK_U                0x55
#define HVK_V                0x56
#define HVK_W                0x57
#define HVK_X                0x58
#define HVK_Y                0x59
#define HVK_Z                0x5A

#define HVK_LSQUARE          0x5B // [
#define HVK_BACKSLASH        0x5C // "\"
#define HVK_RSQUARE          0x5D // ]
#define HVK_CARET            0x5E // ^
#define HVK_UNDERSCORE       0x5f // _
#define HVK_BACKTICK_QUOTES  0x60 // `

/*
 * HVK_a - HVK_z are the same as ASCII 'a' - 'z' (0x61 - 0x7A)
 */
#define HVK_a                0x61
#define HVK_b                0x62
#define HVK_c                0x63
#define HVK_d                0x64
#define HVK_e                0x65
#define HVK_f                0x66
#define HVK_g                0x67
#define HVK_h                0x68
#define HVK_i                0x69
#define HVK_j                0x6A
#define HVK_k                0x6B
#define HVK_l                0x6C
#define HVK_m                0x6D
#define HVK_n                0x6E
#define HVK_o                0x6F
#define HVK_p                0x70
#define HVK_q                0x71
#define HVK_r                0x72
#define HVK_s                0x73
#define HVK_t                0x74
#define HVK_u                0x75
#define HVK_v                0x76
#define HVK_w                0x77
#define HVK_x                0x78
#define HVK_y                0x79
#define HVK_z                0x7A

#define HVK_LCURLY           0x7B // {
#define HVK_VERTICAL         0x7C // |
#define HVK_RCURLY           0x7D // }
#define HVK_TILDE            0x7E // ~

#define HVK_DELETE           0x7F

/*
 * Virtual Keys, Standard Set
 */

#define HVK_PRIOR            0x80 // Page Up
#define HVK_NEXT             0x81 // Page Down
#define HVK_END              0x82 // End
#define HVK_HOME             0x83 // Home
#define HVK_CONTROL          0x84 // Ctrl
#define HVK_MENU             0x85 // Alt
#define HVK_PAUSE            0x86 // Pause
#define HVK_CAPITAL          0x87 // CapsLock
#define HVK_SELECT           0x88 // Select
#define HVK_PRINT            0x89 // Print
#define HVK_EXECUTE          0x8A // Execute
#define HVK_SNAPSHOT         0x8B // Print Screen
#define HVK_INSERT           0x8C // Insert
#define HVK_HELP             0x8D // Help
#define HVK_WIN              0x8E // Win

/*
 * key_event.h
*/

#define HVK_OK               0x9A
#define HVK_EXIT             0x9C
#define HVK_EXIT_ALL         0x9D

#define HVK_MUTE             0x9F
#define HVK_STATUS           0xA0
#define HVK_TVRADIO          0xA1
#define HVK_POWER            0xA2
#define HVK_AUDIO            0xA3

#define HVK_C_UP             0xA4 //ch+
#define HVK_C_DOWN           0xA5 //ch-
#define HVK_V_UP             0xA6 //vol+
#define HVK_V_DOWN           0xA7 //vol-
#define HVK_P_UP             0xA8 //page-
#define HVK_P_DOWN           0xA9 //page+

#define HVK_COLOR0           0xAA //HVK_RF
#define HVK_COLOR1           0xAB
#define HVK_COLOR2           0xAC
#define HVK_COLOR3           0xAD //HVK_EPG
#define HVK_COLOR4           0xAE //HVK_PAUSE

#define HVK_PLAY             0xAF //for player
#define HVK_STOP             0xB1
#define HVK_FF               0xB2 //fast forward
#define HVK_FB               0xB3 //fast backward
#define HVK_SF               0xB4 //slow forward
#define HVK_SB               0xB5 //slow backward
#define HVK_PPREV            0xB6 //play previous
#define HVK_PNEXT            0xB7 //play next

#define HVK_RECORD           0xB8
#define HVK_TIMESHIFT        0xB9

#define HVK_RED              0xBA
#define HVK_GREEN            0xBB
#define HVK_YELLOW           0xBC
#define HVK_BLUE             0xBD

#define HVK_INFO             0xBE
#define HVK_EDIT             0xBF
#define HVK_TEXT             0xC0
#define HVK_SUB              0xC1
#define HVK_FIND             0xC2
#define HVK_FAV              0xC3
#define HVK_RECALL           0xC4
#define HVK_CONTRAST         0xC5
#define HVK_SLEEP            0xC7
#define HVK_RF               0xC8
#define HVK_EPG              0xC9
#define HVK_LIST             0xCA
#define HVK_SWITCH           0xCB
#define HVK_PAL_NTSC         0xCC
#define HVK_PREVIEW          0xCD
#define HVK_RESCAN           0xCE
#define HVK_ZOOM             0xCF
#define HVK_MP               0xD0
#define HVK_LAST             0xD1
#define HVK_ROTATE           0xD2
#define HVK_NULL             0xD3


#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif
