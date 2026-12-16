/**
 * Refr-based VFT timer ops (optional).
 * Declares API for using LVGL refr timer with lv_vft_font_loader without
 * modifying lv_vft_font_loader.c/h.
 */
#ifndef VFT_REFR_TIMER_OPS_H
#define VFT_REFR_TIMER_OPS_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Set timer ops to refr-driven implementation.
 * Wraps LVGL refr timer so auto_release_timer_cb runs after each frame refresh,
 * in sync with lv_draw_sw_letter. Call once after display init, before loading
 * VFT fonts. Requires vft_refr_timer_ops.c to be compiled and linked.
 */
void lv_vft_set_refr_timer_ops(void);

/**
 * Unset refr timer ops and restore original refr timer callback (e.g. on teardown).
 */
void lv_vft_unset_refr_timer_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* VFT_REFR_TIMER_OPS_H */
