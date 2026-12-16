#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include <sys/time.h>
#include <ohos_errno.h>
#include "queue_adapter.h"
#include "service.h"
#include "utils_hsm.h"

#define HSM_ENABLE_TRACE 1
static pthread_key_t g_localKey = -1;
static pthread_once_t g_localKeyOnce = PTHREAD_ONCE_INIT;

struct Hsm {
	pthread_t            threadId;
	pthread_mutex_t      mtx;
	const HsmStateProc   *stateProc;          //  point to the array of state proc
	uint32_t             maxState;            //  Max size of state array: so we don't go off the end!
	const HsmEventMap    *eventMap;           //  point to the array of event map
	uint32_t             maxEventMap;         //  number of event maps
	void                 *userData;           //  user data
	uint32_t             eventCnt;            //  count events
	HsmState             currState;           //  SM state
	HsmState             newState;            //  SM next state
	HsmState             prevState;           //  SM last state
	uint64_t             stateEnterTime;      //  State enter time in ms
	int                  status;              //  SM status
	int                  periodic;            //  Periodic invoke process under specific state
	int                  maxStayTime;         //  Max stay time in specific state
	HsmState             nextState;           //  Auto change to nextState when maxStayTime was set and timeout
	HsmInitFunc          initFunc;            //  SM initial function
	MQueueId             queueId;             //  Event queue id
	bool                 stateChange;         //  Change state
	bool                 stateRestart;        //  Restart the state
	bool                 pause;               //  Pause state
#if HSM_ENABLE_TRACE
	bool                 enableTrace;         //  Enable trace
#endif
};

static uint64_t GetCurrentMs(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static HsmState HsmNextState(Hsm *sm, HsmEvent *ev)
{
	if (ev->eventId == HSM_EV_PERIODIC)
		return sm->currState;
	else if (ev->eventId == HSM_EV_TIMEOUT)
		return sm->nextState;
	for (uint32_t i = 0; i < sm->maxEventMap; i++) {
		if (sm->eventMap[i].currState == sm->currState && sm->eventMap[i].eventId == ev->eventId)
			return sm->eventMap[i].nextState;
	}
	return HSM_ST_UNKNOWN;
}

static int HsmStateAuto(Hsm *sm, HsmState nextState)
{
	HsmState newState = nextState;

	switch (newState) {
	case HSM_ST_IGNORE:
		break;
	case HSM_ST_RESTART:
		sm->stateRestart = true;
		sm->stateChange = false;
		sm->status = HSM_RC_STATE_RESTART;
		break;
	case HSM_ST_PREVIOUS:
		newState = sm->prevState;
		// fallthrough
	default:
		sm->newState = newState;
		sm->stateRestart = false;
		sm->stateChange = true;
		sm->status = HSM_RC_STATE_CHANGE;
		break;
	}

	return sm->status;
}

static void HsmDebugTrace(Hsm *sm, int16_t eventId)
{
#if HSM_ENABLE_TRACE
	if (!sm->enableTrace)
		return;
	const HsmStateProc *st = sm->stateProc;
	if (eventId == HSM_EV_ENTER || eventId == HSM_EV_INIT) {
		if (st[sm->currState].name)
			printf("Enter %s at time %lld\r\n", st[sm->currState].name, sm->stateEnterTime);
		else
			printf("Enter State[%d] at time %lld\r\n", sm->currState, sm->stateEnterTime);
	} else if (eventId == HSM_EV_EXIT) {
		if (st[sm->currState].name)
			printf("Exit %s\r\n", st[sm->currState].name);
		else
			printf("Exit State[%d]\r\n", sm->currState);
	} else {
		if (st[sm->currState].name)
			printf("%s: Process event %d\r\n", st[sm->currState].name, eventId);
		else
			printf("State[%d]: Process event %d\r\n", sm->currState, eventId);
	}
#endif
}

static int HsmProcess(Hsm *sm, HsmEvent *ev)
{
	if (sm->pause == true) {
		sm->status = HSM_RC_PAUSED;
		return sm->status;
	}

	HsmState nextState = HsmNextState(sm, ev);
	if (nextState == HSM_ST_UNKNOWN)
		return HSM_RC_ERROR;
	HsmStateAuto(sm, nextState);

	const HsmStateProc *st = sm->stateProc;
	if (sm->stateRestart == true) {
		HsmEvent e = { .eventId = HSM_EV_ENTER, .len = 0, .data = NULL };
		if (st[sm->currState].enter) {
			st[sm->currState].enter(sm, &e);
		}
		sm->stateEnterTime = GetCurrentMs();
		sm->stateRestart = false;
		sm->stateChange = false;
		HsmDebugTrace(sm, e.eventId);
	}

	sm->eventCnt += 1U;
	if (st[sm->currState].process)
		sm->status = st[sm->currState].process(sm, ev);
	else
		sm->status = HSM_RC_OK;
	HsmDebugTrace(sm, ev->eventId);
	if ((sm->stateChange == true) && (sm->currState != sm->newState)) {
		HsmEvent e = { .eventId = HSM_EV_EXIT, .len = 0, .data = NULL };
		if (st[sm->currState].exit)
			st[sm->currState].exit(sm, &e);
		HsmDebugTrace(sm, e.eventId);
		sm->periodic = -1;
		sm->maxStayTime = -1;
		sm->prevState = sm->currState;
		sm->currState = sm->newState;
		e.eventId = HSM_EV_ENTER;
		if (st[sm->currState].enter)
			st[sm->currState].enter(sm, &e);
		sm->stateEnterTime = GetCurrentMs();
		sm->stateChange = false;
		sm->status = HSM_RC_STATE_CHANGE;
		HsmDebugTrace(sm, e.eventId);
	}
	return sm->status;
}

static void *HsmTaskEntry(void *argv)
{
	pthread_setspecific(g_localKey, HsmTaskEntry);
	Hsm *sm = (Hsm *)argv;
	if (sm->initFunc == NULL) {
		sm->currState = (HsmState)0;
		sm->newState = sm->currState;
		sm->prevState = sm->currState;
	} else {
		sm->currState = sm->initFunc(sm);
		sm->newState = sm->currState;
		sm->prevState = sm->currState;
	}

	if (sm->currState < sm->maxState) {
		HsmEvent e = { .eventId = HSM_EV_INIT, .len = 0, .data = NULL };
		if (sm->stateProc[sm->currState].enter)
			sm->status = sm->stateProc[sm->currState].enter(sm, &e);
		else
			sm->status = HSM_RC_OK;
		sm->stateEnterTime = GetCurrentMs();
		HsmDebugTrace(sm, e.eventId);
	} else {
		sm->status = HSM_RC_SC_ERROR;
	}
	sm->stateChange = false;

	while (1) {
		HsmEvent ev;
		memset(&ev, 0, sizeof(ev));
		int timeout = -1;
		if (sm->periodic > 0)
			timeout = sm->periodic;
		if (sm->maxStayTime > 0) {
			int elapsed = (int)(GetCurrentMs() - sm->stateEnterTime);
			int delayRemain;
			if (sm->maxStayTime > elapsed)
				delayRemain = sm->maxStayTime - elapsed;
			else
				delayRemain = 0;
			if (timeout == -1)
				timeout = delayRemain;
			else if (delayRemain < timeout)
				timeout = delayRemain;
		}
		if (timeout == 0) {
			ev.eventId = HSM_EV_TIMEOUT;
		} else {
			if (QUEUE_Pop(sm->queueId, &ev, 0, timeout) == EC_TIMEOUT) {
				int elapsed = (int)(GetCurrentMs() - sm->stateEnterTime);
				if (sm->maxStayTime > 0 && elapsed >= sm->maxStayTime)
					ev.eventId = HSM_EV_TIMEOUT;
				else
					ev.eventId = HSM_EV_PERIODIC;
			}
		}
		if (ev.eventId == HSM_EV_QUIT)
			break;
		pthread_mutex_lock(&sm->mtx);
		HsmProcess(sm, &ev);
		pthread_mutex_unlock(&sm->mtx);
		if (ev.len > 0)
			free(ev.data);
	}

	return NULL;
}

static void KeyCreate(void)
{
	(void) pthread_key_create(&g_localKey, NULL);
}

Hsm *HsmCreate(const HsmConfig *config)
{
	if (!config || !config->maxState || !config->stateProc || !config->maxEventMap || !config->eventMap)
		return NULL;
	Hsm *sm = malloc(sizeof(Hsm));
	if (sm == NULL)
		return NULL;
	MQueueId queueId = (MQueueId)QUEUE_Create(NULL, sizeof(HsmEvent), config->eventQueueSize);
	if (queueId == NULL) {
		free(sm);
		return NULL;
	}
	memset(sm, 0, sizeof(Hsm));
	sm->stateProc = config->stateProc;
	sm->eventMap = config->eventMap;
	sm->maxState = config->maxState;
	sm->maxEventMap = config->maxEventMap;
	sm->initFunc = config->initFunc;
	sm->queueId = queueId;
	sm->eventCnt = 0;
	sm->userData = config->userData;
	pthread_mutex_init(&sm->mtx, NULL);
	(void)pthread_once(&g_localKeyOnce, KeyCreate);
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, config->stackSize);
#ifdef __HCRTOS__
	struct sched_param sched = { .sched_priority = config->priority };
	pthread_attr_setschedparam(&attr, &sched);
#endif
	int err = pthread_create(&sm->threadId, &attr, HsmTaskEntry, (void *)sm);
	if (err) {
		pthread_mutex_destroy(&sm->mtx);
		free(sm);
		QUEUE_Destroy(queueId);
		return NULL;
	}
	return sm;
}

int HsmSetPeriodic(Hsm *sm, int periodicInMs)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	sm->periodic = periodicInMs;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return HSM_RC_OK;
}

int HsmSetMaxStayTime(Hsm *sm, int maxStayTime, HsmState nextState)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	sm->maxStayTime = maxStayTime;
	sm->nextState = nextState;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return HSM_RC_OK;
}

int HsmChangeState(Hsm *sm, HsmState state)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	if (state < sm->maxState) {
		sm->newState = state;
		sm->stateChange = true;
		sm->status = HSM_RC_STATE_CHANGE;
	} else {
		sm->status = HSM_RC_SC_ERROR;
	}
	int ret = sm->status;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return ret;
}

int HsmRestartState(Hsm *sm)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	const HsmStateProc *st = sm->stateProc;
	HsmEvent e = { .eventId = HSM_EV_ENTER, .len = 0, .data = NULL };
	if (st[sm->currState].enter)
		st[sm->currState].enter(sm, &e);
	sm->stateChange = false;
	sm->stateEnterTime = GetCurrentMs();
	sm->status = HSM_RC_STATE_RESTART;
	HsmDebugTrace(sm, e.eventId);
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return HSM_RC_STATE_RESTART;
}

int HsmPause(Hsm *sm)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	const HsmStateProc *st = sm->stateProc;
	if (sm->pause == false) {
		HsmEvent e = { .eventId = HSM_EV_EXIT, .len = 0, .data = NULL };
		if (st[sm->currState].exit)
			st[sm->currState].exit(sm, &e);
		sm->pause = true;
		sm->status = HSM_RC_PAUSED;
		HsmDebugTrace(sm, e.eventId);
	}
	int ret = sm->status;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return ret;
}

int HsmResume(Hsm *sm)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	const HsmStateProc *st = sm->stateProc;
	if (sm->pause == true) {
		HsmEvent e = { .eventId = HSM_EV_ENTER, .len = 0, .data = NULL };
		if (st[sm->currState].enter)
			st[sm->currState].enter(sm, &e);
		sm->stateEnterTime = GetCurrentMs();
		sm->pause = false;
		sm->status = HSM_RC_OK;
		HsmDebugTrace(sm, e.eventId);
	}
	int ret = sm->status;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return ret;
}

int HsmReset(Hsm *sm)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	bool inHsmTask = pthread_getspecific(g_localKey) == (void *)HsmTaskEntry;
	if (!inHsmTask)
		pthread_mutex_lock(&sm->mtx);
	if (sm->initFunc == NULL) {
		sm->currState = (HsmState)0;
		sm->newState = sm->currState;
		sm->prevState = sm->currState;
	} else {
		sm->currState = sm->initFunc(sm);
		sm->newState = sm->currState;
		sm->prevState = sm->currState;
	}

	if (sm->currState < sm->maxState) {
		const HsmStateProc *st = sm->stateProc;
		HsmEvent e = { .eventId = HSM_EV_INIT, .len = 0, .data = NULL };
		if (st[sm->currState].enter)
			sm->status = st[sm->currState].enter(sm, &e);
		else
			sm->status = HSM_RC_OK;
		sm->stateEnterTime = GetCurrentMs();
		HsmDebugTrace(sm, e.eventId);
	} else {
		sm->status = HSM_RC_SC_ERROR;
	}
	sm->stateChange = false;
	int ret = sm->status;
	if (!inHsmTask)
		pthread_mutex_unlock(&sm->mtx);
	return ret;
}

void *HsmGetUserData(const Hsm *sm)
{
	return (sm == NULL) ? NULL : sm->userData;
}

HsmState HsmGetState(const Hsm *sm)
{
	return (sm == NULL) ? 0U : sm->currState;
}

HsmState HsmGetPrevState(const Hsm *sm)
{
	return (sm == NULL) ? 0U : sm->prevState;
}

int HsmSendEvent(Hsm *sm, HsmEvent *ev)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	QUEUE_Put(sm->queueId, ev, 0, 0);
	return HSM_RC_OK;
}

int HsmSendEventId(Hsm *sm, int16_t eventId)
{
	HsmEvent ev = { .eventId = eventId, .len = 0, .data = NULL };
	return HsmSendEvent(sm, &ev);
}

int HsmExitAndDestroy(Hsm *sm)
{
	if (sm == NULL)
		return HSM_RC_ERROR;
	HsmSendEventId(sm, HSM_EV_QUIT);
	pthread_join(sm->threadId, NULL);
	pthread_mutex_destroy(&sm->mtx);
	QUEUE_Destroy(sm->queueId);
	free(sm);
	return HSM_RC_OK;
}

int HsmEnableTrace(Hsm *sm, bool onOff)
{
#if HSM_ENABLE_TRACE
	if (sm)
		sm->enableTrace = onOff;
	return HSM_RC_OK;
#endif
}

void HsmLock(Hsm *sm)
{
	pthread_mutex_lock(&sm->mtx);
}

void HsmUnLock(Hsm *sm)
{
	pthread_mutex_unlock(&sm->mtx);
}

#if 0
#include <kernel/lib/console.h>

enum {
	TEST_ST0,
	TEST_ST1,
	TEST_ST2,
	TEST_ST3,
	TEST_ST4,
};

enum {
	TEST_EV0,
	TEST_EV1,
	TEST_EV2,
	TEST_EV3,
	TEST_EV4,
};

static int s0_enter(Hsm *sm, HsmEvent *ev);
static int s0_process(Hsm *sm, HsmEvent *ev);
static int s0_exit(Hsm *sm, HsmEvent *ev);

static int s1_enter(Hsm *sm, HsmEvent *ev);
static int s1_process(Hsm *sm, HsmEvent *ev);
static int s1_exit(Hsm *sm, HsmEvent *ev);

static int s2_enter(Hsm *sm, HsmEvent *ev);
static int s2_process(Hsm *sm, HsmEvent *ev);
static int s2_exit(Hsm *sm, HsmEvent *ev);

static int s3_enter(Hsm *sm, HsmEvent *ev);
static int s3_process(Hsm *sm, HsmEvent *ev);
static int s3_exit(Hsm *sm, HsmEvent *ev);

static int s4_enter(Hsm *sm, HsmEvent *ev);
static int s4_process(Hsm *sm, HsmEvent *ev);
static int s4_exit(Hsm *sm, HsmEvent *ev);

static int s0_enter(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s0_process(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s0_exit(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}

static int s1_enter(Hsm *sm, HsmEvent *ev)
{
	HsmSetPeriodic(sm, 1000);
	return HSM_RC_OK;
}
static int s1_process(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s1_exit(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}

static int s2_enter(Hsm *sm, HsmEvent *ev)
{
	HsmSetMaxStayTime(sm, 10000, TEST_ST0);
	return HSM_RC_OK;
}
static int s2_process(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s2_exit(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s3_enter(Hsm *sm, HsmEvent *ev)
{
	HsmSetPeriodic(sm, 1000);
	HsmSetMaxStayTime(sm, 10000, TEST_ST0);
	return HSM_RC_OK;
}
static int s3_process(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s3_exit(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s4_enter(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s4_process(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}
static int s4_exit(Hsm *sm, HsmEvent *ev)
{
	return HSM_RC_OK;
}

#define ARRAY_SIZE(n) (sizeof(n)/sizeof(n[0]))

static const HsmStateProc states[] = {
	[TEST_ST0] = { s0_enter,   s0_process,     s0_exit,    "S0" },
	[TEST_ST1] = { s1_enter,   s1_process,     s1_exit,    "S1" },
	[TEST_ST2] = { s2_enter,   s2_process,     s2_exit,    "S2" },
	[TEST_ST3] = { s3_enter,   s3_process,     s3_exit,    "S3" },
	[TEST_ST4] = { s4_enter,   s4_process,     s4_exit,    "S4" },
};

static unsigned int maxStates = ARRAY_SIZE(states);

static const HsmEventMap eventMaps[] = {
	{TEST_ST0,           TEST_EV0,              HSM_ST_IGNORE},
	{TEST_ST0,           TEST_EV1,              TEST_ST1},
	{TEST_ST0,           TEST_EV2,              TEST_ST2},
	{TEST_ST0,           TEST_EV3,              TEST_ST3},
	{TEST_ST0,           TEST_EV4,              TEST_ST4},

	{TEST_ST1,           TEST_EV0,              TEST_ST0},
	{TEST_ST1,           TEST_EV1,              HSM_ST_IGNORE},
	{TEST_ST1,           TEST_EV2,              TEST_ST2},
	{TEST_ST1,           TEST_EV3,              TEST_ST3},
	{TEST_ST1,           TEST_EV4,              TEST_ST4},

	{TEST_ST2,           TEST_EV0,              TEST_ST0},
	{TEST_ST2,           TEST_EV1,              TEST_ST1},
	{TEST_ST2,           TEST_EV2,              HSM_ST_IGNORE},
	{TEST_ST2,           TEST_EV3,              TEST_ST3},
	{TEST_ST2,           TEST_EV4,              TEST_ST4},

	{TEST_ST3,           TEST_EV0,              TEST_ST0},
	{TEST_ST3,           TEST_EV1,              TEST_ST1},
	{TEST_ST3,           TEST_EV2,              TEST_ST2},
	{TEST_ST3,           TEST_EV3,              HSM_ST_RESTART},
	{TEST_ST3,           TEST_EV4,              TEST_ST4},

	{TEST_ST4,           TEST_EV0,              TEST_ST0},
	{TEST_ST4,           TEST_EV1,              TEST_ST1},
	{TEST_ST4,           TEST_EV2,              TEST_ST2},
	{TEST_ST4,           TEST_EV3,              TEST_ST3},
	{TEST_ST4,           TEST_EV4,              HSM_ST_IGNORE},
};

static unsigned int maxEventMaps = ARRAY_SIZE(eventMaps);

static HsmState state_start(Hsm *sm)
{
	printf("%s()\r\n", __func__);
	return TEST_ST0;
}

static int TestHsmMain(int argc, char *argv[])
{
	const HsmConfig config = {
		.stateProc = states,
		.maxState = maxStates,
		.eventMap = eventMaps,
		.maxEventMap = maxEventMaps,
		.initFunc = state_start,
		.userData = NULL,
		.eventQueueSize = 20,
		.stackSize = 0x800,
		.priority = PRI_NORMAL,
	};

	Hsm *sm = HsmCreate(&config);
	HsmEnableTrace(sm, true);

	while (1) {
		int ch = getchar();
		if (ch == 'q') {
			HsmExitAndDestroy(sm);
			break;
		}
		if (ch == '\r' || ch == '\n')
			continue;
		unsigned int eventId = ch - '0';
		HsmSendEventId(sm, eventId);
	}

	return 0;
}
CONSOLE_CMD(hsm, NULL, TestHsmMain, CONSOLE_CMD_MODE_SELF, "hsm entry")
#endif
