#ifndef HSVC_MP5_INPUT_H
#define HSVC_MP5_INPUT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HSVC_MP5_INPUT_SERVICE "MP5Input"
enum { MP5_SOURCE_IR, MP5_SOURCE_PANEL, MP5_SOURCE_GPIO, MP5_SOURCE_ENCODER,
       MP5_SOURCE_BT, MP5_SOURCE_WHEEL, MP5_SOURCE_TOUCH, MP5_SOURCE_NIGHT };
enum { MP5_EVENT_KEY, MP5_EVENT_STEPS, MP5_EVENT_ADC, MP5_EVENT_CANCEL };
enum { MP5_TOUCH_UP=0, MP5_TOUCH_DOWN=1, MP5_TOUCH_CANCEL=2 };
typedef struct {
    uint32_t sequence, generation, timestamp_ms;
    uint16_t source, device, kind, code;
    int32_t value;
    uint16_t mv, dts;
} HsvcMp5InputEvent;
typedef struct { int w,h,h_invert,v_invert,app_x_invert,swap_xy,mapped_in_driver; } HsvcMp5TouchInfo;
typedef struct {
    uint32_t sequence, generation, contact, timestamp_ms;
    int x,y,raw_x,raw_y,state,valid;
} HsvcMp5TouchFrame;
/* No SAMGR synchronous RPC in the LVGL read path. Single UI consumer. */
int hsvc_mp5_input_start(void);
void hsvc_mp5_input_stop(void);
int hsvc_mp5_input_poll(HsvcMp5InputEvent *event);
int hsvc_mp5_input_peek(HsvcMp5InputEvent *event);
int hsvc_mp5_input_submit_key(uint16_t code,int pressed);
void hsvc_mp5_input_cancel(void);
uint32_t hsvc_mp5_input_clock(void);
int hsvc_mp5_touch_poll(HsvcMp5TouchFrame *frame);
void hsvc_mp5_touch_snapshot(HsvcMp5TouchFrame *frame);
void hsvc_mp5_touch_info(HsvcMp5TouchInfo *info);
int hsvc_mp5_touch_set_calibration(int xmin,int xmax,int ymin,int ymax);
void hsvc_mp5_touch_cancel(void);
/* One optional Cast raw sink. Called on collector/registration thread, never UI.
 * Must not block or re-enter MP5 APIs. Unregister waits for an in-flight call.
 * Raw touch preserves driver coordinates/MT reports; UI consumes filtered frames. */
typedef void (*HsvcMp5RawSink)(uint16_t source,uint16_t type,uint16_t code,int32_t value);
void hsvc_mp5_input_set_raw_sink(HsvcMp5RawSink sink);

/* Shared recognizer: no LVGL object, screen ID, action function or timer dependency.
 * A session is owned by its UI adapter; all calls for it use one monotonic clock.
 * LOST may resume the same physical contact/target. UP always ends the contact. */
enum { MP5_HOLD_DOWN, MP5_HOLD_UP, MP5_HOLD_LOST, MP5_HOLD_CANCEL, MP5_HOLD_TICK };
enum { MP5_HOLD_NONE, MP5_HOLD_SHORT, MP5_HOLD_LONG };
typedef struct { uint32_t long_ms,release_ms,lost_ms; } HsvcMp5HoldPolicy;
typedef struct {
    uint32_t target,contact,start,accum,lost_at;
    uint8_t active,lost,fired;
    HsvcMp5HoldPolicy policy;
} HsvcMp5Hold;
void hsvc_mp5_hold_reset(HsvcMp5Hold *hold);
int hsvc_mp5_hold_feed(HsvcMp5Hold *hold,const HsvcMp5HoldPolicy *policy,
    uint32_t target,uint32_t contact,int phase,uint32_t now);
/* Board interpretation and learned wheel matching are independently testable. */
int hsvc_mp5_panel_code(uint16_t mv);
typedef struct { uint16_t mv,dts; } HsvcMp5WheelEntry;
int hsvc_mp5_wheel_match(const HsvcMp5WheelEntry *map,unsigned count,uint16_t mv,uint16_t dts);
#ifdef __cplusplus
}
#endif
#endif
