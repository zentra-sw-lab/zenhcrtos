#ifndef __DISPLAYLINK_CALLBACKS_H__
#define __DISPLAYLINK_CALLBACKS_H__

#include "displaylink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	DISPLAYLINK_NOTIFY_STATE_CHANGED = 0,
	DISPLAYLINK_NOTIFY_CONNECTION_CHANGED,
	DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED,
	DISPLAYLINK_NOTIFY_ERROR,
	DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED,
} displaylink_notify_type_t;

typedef struct {
	displaylink_notify_type_t notify_type;
	displaylink_state_t old_state;
	displaylink_state_t new_state;
	bool connected;
	displaylink_audio_mode_t audio_mode;
	displaylink_error_t error;
	displaylink_stream_info_t stream_info;
	char reason[64];
} displaylink_notify_topic_t;

typedef void (*displaylink_notify_fn)(void *userdata, const displaylink_notify_topic_t *topic);
typedef void (*displaylink_status_fn)(void *userdata, const displaylink_runtime_status_t *status);

typedef struct {
	displaylink_notify_fn on_notify;
	displaylink_status_fn on_status;
} displaylink_callbacks_t;

#ifdef __cplusplus
}
#endif

#endif /* __DISPLAYLINK_CALLBACKS_H__ */
