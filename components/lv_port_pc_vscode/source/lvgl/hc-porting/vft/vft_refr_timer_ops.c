/**
 * VFT Timer Ops 基于 LVGL refr timer 的实现
 *
 * 将 auto_release_timer_cb 绑定到 refr timer 上，在每帧刷新**结束后**执行，
 * 从而与 lv_draw_sw_letter 在时序上同步，释放时不会与绘制冲突。
 *
 * 用法：
 *   1. 在 LVGL 和 display 初始化完成后调用 lv_vft_set_refr_timer_ops()
 *   2. 之后加载的 VFT 字体会自动使用 refr 驱动的定时器做 auto-release
 */

/**
 * 编译条件：需将 LVGL 的 src 目录加入 include 路径（如 -I path/to/lvgl/src），
 * 并定义 LV_USE_VFT=1。
 */
#include "lv_vft_font_loader.h"

#if LV_USE_VFT

#include "../../src/core/lv_disp.h"
#include "../../src/core/lv_refr.h"
#include "../../src/misc/lv_timer.h"
#include "../../src/hal/lv_hal_tick.h"
#include <stdlib.h>
#include <string.h>

/* 已注册的“定时器”节点（挂在 refr 后执行，period 由 VFT 的 check_period_ms 决定） */
typedef struct vft_refr_timer_node {
  vft_timer_cb_t cb;
  void *user_data;
  uint32_t period_ms;
  uint32_t last_run_tick;
  struct vft_refr_timer_node *next;
} vft_refr_timer_node_t;

static vft_refr_timer_node_t *s_registered_list = NULL;
static lv_timer_t *s_refr_timer = NULL;
static lv_timer_cb_t s_original_refr_cb = NULL;
static bool s_refr_wrapper_installed = false;

static void vft_refr_run_registered_callbacks(void) {
  uint32_t now = lv_tick_get();
  vft_refr_timer_node_t **p = &s_registered_list;

  while (*p != NULL) {
    vft_refr_timer_node_t *node = *p;
    if (node->period_ms == 0 || (now - node->last_run_tick) >= node->period_ms) {
      node->last_run_tick = now;
      if (node->cb)
        node->cb(node->user_data);
    }
    p = &node->next;
  }
}

/* 包装 refr timer：先执行原有 refr，再在“本帧绘制结束后”执行所有已注册的 VFT 回调 */
static void vft_refr_wrapper_cb(lv_timer_t *tmr) {
  if (s_original_refr_cb)
    s_original_refr_cb(tmr);
  vft_refr_run_registered_callbacks();
}

static void vft_refr_wrapper_install(void) {
  if (s_refr_wrapper_installed)
    return;

  lv_disp_t *disp = lv_disp_get_default();
  if (!disp)
    return;

  s_refr_timer = _lv_disp_get_refr_timer(disp);
  if (!s_refr_timer)
    return;

  s_original_refr_cb = s_refr_timer->timer_cb;
  lv_timer_set_cb(s_refr_timer, vft_refr_wrapper_cb);
  s_refr_wrapper_installed = true;
}

static void vft_refr_wrapper_uninstall(void) {
  if (!s_refr_wrapper_installed || !s_refr_timer)
    return;
  lv_timer_set_cb(s_refr_timer, s_original_refr_cb);
  s_original_refr_cb = NULL;
  s_refr_timer = NULL;
  s_refr_wrapper_installed = false;
}

/* ---------- vft_timer_ops 实现 ---------- */

static void *vft_refr_timer_create(vft_timer_cb_t cb, uint32_t period_ms,
                                    void *user_data) {
  vft_refr_wrapper_install();

  vft_refr_timer_node_t *node =
      (vft_refr_timer_node_t *)malloc(sizeof(vft_refr_timer_node_t));
  if (!node)
    return NULL;

  memset(node, 0, sizeof(*node));
  node->cb = cb;
  node->user_data = user_data;
  node->period_ms = period_ms;
  node->last_run_tick = 0;
  node->next = s_registered_list;
  s_registered_list = node;

  return (void *)node;
}

static void vft_refr_timer_del(void *timer) {
  if (!timer)
    return;

  vft_refr_timer_node_t **p = &s_registered_list;
  while (*p != NULL) {
    if (*p == (vft_refr_timer_node_t *)timer) {
      vft_refr_timer_node_t *node = *p;
      *p = node->next;
      free(node);
      return;
    }
    p = &(*p)->next;
  }
}

static uint32_t vft_refr_timer_get_tick(void) { return lv_tick_get(); }

static const vft_timer_ops_t vft_refr_timer_ops = {
    .create = vft_refr_timer_create,
    .del = vft_refr_timer_del,
    .get_tick = vft_refr_timer_get_tick,
};

/* 对外 API：设置基于 refr 的 timer ops，并挂接 refr 包装器 */
void lv_vft_set_refr_timer_ops(void) {
  vft_refr_wrapper_install();
  lv_vft_set_timer_ops(&vft_refr_timer_ops);
}

/* 可选：卸载 refr 包装器（例如退出时恢复 LVGL 默认行为） */
void lv_vft_unset_refr_timer_ops(void) {
  /* 先移除所有已注册的回调，再卸载包装器 */
  while (s_registered_list != NULL) {
    vft_refr_timer_node_t *node = s_registered_list;
    s_registered_list = node->next;
    free(node);
  }
  lv_vft_set_timer_ops(NULL);
  vft_refr_wrapper_uninstall();
}

#endif /* LV_USE_VFT */
