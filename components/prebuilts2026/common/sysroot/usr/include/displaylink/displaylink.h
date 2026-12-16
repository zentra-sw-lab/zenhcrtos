#ifndef __DISPLAYLINK_H__
#define __DISPLAYLINK_H__

#include "displaylink_callbacks.h"
#include "displaylink_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct displaylink_handle displaylink_handle_t;

displaylink_handle_t *displaylink_create(const displaylink_callbacks_t *callbacks, void *userdata);
displaylink_error_t displaylink_get_last_create_error(void);
void displaylink_destroy(displaylink_handle_t *handle);
int displaylink_start(displaylink_handle_t *handle);
int displaylink_stop(displaylink_handle_t *handle);
int displaylink_set_audio_mode(displaylink_handle_t *handle, displaylink_audio_mode_t mode);
int displaylink_set_vdec_profile(displaylink_handle_t *handle, displaylink_vdec_profile_t profile);
int displaylink_get_vdec_profile(displaylink_handle_t *handle, displaylink_vdec_profile_t *profile);
int displaylink_get_runtime_status(displaylink_handle_t *handle, displaylink_runtime_status_t *status);

#ifdef __cplusplus
}
#endif

#endif /* __DISPLAYLINK_H__ */
