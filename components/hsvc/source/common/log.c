#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <sys/time.h>

#include <hsvc_com.h>
#include "log_inner.h"

#ifdef HSVC_LOG_LEVEL
  #define LOG_LEVEL HSVC_LOG_LEVEL
#else
  #define LOG_LEVEL HSVC_LL_NOTICE
#endif
hsvc_log_level g_hsvc_log_level = LOG_LEVEL;

void hsvc_log_level_set(hsvc_log_level level)
{
    g_hsvc_log_level = level;
}
