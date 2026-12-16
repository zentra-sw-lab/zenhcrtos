#ifndef __HSVC_LOG_H__
#define __HSVC_LOG_H__

#include <hsvc_com.h>

extern hsvc_log_level g_hsvc_log_level;

#define hsvc_log(level, fmt, ...) \
    do { \
        if (level <= g_hsvc_log_level) printf("[hsvc]"fmt"\r\n", ##__VA_ARGS__); \
    } while(0)

#endif
