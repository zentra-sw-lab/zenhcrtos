#ifndef __ACTIONS_COMMON_H__
#define __ACTIONS_COMMON_H__

extern "C" {
#include <lvgl/lvgl.h>
#include <stdint.h>
#include "actions_common.h"
}

#include <vector>
#include <cstring>
#include <type_traits>
static inline unsigned int BKDRHash(const char *str)
{
	unsigned int seed = 131; // 31 131 1313 13131 131313 etc..
	unsigned int hash = 0;
	while (*str)
		hash = hash * seed + (*str++);
	return (hash & 0x7FFFFFFF);
}
// 判断是否为 char* 或 const char*
template <typename T>
struct is_c_str : std::false_type {}; // 默认返回 false

template <>
struct is_c_str<char*> : std::true_type {}; // 特化 char*

template <>
struct is_c_str<const char*> : std::true_type {}; // 特化 const char*

class ScreenArgs {
    public:
	ScreenArgs() = default;
	~ScreenArgs()
	{
		for (auto &pair : argStr)
			::free((void *)pair.value);
		argInt.clear();
		argStr.clear();
	}

	ScreenArgs(const ScreenArgs &args)
	{
		*this = args;
	}

	template <typename T> ScreenArgs(const char *key, T value)
	{
		Push(key, value);
	}

	// 处理字符串类型的 Push
	template <typename T>
	typename std::enable_if<is_c_str<T>::value, void>::type
	Push(const char *key, T value)
	{
		const char *str_value =
			(std::is_same<std::decay_t<T>, char *>::value) ? static_cast<const char *>(value) : value;
		PairStr arg = { BKDRHash(key), ::strdup(str_value) };
		argStr.push_back(arg);
	}

	// 处理整数类型的 Push
	template <typename T>
	typename std::enable_if<!is_c_str<T>::value, void>::type
	Push(const char *key, T value)
	{
		PairInt arg = { BKDRHash(key), static_cast<unsigned int>(value) };
		argInt.push_back(arg);
	}

	// 处理字符串类型的 Pop
	template <typename T>
	typename std::enable_if<is_c_str<T>::value, bool>::type
	Pop(const char *key, T &value) const
	{
		unsigned int hash = BKDRHash(key);
		for (auto &pair : argStr) {
			if (pair.hash == hash) {
				value = static_cast<T>(pair.value);
				return true;
			}
		}
		return false;
	}

	// 处理整数类型的 Pop
	template <typename T>
	typename std::enable_if<!is_c_str<T>::value, bool>::type
	Pop(const char *key, T &value) const
	{
		unsigned int hash = BKDRHash(key);
		for (auto &pair : argInt) {
			if (pair.hash == hash) {
				value = static_cast<T>(pair.value);
				return true;
			}
		}
		return false;
	}

	ScreenArgs &operator=(const ScreenArgs &other)
	{
		if (this != &other) {
			clear();
			for (const auto &pair : other.argStr) {
				argStr.push_back({ pair.hash, ::strdup(pair.value) });
			}
			argInt = other.argInt;
		}
		return *this;
	}

    private:
	struct PairInt {
		unsigned int hash;
		unsigned int value;
	};

	struct PairStr {
		unsigned int hash;
		const char *value;
	};
	std::vector<PairInt> argInt;
	std::vector<PairStr> argStr;

	void clear()
	{
		for (auto &pair : argStr)
			::free((void *)pair.value);
		argInt.clear();
		argStr.clear();
	}
};

lv_timer_t *__action_find_public_timer(const char *key);
/* 仅在key标识的timer不存在时创建公共timer */
bool action_create_public_timer(const char *key, lv_timer_cb_t timer_cb, uint32_t period, void *user_data);
/* 当key标识的timer存在时，创建新timer并覆盖原timer */
void action_create_public_timer_force(const char *key, lv_timer_cb_t timer_cb, uint32_t period, void *user_data);
bool action_del_public_timer(const char *key);

/**
 * @brief 公共timer的操作封装，创建和删除timer请勿使用此API
 * @param key 目标timer的标识符
 * @param lv_timer_exec_func lvgl的timer操作函数，禁止使用lv_timer_create 和 lv_timer_del
 *        可以使用如下函数：
 *            lv_timer_pause, lv_timer_resume, lv_timer_set_cb, lv_timer_set_period, lv_timer_ready,
 *            lv_timer_set_repeat_count, lv_timer_reset, lv_timer_enable, lv_timer_get_idle
 * @param args lv_timer_exec_func除timer以外的参数，按原顺序传入
 *        如lv_timer_set_repeat_count(lv_timer_t * timer, int32_t repeat_count)，args为repeat_count
 */
template <typename Func, typename... Args>
int action_operate_public_timer(const char *key, Func &&lv_timer_exec_func, Args &&...args)
{
	lv_timer_t *timer = __action_find_public_timer(key);
	if (timer) {
		lv_timer_exec_func(timer, std::forward<Args>(args)...);
		return 0;
	}
	return -1;
}

typedef void (*action_on_screen_load_entry)(const ScreenArgs &args, void *flowState, lv_event_t *e);

class LvGroupMgr {
public:
	LvGroupMgr();
	void Add(lv_group_t *group, void (*enter_cb)(void) = nullptr, void (*exit_cb)(void) = nullptr);
	lv_group_t *CreateAndAdd(int32_t *obj_ids, int count, void (*enter_cb)(void) = nullptr, void (*exit_cb)(void) = nullptr);
	void Remove(lv_group_t *group);
	void Init(void);
	/* group表示需要切换到的目标焦点组，parentGroup表示当需要保持栈内自parentGroup开始到栈底的焦点组的enter状态
	例如：当前进入了group1，随后希望保持group1的enter状态进入group2，需要将parentGroup设置为group1
	当parentGroup为空时，将自顶向下（若碰到目标group则停下）清空栈保存的group并依次执行其exit回调 */
	lv_group_t *ChangeGroup(lv_group_t *group, lv_group_t *parentGroup = nullptr);
private:
	struct GroupWrapper {
		lv_group_t *mGroup;
		void (*enterCallback)(void);
		void (*exitCallback)(void);
	};
	std::vector<GroupWrapper> mGroupStack;
	std::vector<GroupWrapper> mGroupList;
};

/* Set the startup args to a new screen, the new screen will run with the args passed from previous screen */
void action_set_screen_load_args(unsigned int screen_next, const ScreenArgs &args);
/* Run the screen load entry, it is reguarily called in the action of screen loaded */
void action_exec_screen_load(action_on_screen_load_entry entry, void *flowState, void *e);

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <lvgl/lvgl.h>
#include "screens.h"

#define USER_EVENT_FLAG_FORCE      (1 << 31)
#define USER_EVENT_FLAG_UNUSED1    (1 << 30)
#define USER_EVENT_FLAG_UNUSED2    (1 << 29)
#define USER_EVENT_FLAG_UNUSED3    (1 << 28)
typedef uint32_t user_event_flags_t;
#define ACTION_USER_EVENT_FLAG_MASK (0xfUL << 28)

#define ACTION_USER_EVENT(screen_id, key) ((screen_id) << 16 | (key))
#define ACTION_USER_EVENT_ADD_FLAGS(key, flag) (key | (flag))
#define ACTION_USER_EVENT_CLEAR_ALL_FLAGS(key) (key & ~ACTION_USER_EVENT_FLAG_MASK)
#define ACTION_USER_EVENT_TO_SCREEN_ID(key)  (ACTION_USER_EVENT_CLEAR_ALL_FLAGS(key) >> 16)
#define ACTION_ARRAY_SIZE(n) (sizeof(n)/sizeof(n[0]))

#define ACTION_SCREEN_ID_TO_WIDGET_ID(screen_id) ((screen_id) - 1)

void action_cleanup_session(void);
/* Transfer a session to a new screen, the new screen will not close the session at the screen loaded */
int action_transfer_session(int32_t session_id, unsigned int screen_id);
/* Transfer all session of current screen to a new screen, the new screen will not close the session at the screen loaded */
void action_transfer_session_all(unsigned int screen_id);
/* Reuse a session */
int action_reuse_session(int32_t session_id);
/* Return a session */
int action_return_session(int32_t session_id);
/* Register a session. When a new screen is loaded, the previously registered session will be closed if owner/taker is not the current screen */
int action_register_session(int32_t session_id);
/* Get the current screen id */
int16_t action_get_current_screen_id(void);
/* Get the previous screen id. The screen under eez_flow_lock_screen_stack() is ignored */
int16_t action_get_previous_screen_id(void);
/* Report a user event, usually used asynchronously in a seperate thread to report a user event to the LVGL main loop thread */
void action_input_user_event(uint32_t event);
/* Report a user event, but keep at least *interval* time, drop the event if too frequently */
void action_input_user_event_interval(uint32_t event, uint64_t *last_time, uint32_t interval);
/* Report a user event, the event will be discarded when queue is full */
void action_input_user_event_no_wait(uint32_t event);
/* Report a user event regardless of which screen it is currently on */
void action_input_user_event_force(uint32_t event);
static uint32_t inline action_user_event_add_flags(uint32_t *event, user_event_flags_t flags) { return (*event |= flags); }
static uint32_t inline action_user_event_clear_flags(uint32_t *event, user_event_flags_t flags) { return (*event &= ~flags); }
static uint32_t inline action_user_event_clear_all_flags(uint32_t *event) { return (*event &= ~ACTION_USER_EVENT_FLAG_MASK); }
static bool inline action_user_event_has_flags(uint32_t event, user_event_flags_t flags) { return (event & flags); }
uint32_t action_key_event_get_key(lv_event_t *e);
uint32_t action_key_event_get_flags(lv_event_t *e);
bool action_key_event_has_flags(lv_event_t *e, user_event_flags_t flags);
lv_group_t *action_input_set_group(lv_group_t *group);
lv_group_t *action_lv_group_create(int32_t *obj_ids, int count);
void action_lv_group_delete(lv_group_t **group);
void action_lv_group_focus(int32_t obj_id);
void action_lv_group_focus_obj(lv_obj_t *obj);
void action_lv_group_checked(int32_t obj_id);
void action_lv_group_defocus(lv_group_t * group);
void action_lv_group_focus_next(lv_group_t * group);
void action_lv_group_focus_prev(lv_group_t * group);
void action_change_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_change_to_previous_screen(lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_push_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_pop_screen(lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_replace_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_set_screen(int16_t screenId, lv_scr_load_anim_t animType, uint32_t speed, uint32_t delay);
void action_process_pending_screen_change(void);
int action_is_path_on_drive(const char *path, const char *prefix, const char *drive);
static inline lv_obj_t *action_get_obj(int id) { return (((lv_obj_t **)&objects)[id]); }
int32_t action_get_objid(lv_obj_t* obj);
char *action_string_get_size(char *buf, int buf_len, int64_t size);
char *action_string_get_time(char *buf, int buf_len, int seconds);
const char *action_string_get_filename(const char *path);
/* Show Object for duration_ms ms. */
int action_msg_popup(int32_t obj_id, bool show, uint32_t duration_ms, uint32_t user_event_id = -1U, bool timerclean = 0);
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#include "screens.h"
}

enum class UpdateListFocusMode {
	// 回到列表的第一个项
	eFirst,
	// 保留原位
	eReserve,
};

static inline lv_obj_t *default_obj_getter(lv_obj_t *obj) {
	return obj;
}

/**
 * @brief 更新动态列表内容
 * 
 * @param obj_getter 用户提供的由动态列表子项obj获取需要添加到group的obj的方法
 *		- obj_getter默认返回自身，即以动态列表子项本身作为默认添加到group的obj
 * 		- 但当需要加入group的是动态列表子项内的某个子对象，需提供该方法
 */
template <typename FuncType, typename Elm>
void action_update_list_content(
	uint32_t list_id, lv_group_t *group, const std::vector<Elm> &items,
	FuncType &&list_item_set_content,
	UpdateListFocusMode mode = UpdateListFocusMode::eFirst,
	lv_obj_t *(*obj_getter)(lv_obj_t *) = default_obj_getter)
{
	action_update_list_content(list_id, group, items.size(), items.data(),
							   std::forward<FuncType>(list_item_set_content),
							   mode, obj_getter);
}

template <typename FuncType, typename Elm>
void action_update_list_content(
	uint32_t list_id, lv_group_t *group, size_t total_count, const Elm *items,
	FuncType &&list_item_set_content,
	UpdateListFocusMode mode = UpdateListFocusMode::eFirst,
	lv_obj_t *(*obj_getter)(lv_obj_t *) = default_obj_getter)
{
	const DynContainerMethodTable *const method_table =
		get_dyn_container_method_table(list_id);
	if (method_table == NULL)
		return;
	lv_obj_t *list = action_get_obj(list_id);

	lv_obj_t *cur_focus = group ? lv_group_get_focused(group) : NULL;

	intptr_t cur_focus_index = -1;
	unsigned int item_count = lv_obj_get_child_cnt(list);
	for (intptr_t i = 0; i < item_count; ++i) {
		if (cur_focus == obj_getter(lv_obj_get_child(list, i))) {
			cur_focus_index = i;
			break;
		}
	}

	if (item_count > total_count) {
		for (size_t i = item_count; i > total_count; --i)
			method_table->remove(i - 1);
	}

	item_count = lv_obj_get_child_cnt(list);

	for (unsigned int i = 0; i < item_count; ++i) {
		auto &cur = items[i];
		lv_obj_t *item = lv_obj_get_child(list, i);
		if (group)
			lv_group_add_obj(group, obj_getter(item));
		list_item_set_content(item, cur);
	}

	if (item_count < total_count) {
		for (unsigned int i = item_count; i < total_count; ++i) {
			auto &cur = items[i];
			lv_obj_t *item = method_table->create(i);
			if (group)
				lv_group_add_obj(group, obj_getter(item));
			list_item_set_content(item, cur);
		}
		lv_group_focus_obj(obj_getter(lv_obj_get_child(list, 0)));
	}

	if (group && cur_focus && cur_focus_index >= 0) {
		switch (mode) {
		case UpdateListFocusMode::eFirst: {
			cur_focus_index = 0;
			lv_obj_t *obj = lv_obj_get_child(list, 0);
			while (obj && (lv_obj_has_state(obj, LV_STATE_DISABLED) ||
						   lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))) {
				obj = lv_obj_get_child(list, ++cur_focus_index);
			}
			lv_obj_t *obj_focus = obj_getter(obj);
			if (obj_focus) {
				lv_group_focus_obj(obj_focus);
				lv_obj_add_state(obj_focus, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
			} else
				goto get_focusable_obj_in_group;
		} break;
		case UpdateListFocusMode::eReserve: {
			lv_obj_t *obj = NULL;
			if (cur_focus_index < total_count) {
				obj = lv_obj_get_child(list, cur_focus_index);
			} else if (total_count) {
				obj = lv_obj_get_child(list, total_count - 1);
			}

			// 如果当前obj的状态是DISABLED并且有HIDDEN这个FLAG，
			// 那么往回找第一个合适的obj
			while (obj &&
				   (lv_obj_has_state(obj, LV_STATE_DISABLED) ||
					lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) &&
				   cur_focus_index >= 0) {
				obj = cur_focus_index > 0
						  ? lv_obj_get_child(list, --cur_focus_index)
						  : NULL;
			}
			lv_obj_t *obj_focus = obj_getter(obj);
			if (obj_focus) {
				lv_group_focus_obj(obj_focus);
				lv_obj_add_state(obj_focus, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
			} else
				goto get_focusable_obj_in_group;
		} break;
		}
	}
	return;

get_focusable_obj_in_group:
	lv_obj_t *obj = lv_group_get_focused(group);
	int32_t group_obj_count = lv_group_get_obj_count(group);
	for (; group_obj_count > 0; --group_obj_count) {
		if (obj == NULL || (!lv_obj_has_state(obj, LV_STATE_DISABLED) &&
							!lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))) {
			break;
		}

		lv_group_focus_prev(group);
		obj = lv_group_get_focused(group);
	}

	if (obj)
		lv_obj_add_state(obj, (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
}

#endif
#endif
