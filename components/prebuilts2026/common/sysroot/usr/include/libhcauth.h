#ifndef __LIBHCAUTH_H__
#define __LIBHCAUTH_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HCAUTH_FLASH_TYPE_NOR = 1,
    HCAUTH_FLASH_TYPE_NAND,
} hcauth_flash_type_e;

typedef struct
{
    bool um_host;
    bool um_slave;
    bool aircast;
    bool airp2p;
    bool airp2p_nano;
    bool dial;
    bool y2b;
    bool hid;
    bool hid_multi;
    bool icar_wired;
    bool icar_wireless;
    bool acar_wired;
    bool acar_wireless;
    bool isv_iptv;
    bool isv_y2b;
    bool sing_bar;
    bool clf_wired;
    bool clf_wireless;
    bool hicar_wired;
    bool hicar_wireless;
    bool extscreen;
    bool hcdrop;
} hcauth_feature_list_t;

// sf_addr: 0 - default spi cs
int hcauth_feature_get(hcauth_flash_type_e type, unsigned int sf_addr, hcauth_feature_list_t *list);

#ifdef __cplusplus
}
#endif

#endif
