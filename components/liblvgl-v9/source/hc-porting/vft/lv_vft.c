#include "lv_vft_font_loader.h"
#include "vft_refr_timer_ops.h"
#if LV_HC_USE_VFT

void lv_vft_init(void)
{
    /* 注册基于 refr timer 的定时器：auto_release_timer_cb 在每帧刷新结束后执行，
     * 与 lv_draw_sw_letter 时序同步，释放 subset 时不会与绘制冲突。
     * 依赖 vft_refr_timer_ops.c，需参与编译。 */
    lv_vft_set_refr_timer_ops();
    lv_vft_set_auto_release_config(60000, 100, 5000);
}

#endif
