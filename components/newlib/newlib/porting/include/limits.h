#ifndef _ADAPT_LIMITS_H
#define _ADAPT_LIMITS_H

#ifdef __cplusplus
extern "C" {
#endif
#include <sys/param.h>
/* In RTOS/cross-compilation environment, use staging limits.h directly
 * instead of #include_next which would skip to system /usr/include/limits.h
 * The relative path ../usr/include/limits.h works because include_fix is
 * at $(STAGING_DIR)/usr/include_fix and staging limits.h is at $(STAGING_DIR)/usr/include/limits.h
 */
#ifdef __HCRTOS__
#include "../include/limits.h"
// Ensure macros are defined even if GCC version check prevents it
#if !defined(CHAR_BIT)
#define CHAR_BIT 8
#endif
#if !defined(CHAR_MIN)
#ifdef __CHAR_UNSIGNED__
#define CHAR_MIN 0
#define CHAR_MAX 255
#else
#define CHAR_MIN (-128)
#define CHAR_MAX 127
#endif
#endif
#if !defined(SCHAR_MIN)
#define SCHAR_MIN (-128)
#define SCHAR_MAX 127
#endif
#if !defined(UCHAR_MAX)
#define UCHAR_MAX 255
#endif
#if !defined(SHRT_MIN)
#define SHRT_MIN (-32767-1)
#define SHRT_MAX 32767
#endif
#if !defined(USHRT_MAX)
#define USHRT_MAX 65535
#endif
#if !defined(INT_MIN)
#ifndef __INT_MAX__
#define __INT_MAX__ 2147483647
#endif
#define INT_MIN (-__INT_MAX__-1)
#define INT_MAX __INT_MAX__
#endif
#if !defined(UINT_MAX)
#define UINT_MAX (INT_MAX * 2U + 1)
#endif
#if !defined(LONG_MIN)
#ifndef __LONG_MAX__
#define __LONG_MAX__ 2147483647L
#endif
#define LONG_MIN (-__LONG_MAX__-1)
#define LONG_MAX __LONG_MAX__
#endif
#if !defined(ULONG_MAX)
#define ULONG_MAX (LONG_MAX * 2UL + 1)
#endif
#if !defined(LLONG_MIN)
#ifndef __LONG_LONG_MAX__
#define __LONG_LONG_MAX__ 9223372036854775807LL
#endif
#define LLONG_MIN (-__LONG_LONG_MAX__-1LL)
#define LLONG_MAX __LONG_LONG_MAX__
#endif
#if !defined(ULLONG_MAX)
#define ULLONG_MAX (LLONG_MAX * 2ULL + 1ULL)
#endif
#else
#include_next <limits.h>
#endif

#ifdef __cplusplus
}
#endif

#endif
