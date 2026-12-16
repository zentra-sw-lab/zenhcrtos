#ifndef LITE_SESSION_H
#define LITE_SESSION_H

#include "stdint.h"

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

#define INVALID_SESSION_ID (-1)

typedef struct Binder Binder;

struct Binder {
	void (*OnSessionClosed)(int32_t sessionId, void *cookie);
	void *cookie;
};

int32_t SAMGR_CreateSession(const char *fmt_name, ...);
int32_t SAMGR_CloseSession(int32_t sessionId);
int32_t SAMGR_AddSessionBinder(int32_t sessionId, Binder *binder, const char *fmt_name, ...);
int32_t SAMGR_RemoveSessionBinder(int32_t sessionId, Binder *binder);
int32_t SAMGR_GetSession(const char *name);
int32_t SAMGR_CloseAllSessions(void);

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif
