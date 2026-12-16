#ifndef __HCCAST_ACAR_VID_H__
#define __HCCAST_ACAR_VID_H__

#include <stdint.h>
#include <stddef.h>

typedef struct
{
    const char* name;
    uint16_t id;
} hccast_acar_vid_t;

/*
 * Comprehensive list of Android USB Vendor IDs.
 * This list is compiled from various ADB configuration sources.
 */
static const hccast_acar_vid_t g_aa_vid_list[] =
{
    {"Acer",        0x0502},
    {"Allwinner",   0x1F3A},
    {"Amlogic",     0x1B8E},
    {"AnyDATA",     0x03EB},
    {"Archos",      0x0E79},
    {"ASUS",        0x0B05},
    {"BlackBerry",  0x0FCA},
    {"BQ",          0x2A47},
    {"Dell",        0x413C},
    {"Essential",   0x2D01},
    {"Foxconn",     0x0489},
    {"Fujitsu",     0x04C5},
    {"Garmin-Asus", 0x091E},
    {"Genesys",     0xD324},
    {"Google",      0x18D1},
    {"Haier",       0x201E},
    {"Hisense",     0x109B},
    {"Honor",       0x339B},
    {"HTC",         0x0BB4},
    {"Huawei",      0x12D1},
    {"Intel",       0x8087},
    {"Innel Digital",   0x2314},
    {"Kyocera",     0x0482},
    {"KT Tech",     0x2116},
    {"Lenovo",      0x17EF},
    {"LG",          0x1004},
    {"Mad Catz",    0x0738},
    {"Meizu",       0x2A80},
    {"Micromax",    0x2A96},
    {"Motorola",    0x22B8},
    {"MTK (MediaTek)",  0x0E8D},
    {"NEC",         0x0409},
    {"Nextbit",     0x2C3F},
    {"Nokia",       0x0421},
    {"Nvidia",      0x0955},
    {"OnePlus",     0x2A70},
    {"Oppo",        0x22D9},
    {"OTGV",        0x2257},
    {"Pantech",     0x10A9},
    {"Pegatron",    0x1D4D},
    {"Philips",     0x0471},
    {"PMC-Sierra",  0x04F2},
    {"Qualcomm",    0x05C6},
    {"Razer",       0x1532},
    {"Samsung",     0x04E8},
    {"Sharp",       0x04DD},
    {"Sony",        0x054C},
    {"Sony Ericsson",   0x0FCE},
    {"T-Mobile",    0x19A5},
    {"Teclast",     0x29E4},
    {"Toshiba",     0x0930},
    {"Vivo",        0x2D95},
    {"Vizio",       0xE040},
    {"Xiaomi",      0x2717},
    {"Yulong Coolpad",  0x1EBF},
    {"Zebra",       0x05E0},
    {"ZTE",         0x19D2},
    {"Zuk",         0x2B4C},
};

#endif
