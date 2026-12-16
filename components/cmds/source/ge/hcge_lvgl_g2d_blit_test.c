#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#ifdef __HCRTOS__
#include <kernel/io.h>
#include <kernel/fb.h>
#include <hcuapi/fb.h>
#else
#include <linux/fb.h>
#endif

#include <lvgl/lvgl.h>
#include <lvgl/lvgl/hc-porting/lv_hc_g2d.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

#define TEST_W 4
#define TEST_H 4
#define TEST_BPP 4
#define TEST_BUF_BYTES (((TEST_W * TEST_H * TEST_BPP) + 31U) & ~31U)

typedef struct {
    uint8_t b;
    uint8_t g;
    uint8_t r;
    uint8_t a;
} pixel_argb_t;

typedef struct {
    int fbfd;
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    uint8_t *fb_base;
    uint8_t *src_buf;
    uint8_t *dst_buf;
    size_t scratch_off;
} g2d_test_env_t;

static inline uint8_t mix_chan(uint8_t src, uint8_t dst, uint8_t alpha)
{
    return (uint8_t)((src * alpha + dst * (255 - alpha) + 127) / 255);
}

static bool init_env(g2d_test_env_t *env)
{
    size_t visible_bytes;
    size_t scratch_off;

    memset(env, 0, sizeof(*env));

    if(!lv_is_initialized()) {
        lv_init();
    }

#if LV_HC_USE_G2D
    if(hcge_ctx == NULL && lv_draw_hcg2d_init() != 0) {
        printf("FAIL lv_draw_hcg2d_init\n");
        return false;
    }
#else
    printf("FAIL LV_HC_USE_G2D disabled\n");
    return false;
#endif

    env->fbfd = open("/dev/fb0", O_RDWR);
    if(env->fbfd < 0) {
        perror("open(/dev/fb0)");
        return false;
    }

    if(ioctl(env->fbfd, FBIOGET_FSCREENINFO, &env->fix) < 0) {
        perror("ioctl(FBIOGET_FSCREENINFO)");
        close(env->fbfd);
        return false;
    }

    if(ioctl(env->fbfd, FBIOGET_VSCREENINFO, &env->var) < 0) {
        perror("ioctl(FBIOGET_VSCREENINFO)");
        close(env->fbfd);
        return false;
    }

    env->fb_base = (uint8_t *)mmap(NULL, env->fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, env->fbfd, 0);
    if(env->fb_base == MAP_FAILED) {
        perror("mmap(/dev/fb0)");
        close(env->fbfd);
        env->fb_base = NULL;
        return false;
    }

    visible_bytes = (size_t)env->fix.line_length * env->var.yres_virtual;
    scratch_off = (visible_bytes + 31U) & ~31U;
    if(scratch_off + 2U * TEST_BUF_BYTES > env->fix.smem_len) {
        if(2U * TEST_BUF_BYTES > env->fix.smem_len) {
            printf("FAIL framebuffer memory too small for scratch test\n");
            munmap(env->fb_base, env->fix.smem_len);
            close(env->fbfd);
            return false;
        }
        scratch_off = (env->fix.smem_len - 2U * TEST_BUF_BYTES) & ~31U;
    }

    env->scratch_off = scratch_off;
    env->src_buf = env->fb_base + scratch_off;
    env->dst_buf = env->src_buf + TEST_BUF_BYTES;
    return true;
}

static void deinit_env(g2d_test_env_t *env)
{
    if(env->fb_base) {
        munmap(env->fb_base, env->fix.smem_len);
    }
    if(env->fbfd >= 0) {
        close(env->fbfd);
    }
}

static bool test_g2d_argb8888_replace_copy(g2d_test_env_t *env)
{
    pixel_argb_t *src = (pixel_argb_t *)env->src_buf;
    pixel_argb_t *dst = (pixel_argb_t *)env->dst_buf;
    lv_area_t area = {0, 0, TEST_W - 1, TEST_H - 1};
    hc_g2d_blit_t blit = {0};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = (uint8_t)(0x10 + i * 7);
        src[i].g = (uint8_t)(0x20 + i * 5);
        src[i].b = (uint8_t)(0x30 + i * 3);
        src[i].a = (i % 3U == 0U) ? 0x00 : (i % 3U == 1U) ? 0x80 : 0xFF;
        dst[i].r = 0xE0;
        dst[i].g = 0x40;
        dst[i].b = 0x90;
        dst[i].a = 0x55;
    }

    cacheflush(env->src_buf, TEST_BUF_BYTES, DCACHE);
    cacheflush(env->dst_buf, TEST_BUF_BYTES, DCACHE);

    blit.dst_buf = dst;
    blit.dst_area = &area;
    blit.dst_stride = TEST_W;
    blit.dst_fmt = HCGE_DSPF_ARGB;
    blit.src_buf = src;
    blit.src_area = &area;
    blit.src_stride = TEST_W;
    blit.src_fmt = HCGE_DSPF_ARGB;
    blit.opa = LV_OPA_COVER;
    blit.crop = &area;
    blit.cover = true;
    blit.replace = true;

    if(!hc_g2d_blit(&blit, false)) {
        printf("FAIL g2d_argb8888_replace_copy: hc_g2d_blit returned false src=%p dst=%p scratch=0x%zx\n",
               env->src_buf, env->dst_buf, env->scratch_off);
        return false;
    }

    cacheflush(env->dst_buf, TEST_BUF_BYTES, DCACHE);

    for(i = 0; i < TEST_W * TEST_H; i++) {
        if(dst[i].r != src[i].r || dst[i].g != src[i].g || dst[i].b != src[i].b || dst[i].a != src[i].a) {
            printf("FAIL g2d_argb8888_replace_copy: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a,
                   src[i].r, src[i].g, src[i].b, src[i].a);
            return false;
        }
    }

    printf("PASS g2d_argb8888_replace_copy\n");
    return true;
}

static bool test_g2d_argb8888_alpha_blend(g2d_test_env_t *env)
{
    pixel_argb_t *src = (pixel_argb_t *)env->src_buf;
    pixel_argb_t *dst = (pixel_argb_t *)env->dst_buf;
    pixel_argb_t bg = {.b = 0x30, .g = 0x50, .r = 0x70, .a = 0xFF};
    lv_area_t area = {0, 0, TEST_W - 1, TEST_H - 1};
    hc_g2d_blit_t blit = {0};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xE0;
        src[i].g = 0x40;
        src[i].b = 0x20;
        src[i].a = (uint8_t)((i % 4U) * 0x40U);
        dst[i] = bg;
    }

    cacheflush(env->src_buf, TEST_BUF_BYTES, DCACHE);
    cacheflush(env->dst_buf, TEST_BUF_BYTES, DCACHE);

    blit.dst_buf = dst;
    blit.dst_area = &area;
    blit.dst_stride = TEST_W;
    blit.dst_fmt = HCGE_DSPF_ARGB;
    blit.src_buf = src;
    blit.src_area = &area;
    blit.src_stride = TEST_W;
    blit.src_fmt = HCGE_DSPF_ARGB;
    blit.opa = LV_OPA_COVER;
    blit.crop = &area;
    blit.cover = false;
    blit.replace = false;

    if(!hc_g2d_blit(&blit, false)) {
        printf("FAIL g2d_argb8888_alpha_blend: hc_g2d_blit returned false src=%p dst=%p\n",
               env->src_buf, env->dst_buf);
        return false;
    }

    cacheflush(env->dst_buf, TEST_BUF_BYTES, DCACHE);

    for(i = 0; i < TEST_W * TEST_H; i++) {
        uint8_t expect_r = mix_chan(src[i].r, bg.r, src[i].a);
        uint8_t expect_g = mix_chan(src[i].g, bg.g, src[i].a);
        uint8_t expect_b = mix_chan(src[i].b, bg.b, src[i].a);
        if(abs((int)dst[i].r - (int)expect_r) > 3 ||
           abs((int)dst[i].g - (int)expect_g) > 3 ||
           abs((int)dst[i].b - (int)expect_b) > 3) {
            printf("FAIL g2d_argb8888_alpha_blend: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a, expect_r, expect_g, expect_b);
            return false;
        }
    }

    printf("PASS g2d_argb8888_alpha_blend\n");
    return true;
}

#ifdef __HCRTOS__
int hcge_lvgl_g2d_blit_test_main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    g2d_test_env_t env;
    bool ok;
    (void)argc;
    (void)argv;

    if(!init_env(&env)) {
        return -1;
    }

    ok = true;
    ok = test_g2d_argb8888_replace_copy(&env) && ok;
    ok = test_g2d_argb8888_alpha_blend(&env) && ok;

    deinit_env(&env);
    return ok ? 0 : -1;
}

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
CONSOLE_CMD(g2d_blit, "ge", hcge_lvgl_g2d_blit_test_main, CONSOLE_CMD_MODE_SELF,
            "lvgl hc_g2d_blit test")
#endif
