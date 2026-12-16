#ifndef MAC80211_H
#define MAC80211_H

enum ieee80211_filter_flags {
    FIF_ALLMULTI        = 1<<1,
    FIF_FCSFAIL     = 1<<2,
    FIF_PLCPFAIL        = 1<<3,
    FIF_BCN_PRBRESP_PROMISC = 1<<4,
    FIF_CONTROL     = 1<<5,
    FIF_OTHER_BSS       = 1<<6,
    FIF_PSPOLL      = 1<<7,
    FIF_PROBE_REQ       = 1<<8,
};

#endif
