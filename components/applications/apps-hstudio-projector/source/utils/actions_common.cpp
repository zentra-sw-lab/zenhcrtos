#include <cstdlib>
#include <cstring>
#include <hsvc/hsvc_api.hpp>
#include "actions_common.hpp"
#include <eez-flow.h>

extern "C" {

#include <stdio.h>
#include <errno.h>
#include <stdarg.h>
#include <ctype.h>
#include <time.h>
#include <stdlib.h>
#include <pthread.h>
#include <samgr/session.h>
#include <samgr/utils_hlist.h>

extern int16_t g_currentScreen;
extern int16_t g_screenStack[];
extern unsigned g_screenStackPosition;
extern void ui_user_event_write(uint32_t key, bool dont_wait);

static pthread_mutex_t g_Mtx = PTHREAD_MUTEX_INITIALIZER;
static HLIST_HEAD(g_List);

#define MAX_USER_EVENT_COUNT 4
typedef struct EventBuf {
	uint32_t buf[MAX_USER_EVENT_COUNT];
	unsigned char rd;
	unsigned char wr;
	unsigned char count;
} EventBuf;

typedef struct SessionMgr {
	struct hlist_head list;
	int32_t sessionId;
	unsigned int sessionOwner;
	unsigned int sessionUser;
	unsigned int sessionTaker;
	EventBuf *eventBuf;
} SessionMgr;

typedef struct PopupTimerContext {
	int32_t obj_id;
	uint32_t user_event;
} PopupTimerContext;

static SessionMgr *find_session_mgr(int32_t session_id)
{
	SessionMgr *item, *next;
	SessionMgr *sessionMgr = NULL;

	pthread_mutex_lock(&g_Mtx);
	hlist_for_each_entry_safe(item, next, &g_List, list) {
		if (item->sessionId == session_id) {
			sessionMgr = item;
			break;
		}
	}
	pthread_mutex_unlock(&g_Mtx);

	return sessionMgr;
}

int action_transfer_session(int32_t session_id, unsigned int screen_id)
{
	SessionMgr *sessionMgr = find_session_mgr(session_id);
	if (sessionMgr) {
		sessionMgr->sessionTaker = screen_id;
		return 0;
	}
	return -EINVAL;
}

void action_transfer_session_all(unsigned int screen_id)
{
	SessionMgr *item, *next;
	SessionMgr *sessionMgr = NULL;
	unsigned int sessionTaker = action_get_current_screen_id();

	pthread_mutex_lock(&g_Mtx);
	hlist_for_each_entry_safe(item, next, &g_List, list) {
		if (item->sessionTaker == sessionTaker || item->sessionOwner == sessionTaker || item->sessionUser == sessionTaker) {
			item->sessionTaker = screen_id;
		}
	}
	pthread_mutex_unlock(&g_Mtx);
}

int action_reuse_session(int32_t session_id)
{
	SessionMgr *sessionMgr = find_session_mgr(session_id);
	if (sessionMgr) {
		sessionMgr->sessionUser = action_get_current_screen_id();
		return 0;
	}
	return -EINVAL;
}

int action_return_session(int32_t session_id)
{
	SessionMgr *sessionMgr = find_session_mgr(session_id);
	if (sessionMgr) {
		sessionMgr->sessionUser = sessionMgr->sessionOwner;
		return 0;
	}

	return -EINVAL;
}

int action_register_session(int32_t session_id)
{
	SessionMgr *sessionMgr = (SessionMgr *)::malloc(sizeof(SessionMgr));
	if (!sessionMgr)
		return -ENOMEM;

	INIT_HLIST_HEAD(&sessionMgr->list);
	sessionMgr->eventBuf = NULL;
	sessionMgr->sessionId = session_id;
	sessionMgr->sessionTaker =
	sessionMgr->sessionOwner = 
	sessionMgr->sessionUser = action_get_current_screen_id();
	pthread_mutex_lock(&g_Mtx);
	hlist_add(&sessionMgr->list, &g_List);
	pthread_mutex_unlock(&g_Mtx);
	return 0;
}

void action_cleanup_session(void)
{
	SessionMgr *item, *next;
	int currentScreen = action_get_current_screen_id();

restart:
	pthread_mutex_lock(&g_Mtx);
	hlist_for_each_entry_safe(item, next, &g_List, list) {
		if (item->sessionTaker != currentScreen && item->sessionOwner != currentScreen && item->sessionUser != currentScreen) {
			hlist_del(&item->list);
			pthread_mutex_unlock(&g_Mtx);
			SAMGR_CloseSession(item->sessionId);
			if (item->eventBuf)
				free(item->eventBuf);
			free(item);
			goto restart;
		}
	}
	pthread_mutex_unlock(&g_Mtx);
}

static EventBuf *event_buf_init(void)
{
	EventBuf *eventBuf = (EventBuf *)::malloc(sizeof(EventBuf));
	if (eventBuf)
		::memset(eventBuf , 0, sizeof(EventBuf));
	return eventBuf;
}

static void event_buf_push(EventBuf *eventBuf, uint32_t event)
{
	if (eventBuf->count == MAX_USER_EVENT_COUNT)
		return;
	eventBuf->buf[eventBuf->wr] = event;
	eventBuf->wr = (eventBuf->wr + 1) % MAX_USER_EVENT_COUNT;
	eventBuf->count++;
}

static uint32_t event_buf_pop(EventBuf *eventBuf)
{
	if (eventBuf->count == 0)
		return 0;
	uint32_t event = eventBuf->buf[eventBuf->rd];
	eventBuf->rd = (eventBuf->rd + 1) % MAX_USER_EVENT_COUNT;
	eventBuf->count--;
	return event;
}

static void action_user_event_push(unsigned int screen_id, uint32_t event)
{
	SessionMgr *item, *next;
	pthread_mutex_lock(&g_Mtx);
	hlist_for_each_entry_safe(item, next, &g_List, list) {
		if (item->sessionUser == screen_id) {
			if (!item->eventBuf)
				item->eventBuf = event_buf_init();
			if (item->eventBuf)
				event_buf_push(item->eventBuf, event);
			break;
		}
	}
	pthread_mutex_unlock(&g_Mtx);
}

static uint32_t action_user_event_pop(void)
{
	SessionMgr *item, *next;
	uint32_t event = 0;
	pthread_mutex_lock(&g_Mtx);
	int currentScreen = action_get_current_screen_id();
	hlist_for_each_entry_safe(item, next, &g_List, list) {
		if (item->sessionUser == currentScreen) {
			if (item->eventBuf) {
				event = event_buf_pop(item->eventBuf);
				break;
			}
		}
	}
	pthread_mutex_unlock(&g_Mtx);
	return event;
}

#define QUOT 0x80
static void remove_chunk(char *char_buf, int beg, int end)
{
	/* beg must be <= end */
	if (beg == end)
		return;

	while ((char_buf[beg] = char_buf[end]) != 0)
		beg++, end++;
}

static void revert_quot(char *char_buf, int len)
{
	int i;
	for (i = 0; i < len; i++) {
		if (char_buf[i] == '\\') {
			remove_chunk(char_buf, i, i + 1);
			char_buf[i] &= (~QUOT);
		}
	}
}

static void mark_quot(const char *line)
{
	char *char_buf = (char *)line;
	int i;

	for (i = 0; char_buf[i]; i++) {
		if (char_buf[i] == '\\' && char_buf[i + 1])
			char_buf[i + 1] |= QUOT;
	}
}

int16_t action_get_current_screen_id(void)
{
	return g_currentScreen + 1;
}

int16_t action_get_previous_screen_id(void)
{
	if (g_screenStackPosition >= 1)
		return g_screenStack[g_screenStackPosition - 1];
	else
		return -1;
}

static void __action_input_user_event(uint32_t event, bool dont_wait, bool force)
{
	uint16_t screen_id = ACTION_USER_EVENT_TO_SCREEN_ID(event);
	if (action_user_event_has_flags(event, USER_EVENT_FLAG_FORCE)
		|| action_get_current_screen_id() == screen_id
		|| action_get_obj(ACTION_SCREEN_ID_TO_WIDGET_ID(screen_id)) == lv_layer_top()
	) {
		ui_user_event_write(event, dont_wait);
	} else {
		action_user_event_push(screen_id, event);
	}
}

void action_input_user_event_interval(uint32_t event, uint64_t *last_time, uint32_t interval)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	uint64_t now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
	if (now - *last_time >= interval) {
		action_input_user_event(event);
		*last_time = now;
	}
}

void action_input_user_event(uint32_t event)
{
	__action_input_user_event(event, false, false);
}

void action_input_user_event_no_wait(uint32_t event)
{
	__action_input_user_event(event, true, false);
}

void action_input_user_event_force(uint32_t event)
{
	action_user_event_add_flags(&event, USER_EVENT_FLAG_FORCE);
	__action_input_user_event(event, false, true);
}

uint32_t action_key_event_get_key(lv_event_t *e)
{
	uint32_t key = lv_event_get_key(e);
	action_user_event_clear_all_flags(&key);
	return key;
}

uint32_t action_key_event_get_flags(lv_event_t *e)
{
	uint32_t key = lv_event_get_key(e);
	uint32_t flags = key & ACTION_USER_EVENT_FLAG_MASK;
	return flags;
}

bool action_key_event_has_flags(lv_event_t *e, user_event_flags_t flags)
{
	uint32_t key = lv_event_get_key(e);
	return action_user_event_has_flags(key, flags);
}

lv_group_t *action_lv_group_create(int32_t *obj_ids, int count)
{
	lv_group_t *group = lv_group_create();
	lv_obj_t *first_obj = NULL;
	for (int i = 0; i < count; i++) {
		lv_obj_t *obj = action_get_obj(obj_ids[i]);
		lv_group_add_obj(group, obj);
		if (lv_group_get_focused(group) == NULL && !lv_obj_has_state(obj, LV_STATE_DISABLED) && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))
			lv_group_focus_obj(obj);
		else if (!lv_obj_has_state(obj, LV_STATE_DISABLED) && !first_obj)
			first_obj = obj;
	}
	if (lv_group_get_focused(group) == NULL && first_obj)
		lv_group_focus_obj(first_obj);
	if (lv_group_get_focused(group) == NULL) {
		printf("[No obj could be focused in the group!!! All objs are disabled in the group!!!]\r\n");
		// while (1);
	}
	return group;
}

void action_lv_group_delete(lv_group_t **group)
{
	if (group == NULL || *group == NULL)
		return;
	lv_group_del(*group);
	*group = NULL;
}

void action_lv_group_focus(int32_t obj_id)
{
	lv_group_focus_obj(action_get_obj(obj_id));
	lv_obj_add_state(action_get_obj(obj_id), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

void action_lv_group_focus_obj(lv_obj_t *obj)
{
	lv_group_focus_obj(obj);
	lv_obj_add_state(obj, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

static void action_lv_group_check_obj(lv_obj_t * obj)
{
	if (obj == NULL)
		return;
	lv_group_t *g = (lv_group_t *)lv_obj_get_group(obj);
	if (g == NULL)
		return;

	if (g->frozen != 0)
		return;

	/*On defocus edit mode must be leaved*/
	lv_group_set_editing(g, false);

	void *i;
	int j = 0;
	_LV_LL_READ((const lv_ll_t *)&g->obj_ll, i) {
		if (lv_obj_has_state(*(lv_obj_t **)i, LV_STATE_CHECKED)) {
			lv_obj_clear_state(*(lv_obj_t **)i, LV_STATE_CHECKED);
			break;
		}
	}
	lv_obj_add_state(obj, LV_STATE_CHECKED);
}

void action_lv_group_checked(int32_t obj_id)
{
	action_lv_group_check_obj(action_get_obj(obj_id));
}

void action_lv_group_defocus(lv_group_t * group)
{
	if (lv_group_get_focused(group))
		lv_obj_clear_state(lv_group_get_focused(group), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

void action_lv_group_focus_next(lv_group_t * group)
{
	lv_group_focus_next(group);
	lv_obj_add_state(lv_group_get_focused(group), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

void action_lv_group_focus_prev(lv_group_t * group)
{
	lv_group_focus_prev(group);
	lv_obj_add_state(lv_group_get_focused(group), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

/* Safe screen change structure for execution in eez_flow_tick() */
enum class SafeScreenChangeType {
	None = 0,
	Push,
	Pop,
	Replace,
	Set,
};

struct SafeScreenChange {
	int16_t screenId;
	lv_scr_load_anim_t animType;
	uint32_t speed;
	uint32_t delay;
	SafeScreenChangeType type;
	bool pending;
};

static SafeScreenChange g_pendingScreenChange = {0};

/* Process pending screen change - should be called from eez_flow_tick() or after it */
/* This function is called from ui_tick() in ui.c (after eez_flow_tick(), before tick_screen()) */
void action_process_pending_screen_change(void)
{
	if (!g_pendingScreenChange.pending) {
		return;
	}

	/* Execute screen change */
	if (g_pendingScreenChange.type == SafeScreenChangeType::Pop) {
		eez_flow_pop_screen(g_pendingScreenChange.animType, g_pendingScreenChange.speed, g_pendingScreenChange.delay);
	} else if (g_pendingScreenChange.type == SafeScreenChangeType::Push) {
		eez_flow_push_screen(g_pendingScreenChange.screenId, g_pendingScreenChange.animType, g_pendingScreenChange.speed, g_pendingScreenChange.delay);
	} else if (g_pendingScreenChange.type == SafeScreenChangeType::Replace) {
		eez_flow_replace_screen(g_pendingScreenChange.screenId, g_pendingScreenChange.animType, g_pendingScreenChange.speed, g_pendingScreenChange.delay);
	} else if (g_pendingScreenChange.type == SafeScreenChangeType::Set) {
		eez_flow_set_screen(g_pendingScreenChange.screenId, g_pendingScreenChange.animType, g_pendingScreenChange.speed, g_pendingScreenChange.delay);
	}

	/* Clear pending change */
	memset(&g_pendingScreenChange, 0, sizeof(SafeScreenChange));
}

void action_change_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay)
{
	/* Store the screen change parameters */
	g_pendingScreenChange.screenId = screenId;
	g_pendingScreenChange.animType = animType;
	g_pendingScreenChange.speed = speed;
	g_pendingScreenChange.delay = delay;
	g_pendingScreenChange.type = SafeScreenChangeType::Push;
	g_pendingScreenChange.pending = true;

	/* Screen change will be executed in eez_flow_tick() */
	/* This ensures it happens in the flow system's control, avoiding conflicts with LVGL refresh */
}

void action_change_to_previous_screen(lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay)
{
	/* Store the screen change parameters */
	g_pendingScreenChange.animType = animType;
	g_pendingScreenChange.speed = speed;
	g_pendingScreenChange.delay = delay;
	g_pendingScreenChange.type = SafeScreenChangeType::Pop;
	g_pendingScreenChange.pending = true;

	/* Screen change will be executed in eez_flow_tick() */
	/* This ensures it happens in the flow system's control, avoiding conflicts with LVGL refresh */
}

void action_push_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay) __attribute__((alias("action_change_screen")));
void action_pop_screen(lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay) __attribute__((alias("action_change_to_previous_screen")));
void action_replace_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay)
{
	g_pendingScreenChange.screenId = screenId;
	g_pendingScreenChange.animType = animType;
	g_pendingScreenChange.speed = speed;
	g_pendingScreenChange.delay = delay;
	g_pendingScreenChange.type = SafeScreenChangeType::Replace;
	g_pendingScreenChange.pending = true;
}
void action_set_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay)
{
	g_pendingScreenChange.screenId = screenId;
	g_pendingScreenChange.animType = animType;
	g_pendingScreenChange.speed = speed;
	g_pendingScreenChange.delay = delay;
	g_pendingScreenChange.type = SafeScreenChangeType::Set;
	g_pendingScreenChange.pending = true;
}

int action_is_path_on_drive(const char *path, const char *prefix, const char *drive)
{
	/* prefix usually is /media/ */
	int prefixLen = strlen(prefix);
	if (prefix[prefixLen] != '/')
		prefixLen++;
	int i = 0;
	for (;;i++) {
		if (drive[i] == '\0' || path[prefixLen + i] == '\0' || path[prefixLen + i] == '/' || path[prefixLen + i] != drive[i])
			break;
	}
	if (drive[i] == '\0' && (path[prefixLen + i] == '\0' || path[prefixLen + i] == '/'))
		return 1;
	return 0;
}

char *action_string_get_size(char *buf, int buf_len, int64_t size)
{
	double size_double = (double)size;
	const char *unit;

	if (size_double >= 1073741824) { // 1 GiB
		unit = "GB";
		size_double /= 1073741824;
	} else if (size_double >= 1048576) { // 1 MiB
		unit = "MB";
		size_double /= 1048576;
	} else if (size_double >= 1024) { // 1 KiB
		unit = "KB";
		size_double /= 1024;
	} else {
		unit = "bytes";
	}
	snprintf(buf, buf_len, "%.2f %s", size_double, unit);
	return buf;
}

char *action_string_get_time(char *buf, int buf_len, int seconds)
{
	int h = seconds / 3600;
	int m = (seconds % 3600) / 60;
	int s = seconds % 60;
	snprintf(buf, buf_len, "%02d:%02d:%02d", h, m, s);
	return buf;
}

const char *action_string_get_filename(const char *path)
{
	const char *filename = NULL;
	const char *last_slash = strrchr(path, '/');
	if (last_slash != NULL)
		filename = last_slash + 1;
	return filename ? filename : path;
}

static void __timer_hide_shared_window(lv_timer_t *timer)
{
	PopupTimerContext *timer_ctx = (PopupTimerContext *)timer->user_data;
	action_msg_popup(timer_ctx->obj_id, false, 0, timer_ctx->user_event);
}

int action_msg_popup(int32_t obj_id, bool show, uint32_t duration_ms, uint32_t user_event, bool timerclean)
{
	static lv_timer_t *s_timer = NULL;
	static PopupTimerContext s_timer_ctx = { -1 };
	if(timerclean){
		if (s_timer) {
			lv_timer_del(s_timer);
			s_timer = NULL;
		}
		if (s_timer_ctx.obj_id != -1) {
			flow_of_event_handler_cb_change_hidden(s_timer_ctx.obj_id, true);
		}
		s_timer_ctx.obj_id = -1;
		s_timer_ctx.user_event = -1U;
		return 0;
	}
	if (s_timer_ctx.obj_id == -1) {
		s_timer_ctx.obj_id = obj_id;
	} else if (obj_id != s_timer_ctx.obj_id) {
		if (s_timer) {
			s_timer->user_data = (void *)&s_timer_ctx;
			__timer_hide_shared_window(s_timer);
		}
		s_timer_ctx.obj_id = obj_id;
	}
	if (s_timer && s_timer_ctx.user_event != user_event && s_timer_ctx.user_event != -1U) {
		action_input_user_event(s_timer_ctx.user_event);
	}
	s_timer_ctx.user_event = user_event;

	if (!show) {
		if (s_timer) {
			lv_timer_del(s_timer);
			s_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(obj_id, true);
		if (s_timer_ctx.user_event != -1U) {
			action_input_user_event(s_timer_ctx.user_event);
		}
	} else if (duration_ms == 0) {
		if (s_timer) {
			lv_timer_del(s_timer);
			s_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(obj_id, false);
	} else {
		if (s_timer == NULL) {
			s_timer = lv_timer_create(__timer_hide_shared_window, duration_ms, (void *)&s_timer_ctx);
			lv_timer_set_repeat_count(s_timer, 1);
			lv_timer_reset(s_timer);
		} else {
			lv_timer_reset(s_timer);
		}
		flow_of_event_handler_cb_change_hidden(obj_id, false);
	}
	return 0;
}

extern void ui_input_keypad_set_group(lv_group_t *group) __attribute__((weak));
extern void ui_input_enc_set_group(lv_group_t *group) __attribute__((weak));
__attribute__((weak)) void ui_input_enc_set_group(lv_group_t *group) {}
__attribute__((weak)) void ui_input_keypad_set_group(lv_group_t *group) {}
lv_group_t *action_input_set_group(lv_group_t *group)
{
	if (lv_group_get_focused(group)) {
		lv_group_focus_obj(lv_group_get_focused(group));
		lv_obj_add_state(lv_group_get_focused(group), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
	}
	ui_input_keypad_set_group(group);
	ui_input_enc_set_group(group);
	return group;
}

int32_t action_get_objid(lv_obj_t* obj)
{
	int count = sizeof(objects) / sizeof(lv_obj_t*);
	for (int i = 0; i < count; i++) {
	    if (action_get_obj(i) == obj)
		return i;
	}
	return -1;
}

}

static ScreenArgs g_screenArgs;
static int16_t g_screenInvoker = -1, g_screenResponser = -1;
void action_set_screen_load_args(unsigned int screen_next, const ScreenArgs &args)
{
	g_screenArgs = args;
	g_screenInvoker = action_get_current_screen_id();
	g_screenResponser = (int16_t)screen_next;
}

void action_exec_screen_load(action_on_screen_load_entry entry, void *flowState, void *e)
{
	uint32_t event;
	action_cleanup_session();
	entry(g_screenArgs, flowState, (lv_event_t *)e);
	while ((event = action_user_event_pop()) != 0) {
		ui_user_event_write(event, false);
	}
}

/* Public timer */
struct PairTimer{
	PairTimer(const char* key, lv_timer_t *timer) : mHash(BKDRHash(key)), mTimer(timer) {}
	unsigned int mHash;
	lv_timer_t *mTimer;
};

static std::vector<PairTimer> __g_public_timer_list;

static inline std::vector<PairTimer>::iterator __action_find_public_pair_timer(const char *key)
{
	unsigned int curHash = BKDRHash(key);
	for (auto it = __g_public_timer_list.begin(); it != __g_public_timer_list.end(); it++) {
		if (it->mHash == curHash) {
			return it;
		}
	}
	return __g_public_timer_list.end();
}

lv_timer_t *__action_find_public_timer(const char *key)
{
	std::vector<PairTimer>::iterator it;
	if ((it = __action_find_public_pair_timer(key)) != __g_public_timer_list.end())
		return it->mTimer;
	return nullptr;
}

bool action_create_public_timer(const char *key, lv_timer_cb_t timer_cb, uint32_t period, void *user_data)
{
	if (__action_find_public_pair_timer(key) == __g_public_timer_list.end()) {
		__g_public_timer_list.emplace_back(key, lv_timer_create(timer_cb, period, user_data));
		return true;
	}
	return false;
}

void action_create_public_timer_force(const char *key, lv_timer_cb_t timer_cb, uint32_t period, void *user_data)
{
	std::vector<PairTimer>::iterator it;
	if ((it = __action_find_public_pair_timer(key)) != __g_public_timer_list.end()) {
		lv_timer_del(it->mTimer);
		it->mTimer = nullptr;
	}
	it->mTimer = lv_timer_create(timer_cb, period, user_data);
}

bool action_del_public_timer(const char *key)
{
	std::vector<PairTimer>::iterator it;
	if ((it = __action_find_public_pair_timer(key)) != __g_public_timer_list.end()) {
		lv_timer_del(it->mTimer);
		__g_public_timer_list.erase(it);
		return true;
	}
	return false;
}

LvGroupMgr::LvGroupMgr()
{
	Init();
}

void LvGroupMgr::Add(lv_group_t *group, void (*enter_cb)(void), void (*exit_cb)(void))
{
	for (auto it = mGroupList.begin(); it != mGroupList.end(); it++) {
		if (it->mGroup == group)
			return;
	}
	mGroupList.push_back({ group, enter_cb, exit_cb });
}

lv_group_t *LvGroupMgr::CreateAndAdd(int32_t *obj_ids, int count, void (*enter_cb)(void), void (*exit_cb)(void))
{
	lv_group_t *group = action_lv_group_create(obj_ids, count);
	mGroupList.push_back({ group, enter_cb, exit_cb });
	return group;
}

void LvGroupMgr::Remove(lv_group_t *group)
{
	for (auto it = mGroupList.begin(); it != mGroupList.end(); it++) {
		if (it->mGroup == group) {
			mGroupList.erase(it);
			return;
		}
	}
}

void LvGroupMgr::Init(void)
{
	mGroupStack.clear();
	mGroupList.clear();
}

lv_group_t *LvGroupMgr::ChangeGroup(lv_group_t *group, lv_group_t *parentGroup)
{
	while (!mGroupStack.empty()) {
		GroupWrapper &g = mGroupStack.back();
		if (g.mGroup == group)
			return action_input_set_group(group);
		if (g.mGroup == parentGroup)
			break;
		if (g.exitCallback)
			g.exitCallback();
		action_lv_group_defocus(g.mGroup);
		mGroupStack.pop_back();
	}

	for (auto it = mGroupList.begin(); it != mGroupList.end(); it++) {
		if (it->mGroup == group) {
			mGroupStack.push_back({ group, it->enterCallback, it->exitCallback });
			action_input_set_group(group);
			if (it->enterCallback)
				it->enterCallback();
			return group;
		}
	}
	return action_input_set_group(group);
}
