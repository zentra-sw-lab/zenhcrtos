#ifndef __HSVC_HSM_H__
#define __HSVC_HSM_H__

struct Hsm;
typedef uint16_t   HsmState;
typedef struct Hsm Hsm;

#pragma pack(1)
typedef struct HsmEvent HsmEvent;
struct HsmEvent {
	int16_t eventId;
	int16_t len;
	void *data;
};
#pragma pack()

enum {
	HSM_RC_OK,              //  State machine is running well
	HSM_RC_PAUSED,          //  State machine is paused
	HSM_RC_NO_STATE_CHANGE, //  State machine did not change states
	HSM_RC_STATE_CHANGE,    //  State machine changed states
	HSM_RC_STATE_RESTART,   //  State machine state restart
	HSM_RC_ERROR,           //  State machine error
	HSM_RC_SC_ERROR,        //  State machine state count error
	HSM_RC_EC_ERROR,        //  State machine event count error
};

#define HSM_EV_INIT             (int16_t)(-1)
#define HSM_EV_ENTER            (int16_t)(-2)
#define HSM_EV_EXIT             (int16_t)(-3)
#define HSM_EV_PERIODIC         (int16_t)(-4)
#define HSM_EV_TIMEOUT          (int16_t)(-5)
#define HSM_EV_QUIT             (int16_t)(-6)

#define HSM_ST_IGNORE   (HsmState)0xF000
#define HSM_ST_RESTART  (HsmState)0xF001
#define HSM_ST_PREVIOUS (HsmState)0xF002
#define HSM_ST_UNKNOWN  (HsmState)0xF003

typedef int (*HsmStateFunc)(Hsm* sm, HsmEvent *ev);
typedef HsmState  (*HsmInitFunc)(Hsm* sm);

typedef struct {
	HsmStateFunc      enter;     //  Enter function
	HsmStateFunc      process;   //  Processing function
	HsmStateFunc      exit;      //  Exit function
	const char*       name;      //  State name
} HsmStateProc;

typedef struct {
        HsmState currState;
	int16_t  eventId;
        HsmState nextState;
} HsmEventMap;

typedef struct {
	const HsmStateProc *stateProc;
	uint32_t           maxState;
	const HsmEventMap  *eventMap;
	uint32_t           maxEventMap;
	HsmInitFunc        initFunc;
	void               *userData;
	uint32_t           eventQueueSize;   // State machine event queue size
	uint16_t           stackSize;        // State machine task stack size
	uint8_t            priority;         // State machine task run priority
} HsmConfig;

Hsm *HsmCreate(const HsmConfig *config);
void *HsmGetUserData(const Hsm *sm);
int HsmSendEvent(Hsm *sm, HsmEvent *ev);
int HsmSendEventId(Hsm *sm, int16_t eventId);
int HsmExitAndDestroy(Hsm *sm);
int HsmSetPeriodic(Hsm *sm, int periodicInMs);
int HsmSetMaxStayTime(Hsm *sm, int maxStayTime, HsmState nextState);
int HsmChangeState(Hsm *sm, HsmState state);
int HsmRestartState(Hsm *sm);
int HsmReset(Hsm *sm);
int HsmPause(Hsm *sm);
int HsmResume(Hsm *sm);
int HsmEnableTrace(Hsm *sm, bool onOff);
void HsmLock(Hsm *sm);
void HsmUnLock(Hsm *sm);
HsmState HsmGetState(const Hsm *sm);
HsmState HsmGetPrevState(const Hsm *sm);

#endif
