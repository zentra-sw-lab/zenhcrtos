#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <hcge/ge_api.h>

static void init_default_blit_state(hcge_state *state,
                                    HCGESurfacePixelFormat dst_fmt,
                                    HCGESurfacePixelFormat src_fmt)
{
    static const int32_t identity[9] = {
        0x10000, 0, 0,
        0, 0x10000, 0,
        0, 0, 0x10000
    };

    hcge_state_init(state);
    state->destination.config.format = dst_fmt;
    state->destination.config.size.w = 64;
    state->destination.config.size.h = 64;
    state->source.config.format = src_fmt;
    state->source.config.size.w = 64;
    state->source.config.size.h = 64;
    state->source_mask.config.format = HCGE_DSPF_A8;
    state->source_mask.config.size.w = 64;
    state->source_mask.config.size.h = 64;
    memcpy(state->matrix, identity, sizeof(identity));
    state->affine_matrix = true;
}

static bool expect_support(const char *name, hcge_state *state, HCGEAccelerationMask accel, bool supported)
{
    bool got;

    state->accel = 0;
    hcge_check_state(state, accel);
    got = (state->accel & accel) != 0;

    if (got != supported) {
        printf("FAIL %s: accel=0x%08x expected=%s got=%s\n",
               name, accel, supported ? "supported" : "unsupported", got ? "supported" : "unsupported");
        return false;
    }

    printf("PASS %s\n", name);
    return true;
}

static bool test_driver_capability_contract(void)
{
    hcge_state state;
    bool ok = true;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.blittingflags = HCGE_DSBLIT_BLEND_ALPHACHANNEL;
    ok = expect_support("blit_alpha", &state, HCGE_DFXL_BLIT, true) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_SMOOTH_UPSCALE;
    ok = expect_support("stretch_smooth_upscale", &state, HCGE_DFXL_STRETCHBLIT, true) && ok;

    init_default_blit_state(&state, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_SMOOTH_DOWNSCALE;
    ok = expect_support("stretch_smooth_downscale", &state, HCGE_DFXL_STRETCHBLIT, true) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_MATRIX;
    ok = expect_support("blit_matrix_affine", &state, HCGE_DFXL_BLIT, true) && ok;

    init_default_blit_state(&state, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB);
    state.blittingflags = HCGE_DSBLIT_SRC_MASK_ALPHA;
    ok = expect_support("blit_a8_mask", &state, HCGE_DFXL_BLIT, true) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.blittingflags = HCGE_DSBLIT_SRC_MASK_ALPHA;
    ok = expect_support("stretch_reject_mask", &state, HCGE_DFXL_STRETCHBLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.blittingflags = HCGE_DSBLIT_FLIP_HORIZONTAL;
    ok = expect_support("stretch_reject_flip_horizontal", &state, HCGE_DFXL_STRETCHBLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.blittingflags = HCGE_DSBLIT_ROTATE90;
    ok = expect_support("stretch_reject_rotate90", &state, HCGE_DFXL_STRETCHBLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_LUT8);
    state.render_options = HCGE_DSRO_MATRIX;
    ok = expect_support("matrix_reject_lut8", &state, HCGE_DFXL_BLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_WRITE_MASK_BITS;
    ok = expect_support("reject_write_mask_bits", &state, HCGE_DFXL_BLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_MATRIX;
    state.blittingflags = HCGE_DSBLIT_SRC_MASK_ALPHA;
    ok = expect_support("matrix_reject_mask", &state, HCGE_DFXL_BLIT, false) && ok;

    init_default_blit_state(&state, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB);
    state.render_options = HCGE_DSRO_MATRIX;
    state.affine_matrix = false;
    ok = expect_support("matrix_reject_non_affine", &state, HCGE_DFXL_BLIT, false) && ok;

    return ok;
}

#ifdef __HCRTOS__
int hcge_driver_capability_test_main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    (void)argc;
    (void)argv;
    return test_driver_capability_contract() ? 0 : -1;
}

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
CONSOLE_CMD(ge_caps, "ge", hcge_driver_capability_test_main, CONSOLE_CMD_MODE_SELF,
            "driver capability contract test")
#endif
