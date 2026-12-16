#include <hcuapi/dis.h>

struct AVCodecContext;

/**
 * @brief check if dis_type is 4k de
 * 
 * @param dis_type 
 * @return true  4k de
 * @return false 2k de
 */
int is_4k_de(dis_type_e dis_type);

/**
 * MJPEG hw NV16 direct-to-DE path: allowed when vfb fits buffer_max_area from
 * VIDSINK_GET_DE_SCALE_LIMIT (uses avctx dis_type, dis_layer, render_*, screen_*).
 *
 * @return non-zero if direct path is allowed
 */
int decheck_mjpeg_nv16_direct_ok(struct AVCodecContext *avctx, int vfb_w, int vfb_h);
