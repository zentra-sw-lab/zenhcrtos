#ifdef _WIN32
	#include <stdlib.h>
#endif

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ohos_errno.h>
#include "common.h"
#include "session.h"
#include "memory_adapter.h"
#include "utils_list.h"
#include <log.h>
#include "thread_adapter.h"

#undef LOG_TAG
#undef LOG_DOMAIN
#define LOG_TAG "Samgr"
#define LOG_DOMAIN 0xD001800

typedef struct Session Session;
typedef struct OneBinder OneBinder;

static MutexId g_mtx;
static struct UTILS_DL_LIST g_sessionList;
static int32_t g_sessionId = 1;

struct OneBinder {
	UTILS_DL_LIST list;
	void (*OnSessionClosed)(int32_t sessionId, void *cookie);
	void *cookie;
	char *name;
};

struct Session {
	UTILS_DL_LIST list;
	UTILS_DL_LIST binders;
	int32_t sessionId;
	char *name;
};

static MutexId SAMGR_GetMutex(void)
{
	if (g_mtx == NULL) {
		g_mtx = MUTEX_InitValue();
		UtilsListInit(&g_sessionList);
	}
	return g_mtx;
}

static bool IsSessionNameExists(const char *name)
{
	Session *node = NULL;
	Session *next = NULL;
	
	if (name == NULL) {
		return false;
	}

	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		if (node->name != NULL && strcmp(node->name, name) == 0) {
			return true;
		}
	}
	return false;
}

int32_t SAMGR_CreateSession(const char *fmt, ...)
{
	MutexId mtx;
	int32_t id = INVALID_SESSION_ID;
	Session *s = SAMGR_Malloc(sizeof(Session));
	char *name = NULL;
	va_list args;

	if (!s) {
		return EC_NOMEMORY;
	}

	if (fmt != NULL) {
		va_start(args, fmt);
		if (vasprintf(&name, fmt, args) == -1)
			name = NULL;
		va_end(args);
		
		mtx = SAMGR_GetMutex();
		MUTEX_Lock(mtx);
		if (IsSessionNameExists(name)) {
			MUTEX_Unlock(mtx);
			SAMGR_Free(name);
			SAMGR_Free(s);
			return EC_INVALID;
		}
		MUTEX_Unlock(mtx);
	}

	id = g_sessionId++;
	if (g_sessionId < 0)
		g_sessionId = 1;

	UtilsListInit(&s->list);
	UtilsListInit(&s->binders);
	s->sessionId = id;
	s->name = name;

	mtx = SAMGR_GetMutex();
	MUTEX_Lock(mtx);
	UtilsListTailInsert(&g_sessionList, &s->list);
	MUTEX_Unlock(mtx);

	return id;
}

int32_t SAMGR_CloseSession(int32_t sessionId)
{
	Session *node = NULL;
	Session *next = NULL;
	Session *s = NULL;
	OneBinder *bnode = NULL;
	OneBinder *bnext = NULL;
	MutexId mtx = SAMGR_GetMutex();

	MUTEX_Lock(mtx);
	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		if (node->sessionId == sessionId) {
			s = node;
			UtilsListDelete(&s->list);
			break;
		}
	}
	MUTEX_Unlock(mtx);

	if (s == NULL)
		return EC_INVALID;

	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(bnode, bnext, &s->binders, OneBinder, list) {
		UtilsListDelete(&bnode->list);
		if (bnode->OnSessionClosed != NULL) {
			bnode->OnSessionClosed(s->sessionId, bnode->cookie);
		}
		if (bnode->name != NULL) {
			SAMGR_Free(bnode->name);
		}
		SAMGR_Free(bnode);
	}
	
	if (s->name != NULL) {
		SAMGR_Free(s->name);
	}

	SAMGR_Free(s);

	return EC_SUCCESS;
}

int32_t SAMGR_AddSessionBinder(int32_t sessionId, Binder *binder, const char *fmt, ...)
{
	Session *node = NULL;
	Session *next = NULL;
	Session *s = NULL;
	MutexId mtx = SAMGR_GetMutex();
	char *name = NULL;
	va_list args;
	OneBinder *b;

	if (binder == NULL) {
		return EC_INVALID;
	}

	MUTEX_Lock(mtx);
	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		if (node->sessionId == sessionId) {
			s = node;
			break;
		}
	}
	MUTEX_Unlock(mtx);

	if (s == NULL) {
		return EC_INVALID;
	}

	b = SAMGR_Malloc(sizeof(OneBinder));
	if (b == NULL) {
		return EC_NOMEMORY;
	}

	if (fmt != NULL) {
		va_start(args, fmt);
		if (vasprintf(&name, fmt, args) == -1)
			name = NULL;
		va_end(args);
	}

	UtilsListInit(&b->list);
	b->name = name;
	b->OnSessionClosed = binder->OnSessionClosed;
	b->cookie = binder->cookie;

	MUTEX_Lock(mtx);
	UtilsListHeadInsert(&s->binders, &b->list);
	MUTEX_Unlock(mtx);

	return EC_SUCCESS;
}

int32_t SAMGR_RemoveSessionBinder(int32_t sessionId, Binder *binder)
{
	Session *node = NULL;
	Session *next = NULL;
	Session *s = NULL;
	OneBinder *bnode = NULL;
	OneBinder *bnext = NULL;
	OneBinder *b = NULL;
	MutexId mtx = SAMGR_GetMutex();

	if (binder == NULL) {
		return EC_INVALID;
	}

	MUTEX_Lock(mtx);
	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		if (node->sessionId == sessionId) {
			s = node;
			break;
		}
	}

	if (s == NULL) {
		MUTEX_Unlock(mtx);
		return EC_INVALID;
	}

	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(bnode, bnext, &s->binders, OneBinder, list) {
		if (bnode->OnSessionClosed == binder->OnSessionClosed && bnode->cookie == binder->cookie) {
			b = bnode;
			UtilsListDelete(&b->list);
			break;
		}
	}
	MUTEX_Unlock(mtx);

	if (b != NULL) {
		if (b->OnSessionClosed != NULL) {
			b->OnSessionClosed(s->sessionId, b->cookie);
		}
		if (b->name != NULL) {
			SAMGR_Free(b->name);
		}
		SAMGR_Free(b);
		return EC_SUCCESS;
	}

	return EC_INVALID;
}

int32_t SAMGR_GetSession(const char *name)
{
	Session *node = NULL;
	Session *next = NULL;
	MutexId mtx = SAMGR_GetMutex();
	int32_t sessionId = INVALID_SESSION_ID;

	if (name == NULL) {
		return INVALID_SESSION_ID;
	}

	MUTEX_Lock(mtx);
	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		if (node->name != NULL && strcmp(node->name, name) == 0) {
			sessionId = node->sessionId;
			break;
		}
	}
	MUTEX_Unlock(mtx);

	return sessionId;
}

int32_t SAMGR_CloseAllSessions(void)
{
	Session *node = NULL;
	Session *next = NULL;
	Session *s = NULL;
	OneBinder *bnode = NULL;
	OneBinder *bnext = NULL;
	MutexId mtx = SAMGR_GetMutex();

	MUTEX_Lock(mtx);
	UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(node, next, &g_sessionList, Session, list) {
		s = node;
		UtilsListDelete(&s->list);

		UTILS_DL_LIST_FOR_EACH_ENTRY_SAFE(bnode, bnext, &s->binders, OneBinder, list) {
			UtilsListDelete(&bnode->list);
			if (bnode->OnSessionClosed != NULL) {
				bnode->OnSessionClosed(s->sessionId, bnode->cookie);
			}
			if (bnode->name != NULL) {
				SAMGR_Free(bnode->name);
			}
			SAMGR_Free(bnode);
		}

		if (s->name != NULL) {
			SAMGR_Free(s->name);
		}

		SAMGR_Free(s);
	}
	MUTEX_Unlock(mtx);

	return EC_SUCCESS;
}
