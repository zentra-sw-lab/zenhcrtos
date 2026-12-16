#include <string.h>

#include "screens.h"
#include "images.h"
#include "fonts.h"
#include "actions.h"
#include "vars.h"
#include "styles.h"
#include "ui.h"

#include <string.h>

void flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(void *flowState, lv_event_t *e) {
    e->user_data = (void *)0;
    flowPropagateValueLVGLEvent(getFlowState(0, WIDGET_ID_IDD_SETTING_LANGUAGE), 1, 4, e);
}
void flow_of_event_handler_cb_idd_setting_bluetooth_idd_setting_bluetooth_bluetooth_animation_start(void *flowState, lv_event_t *e) {
    e->user_data = (void *)0;
    flowPropagateValueLVGLEvent(getFlowState(0, WIDGET_ID_IDD_SETTING_BLUETOOTH), 1, 3, e);
}
