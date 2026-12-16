/****************************************************************************
 * include/sys/utsname.h
 *
 * Minimal uname() implementation for HCRTOS environments.
 *
 ****************************************************************************/

#pragma once

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

struct utsname {
  char sysname[32];
  char nodename[32];
  char release[32];
  char version[32];
  char machine[32];
};

static inline int uname(struct utsname* buf) {
  if (!buf) return -1;
  const char unknown[] = "hcrtos";
  const char version[] = "1.0";
  const char machine[] = "rtos";
  strncpy(buf->sysname, unknown, sizeof(buf->sysname));
  strncpy(buf->nodename, unknown, sizeof(buf->nodename));
  strncpy(buf->release, version, sizeof(buf->release));
  strncpy(buf->version, version, sizeof(buf->version));
  strncpy(buf->machine, machine, sizeof(buf->machine));
  buf->sysname[sizeof(buf->sysname) - 1] = '\0';
  buf->nodename[sizeof(buf->nodename) - 1] = '\0';
  buf->release[sizeof(buf->release) - 1] = '\0';
  buf->version[sizeof(buf->version) - 1] = '\0';
  buf->machine[sizeof(buf->machine) - 1] = '\0';
  return 0;
}

#ifdef __cplusplus
}
#endif

