/**
 * @file keystone_4p_core.c
 * @brief Core implementation of 4-point keystone correction logic
 * @details Ported from apps-hstudio-projector/DisplayMgr/display_mgr.c
 */
#include "app_config.h"

#ifdef KEYSTONE_SUPPORT

#include "keystone_4p_core.h"
#include "keystone_transform.h"
#include "factory_setting.h"
#include "com_api.h"
#include <hudi/hudi_display.h>
#include <hcuapi/dis.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>

// ============================================================================
// Global context
// ============================================================================

static struct {
    uint16_t screen_width;         ///< Screen width
    uint16_t screen_height;        ///< Screen height
    float original_points[4][2];   ///< Original coordinates (full-screen rectangle)
    int steps[4][2];               ///< Adjustment steps
} g_keystone_ctx;

#define ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC  1
#define KEYSTONE_4P_DRIVER_SYNC_DELAY_MS      100
#define KEYSTONE_4P_ADJUST_NO_CHANGE          1

static pthread_mutex_t g_keystone_4p_sync_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_keystone_4p_sync_cond = PTHREAD_COND_INITIALIZER;
static pthread_t g_keystone_4p_sync_thread;
static bool g_keystone_4p_sync_thread_started;
static uint32_t g_keystone_4p_sync_request_seq;

// ============================================================================
// Helper functions
// ============================================================================

static inline float abs_float(float val)
{
    return (val < 0.0f) ? -val : val;
}

static inline int round_positive_float(float val)
{
    return (int)(val + 0.5f);
}

static bool keystone_4p_points_are_all_zero(float points[4][2])
{
    for (int i = 0; i < 4; i++) {
        if (points[i][0] != 0.0f || points[i][1] != 0.0f) {
            return false;
        }
    }

    return true;
}


static void calculate_step_size(float *step_x, float *step_y)
{
    *step_x = g_keystone_ctx.screen_width * KEYSTONE_4P_ADJUST_STEP / 100.0f;
    *step_y = g_keystone_ctx.screen_height * KEYSTONE_4P_ADJUST_STEP / 100.0f;
}

// ============================================================================
// Step calculation
// ============================================================================

/**
 * @brief Recalculate adjustment steps from current coordinates
 */
static void calculate_keystone_4p_steps(void)
{
    float points[4][2];
    float step_x, step_y;
    
    projector_get_keystone_4p_points(points);
    calculate_step_size(&step_x, &step_y);
    
    for (int i = 0; i < 4; i++) {
        float delta_x = points[i][0] - g_keystone_ctx.original_points[i][0];
        float delta_y = points[i][1] - g_keystone_ctx.original_points[i][1];
        
        g_keystone_ctx.steps[i][0] = round_positive_float(abs_float(delta_x) / step_x);
        g_keystone_ctx.steps[i][1] = round_positive_float(abs_float(delta_y) / step_y);
    }
    
    printf("[Keystone4p] Steps calculated: (%d,%d),(%d,%d),(%d,%d),(%d,%d)\n",
           g_keystone_ctx.steps[0][0], g_keystone_ctx.steps[0][1],
           g_keystone_ctx.steps[1][0], g_keystone_ctx.steps[1][1],
           g_keystone_ctx.steps[2][0], g_keystone_ctx.steps[2][1],
           g_keystone_ctx.steps[3][0], g_keystone_ctx.steps[3][1]);
}

/**
 * @brief Update step counters after a single-point adjustment
 */
static void update_steps_after_adjust(keystone_4p_point_e point, keystone_4p_dir_e direction)
{
    int *step_x = &g_keystone_ctx.steps[point][0];
    int *step_y = &g_keystone_ctx.steps[point][1];
    
    switch (point) {
        case KEYSTONE_4P_POINT_TOP_LEFT:  // Top-left: deviation direction is right/down
            if (direction == KEYSTONE_4P_DIR_RIGHT) (*step_x)++;
            else if (direction == KEYSTONE_4P_DIR_LEFT && *step_x > 0) (*step_x)--;
            if (direction == KEYSTONE_4P_DIR_DOWN) (*step_y)++;
            else if (direction == KEYSTONE_4P_DIR_UP && *step_y > 0) (*step_y)--;
            break;
            
        case KEYSTONE_4P_POINT_BOTTOM_LEFT:  // Bottom-left: deviation direction is right/up
            if (direction == KEYSTONE_4P_DIR_RIGHT) (*step_x)++;
            else if (direction == KEYSTONE_4P_DIR_LEFT && *step_x > 0) (*step_x)--;
            if (direction == KEYSTONE_4P_DIR_UP) (*step_y)++;
            else if (direction == KEYSTONE_4P_DIR_DOWN && *step_y > 0) (*step_y)--;
            break;
            
        case KEYSTONE_4P_POINT_BOTTOM_RIGHT:  // Bottom-right: deviation direction is left/up
            if (direction == KEYSTONE_4P_DIR_LEFT) (*step_x)++;
            else if (direction == KEYSTONE_4P_DIR_RIGHT && *step_x > 0) (*step_x)--;
            if (direction == KEYSTONE_4P_DIR_UP) (*step_y)++;
            else if (direction == KEYSTONE_4P_DIR_DOWN && *step_y > 0) (*step_y)--;
            break;
            
        case KEYSTONE_4P_POINT_TOP_RIGHT:  // Top-right: deviation direction is left/down
            if (direction == KEYSTONE_4P_DIR_LEFT) (*step_x)++;
            else if (direction == KEYSTONE_4P_DIR_RIGHT && *step_x > 0) (*step_x)--;
            if (direction == KEYSTONE_4P_DIR_DOWN) (*step_y)++;
            else if (direction == KEYSTONE_4P_DIR_UP && *step_y > 0) (*step_y)--;
            break;
    }
    
    printf("[Keystone4p] Steps after adjust point=%d dir=%d: (%d,%d)\n",
           point, direction, *step_x, *step_y);
}

// ============================================================================
// Core coordinate adjustment algorithms
// ============================================================================

/**
 * @brief Re-fetch 4-point coordinates from driver (for switching back from angle mode)
 *
 * When switching from angle mode or automatic mode back to 4-point mode,
 * we need to read the current 4-point coordinates from the driver so that
 * the transition from coarse (angle) adjustment to fine (4-point) adjustment
 * is smooth and consistent.
 *
 * @return 0 on success, -1 on failure
 */
static int reget_keystone_4p_from_driver(void)
{
    // Open HUDI handle
    hudi_handle hdl = NULL;
    int ret = hudi_display_open(&hdl);
    if (ret != 0 || hdl == NULL) {
        printf("[Keystone4p] hudi_display_open failed: %d\n", ret);
        return -1;
    }
    
    // Get 4-point coordinates stored in driver
    dis_4p_keystone_info_t keystone_info = {0};
    keystone_info.distype = DIS_TYPE_HD;
    
    ret = hudi_display_keystone_4p_get(hdl, &keystone_info);
    if (ret != 0) {
        printf("[Keystone4p] hudi_display_keystone_4p_get failed: %d\n", ret);
        hudi_display_close(hdl);
        return -1;
    }
    
    // Check whether all coordinates are zero
    bool all_zero = true;
    for (int i = 0; i < 4; i++) {
        if (keystone_info.point_info.point_rect[i][0] != 0 || 
            keystone_info.point_info.point_rect[i][1] != 0) {
            all_zero = false;
            break;
        }
    }
    
    if (all_zero) {
        printf("[Keystone4p] Driver coordinates are all zero, skip reget\n");
        projector_save_zero_keystone_4p_driver_points();
        hudi_display_close(hdl);
        return 0;  // All zero; do not update
    }
    
    // Coordinates from driver (already transformed coordinates)
    float driver_points[4][2];
    for (int i = 0; i < 4; i++) {
        driver_points[i][0] = keystone_info.point_info.point_rect[i][0];
        driver_points[i][1] = keystone_info.point_info.point_rect[i][1];
    }

    projector_save_keystone_4p_driver_points(driver_points);
    
    // Close HUDI handle (data already fetched)
    hudi_display_close(hdl);
    
    // Get current projection (flip) mode
    int flip_mode = projector_get_some_sys_param(P_FLIP_MODE);
    
    // Inverse transform: driver coordinates → user coordinates
    float user_points[4][2];
    inverse_transform_keystone_4p_by_flip_mode(
        flip_mode,
        driver_points, user_points,
        g_keystone_ctx.screen_width,
        g_keystone_ctx.screen_height);
    
    // Save back to factory settings
    projector_set_keystone_4p_points(user_points);
    
    // Recalculate steps using updated coordinates
    calculate_keystone_4p_steps();
    
    printf("[Keystone4p] Reget from driver: driver=(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f) -> user=(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)(%.1f,%.1f)\n",
           driver_points[0][0], driver_points[0][1],
           driver_points[1][0], driver_points[1][1],
           driver_points[2][0], driver_points[2][1],
           driver_points[3][0], driver_points[3][1],
           user_points[0][0], user_points[0][1],
           user_points[1][0], user_points[1][1],
           user_points[2][0], user_points[2][1],
           user_points[3][0], user_points[3][1]);
    
    return 0;
}

static int get_keystone_4p_from_driver(float driver_points[4][2])
{
    hudi_handle hdl = NULL;
    dis_4p_keystone_info_t keystone_info = {0};
    int ret = hudi_display_open(&hdl);

    if (ret != 0 || hdl == NULL) {
        printf("[Keystone4p] hudi_display_open failed: %d\n", ret);
        return -1;
    }

    keystone_info.distype = DIS_TYPE_HD;
    ret = hudi_display_keystone_4p_get(hdl, &keystone_info);
    if (ret != 0) {
        printf("[Keystone4p] hudi_display_keystone_4p_get failed: %d\n", ret);
        hudi_display_close(hdl);
        return -1;
    }

    hudi_display_close(hdl);

    for (int i = 0; i < 4; i++) {
        driver_points[i][0] = keystone_info.point_info.point_rect[i][0];
        driver_points[i][1] = keystone_info.point_info.point_rect[i][1];
    }

    return 0;
}

static int sync_keystone_4p_driver_from_driver(void)
{
    float driver_points[4][2];
    int mode = projector_get_keystone_4p_mode();

    if (mode == KEYSTONE_4P_MODE_POINT) {
        return 0;
    }

    if (mode == KEYSTONE_4P_MODE_ANGLE) {
        float yaw, pitch, roll;

        projector_get_keystone_4p_angle(&yaw, &pitch, &roll);
        if (yaw == 0.0f && pitch == 0.0f && roll == 0.0f) {
            return projector_save_zero_keystone_4p_driver_points();
        }
    }

    if (get_keystone_4p_from_driver(driver_points) != 0) {
        return -1;
    }

    return projector_save_keystone_4p_driver_points(driver_points);
}

#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
static void keystone_4p_driver_sync_get_wake_time(struct timespec *ts, int delay_ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += delay_ms / 1000;
    ts->tv_nsec += (delay_ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

static void *keystone_4p_driver_sync_thread_proc(void *arg)
{
    uint32_t wait_seq;

    (void)arg;

    pthread_mutex_lock(&g_keystone_4p_sync_mutex);
    for (;;) {
        while (g_keystone_4p_sync_request_seq == 0) {
            pthread_cond_wait(&g_keystone_4p_sync_cond, &g_keystone_4p_sync_mutex);
        }

        wait_seq = g_keystone_4p_sync_request_seq;
        for (;;) {
            struct timespec wake_time;
            int rc;

            keystone_4p_driver_sync_get_wake_time(&wake_time, KEYSTONE_4P_DRIVER_SYNC_DELAY_MS);
            rc = pthread_cond_timedwait(&g_keystone_4p_sync_cond,
                                        &g_keystone_4p_sync_mutex,
                                        &wake_time);
            if (g_keystone_4p_sync_request_seq != wait_seq) {
                wait_seq = g_keystone_4p_sync_request_seq;
                continue;
            }
            if (rc == ETIMEDOUT) {
                break;
            }
        }

        pthread_mutex_unlock(&g_keystone_4p_sync_mutex);
        sync_keystone_4p_driver_from_driver();
        pthread_mutex_lock(&g_keystone_4p_sync_mutex);

        if (g_keystone_4p_sync_request_seq == wait_seq) {
            g_keystone_4p_sync_request_seq = 0;
        }
    }
}

static void start_keystone_4p_driver_sync_thread(void)
{
    pthread_attr_t attr;

    if (g_keystone_4p_sync_thread_started) {
        return;
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&g_keystone_4p_sync_thread, &attr,
                       keystone_4p_driver_sync_thread_proc, NULL) != 0) {
        printf("[Keystone4p] Failed to create debounce sync thread\n");
        pthread_attr_destroy(&attr);
        return;
    }
    pthread_attr_destroy(&attr);
    g_keystone_4p_sync_thread_started = true;
}

static void schedule_keystone_4p_driver_sync(void)
{
    if (!g_keystone_4p_sync_thread_started) {
        start_keystone_4p_driver_sync_thread();
    }

    pthread_mutex_lock(&g_keystone_4p_sync_mutex);
    if (g_keystone_4p_sync_request_seq == UINT32_MAX) {
        g_keystone_4p_sync_request_seq = 1;
    } else {
        g_keystone_4p_sync_request_seq++;
    }
    pthread_cond_signal(&g_keystone_4p_sync_cond);
    pthread_mutex_unlock(&g_keystone_4p_sync_mutex);
}
#endif

/**
 * @brief Adjust coordinates of a single point (with boundary checks)
 */
static int adjust_keystone_4p_point_coord(keystone_4p_point_e point, keystone_4p_dir_e direction)
{
    float points[4][2];
    float old_points[4][2];
    float step_x, step_y;
    float min_scale = KEYSTONE_4P_MIN_SCALE / 100.0f;
    float min_width = g_keystone_ctx.screen_width * min_scale;
    float min_height = g_keystone_ctx.screen_height * min_scale;
    
    projector_get_keystone_4p_points(points);
    memcpy(old_points, points, sizeof(old_points));
    calculate_step_size(&step_x, &step_y);
    
    float *x = &points[point][0];
    float *y = &points[point][1];
    
    // Adjust coordinates according to direction
    switch (direction) {
        case KEYSTONE_4P_DIR_UP:
            *y -= step_y;
            break;
        case KEYSTONE_4P_DIR_DOWN:
            *y += step_y;
            break;
        case KEYSTONE_4P_DIR_LEFT:
            *x -= step_x;
            break;
        case KEYSTONE_4P_DIR_RIGHT:
            *x += step_x;
            break;
    }
    
    // Boundary checks (limits are different for each corner)
    switch (point) {
        case KEYSTONE_4P_POINT_TOP_LEFT:  // Top-left corner
            if (*x < 0) *x = 0;
            if (*x > points[KEYSTONE_4P_POINT_TOP_RIGHT][0] - min_width)
                *x = points[KEYSTONE_4P_POINT_TOP_RIGHT][0] - min_width;
            if (*y < 0) *y = 0;
            if (*y > points[KEYSTONE_4P_POINT_BOTTOM_LEFT][1] - min_height)
                *y = points[KEYSTONE_4P_POINT_BOTTOM_LEFT][1] - min_height;
            if (*x < 0) *x = 0;
            if (*y < 0) *y = 0;
            break;
            
        case KEYSTONE_4P_POINT_BOTTOM_LEFT:  // Bottom-left corner
            if (*x < 0) *x = 0;
            if (*x > points[KEYSTONE_4P_POINT_BOTTOM_RIGHT][0] - min_width)
                *x = points[KEYSTONE_4P_POINT_BOTTOM_RIGHT][0] - min_width;
            if (*y < points[KEYSTONE_4P_POINT_TOP_LEFT][1] + min_height)
                *y = points[KEYSTONE_4P_POINT_TOP_LEFT][1] + min_height;
            if (*y > g_keystone_ctx.screen_height)
                *y = g_keystone_ctx.screen_height;
            if (*x < 0) *x = 0;
            break;
            
        case KEYSTONE_4P_POINT_BOTTOM_RIGHT:  // Bottom-right corner
            if (*x < points[KEYSTONE_4P_POINT_BOTTOM_LEFT][0] + min_width)
                *x = points[KEYSTONE_4P_POINT_BOTTOM_LEFT][0] + min_width;
            if (*x > g_keystone_ctx.screen_width)
                *x = g_keystone_ctx.screen_width;
            if (*y < points[KEYSTONE_4P_POINT_TOP_RIGHT][1] + min_height)
                *y = points[KEYSTONE_4P_POINT_TOP_RIGHT][1] + min_height;
            if (*y > g_keystone_ctx.screen_height)
                *y = g_keystone_ctx.screen_height;
            break;
            
        case KEYSTONE_4P_POINT_TOP_RIGHT:  // Top-right corner
            if (*x < points[KEYSTONE_4P_POINT_TOP_LEFT][0] + min_width)
                *x = points[KEYSTONE_4P_POINT_TOP_LEFT][0] + min_width;
            if (*x > g_keystone_ctx.screen_width)
                *x = g_keystone_ctx.screen_width;
            if (*y < 0) *y = 0;
            if (*y > points[KEYSTONE_4P_POINT_BOTTOM_RIGHT][1] - min_height)
                *y = points[KEYSTONE_4P_POINT_BOTTOM_RIGHT][1] - min_height;
            if (*y < 0) *y = 0;
            break;
    }

    for (int i = 0; i < 4; i++) {
        if (old_points[i][0] != points[i][0] ||
            old_points[i][1] != points[i][1]) {
            // Save updated coordinates
            projector_set_keystone_4p_points(points);
            
            printf("[Keystone4p] Point=%d adjusted to (%.1f, %.1f)\n", point, *x, *y);
            
            return 0;
        }
    }
    
    return KEYSTONE_4P_ADJUST_NO_CHANGE;
}

/**
 * @brief Apply 4-point keystone parameters to hardware
 */
static int execute_set_keystone_4p(void)
{
    // Get user-space coordinates
    float user_points[4][2];
    projector_get_keystone_4p_points(user_points);
    
    if (keystone_4p_points_are_all_zero(user_points)) {
        printf("[Keystone4p] User points are all zero, skip set\n");
        projector_save_zero_keystone_4p_driver_points();
        return 0;
    }
    
    // Get current projection (flip) mode
    int flip_mode = projector_get_some_sys_param(P_FLIP_MODE);
    
    // Transform coordinates (user space → driver coordinates)
    float driver_points[4][2];
    transform_keystone_4p_by_flip_mode(
        flip_mode,
        user_points, driver_points,
        g_keystone_ctx.screen_width,
        g_keystone_ctx.screen_height);
    
    // Build HUDI parameter structure
    dis_4p_keystone_info_t keystone_param = {0};
    keystone_param.distype = DIS_TYPE_HD;
    keystone_param.enable[0] = true;   // VCP0
    keystone_param.enable[1] = true;
    keystone_param.enable[2] = true;
    keystone_param.angle_mode = false; // Use point_mode (4-point coordinates)
    
    for (int i = 0; i < 4; i++) {
        keystone_param.point_info.point_rect[i][0] = driver_points[i][0];
        keystone_param.point_info.point_rect[i][1] = driver_points[i][1];
    }
    
    // Open HUDI handle
    hudi_handle hdl = NULL;
    int ret = hudi_display_open(&hdl);
    if (ret != 0 || hdl == NULL) {
        printf("[Keystone4p] hudi_display_open failed: %d\n", ret);
        return -1;
    }
    
    // Call HUDI API
    ret = hudi_display_keystone_4p_set(hdl, &keystone_param);
    if (ret != 0) {
        printf("[Keystone4p] hudi_display_keystone_4p_set failed: %d\n", ret);
        hudi_display_close(hdl);
        return -1;
    }

    projector_save_keystone_4p_driver_points(driver_points);
    
    // Close HUDI handle
    hudi_display_close(hdl);
    
    printf("[Keystone4p] Applied: (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f) (%.1f,%.1f)\n",
           driver_points[0][0], driver_points[0][1],
           driver_points[1][0], driver_points[1][1],
           driver_points[2][0], driver_points[2][1],
           driver_points[3][0], driver_points[3][1]);
    
    return 0;
}

/**
 * @brief Apply angle-based keystone correction
 */
static int execute_set_keystone_angle(void)
{
    // Get user-space angles
    float user_yaw, user_pitch, user_roll;
    projector_get_keystone_4p_angle(&user_yaw, &user_pitch, &user_roll);
    
    // Get current projection mode and transform angles
    int flip_mode = projector_get_some_sys_param(P_FLIP_MODE);
    float driver_yaw, driver_pitch, driver_roll;
    
    transform_keystone_angle_by_flip_mode(
        flip_mode,
        user_yaw, user_pitch, user_roll,
        &driver_yaw, &driver_pitch, &driver_roll);
    
    // Build HUDI parameter structure
    dis_4p_keystone_info_t keystone_param = {0};
    keystone_param.distype = DIS_TYPE_HD;
    keystone_param.enable[0] = true;
    keystone_param.enable[1] = true;
    keystone_param.enable[2] = true;
    keystone_param.angle_mode = true;  // Use angle_mode
    keystone_param.angle_info.yaw = driver_yaw;
    keystone_param.angle_info.pitch = driver_pitch;
    keystone_param.angle_info.roll = driver_roll;
    
    // Open HUDI handle
    hudi_handle hdl = NULL;
    int ret = hudi_display_open(&hdl);
    if (ret != 0 || hdl == NULL) {
        printf("[KeystoneAngle] hudi_display_open failed: %d\n", ret);
        return -1;
    }
    
    // Call HUDI API
    ret = hudi_display_keystone_angle_set(hdl, &keystone_param);
    if (ret != 0) {
        printf("[KeystoneAngle] hudi_display_keystone_angle_set failed: %d\n", ret);
        hudi_display_close(hdl);
        return -1;
    }

    if (user_yaw == 0.0f && user_pitch == 0.0f && user_roll == 0.0f) {
        projector_save_zero_keystone_4p_driver_points();
#if ENABLE_KEYSTONE_4P_DRIVER_ASYNC_SYNC
    } else {
        hudi_display_close(hdl);
        schedule_keystone_4p_driver_sync();
        printf("[KeystoneAngle] Applied: yaw=%.1f pitch=%.1f roll=%.1f\n",
               driver_yaw, driver_pitch, driver_roll);
        return 0;
    }
#else
    } else {
        float driver_points[4][2];

        if (get_keystone_4p_from_driver(driver_points) == 0) {
            projector_save_keystone_4p_driver_points(driver_points);
        }
    }
#endif

    hudi_display_close(hdl);
    
    printf("[KeystoneAngle] Applied: yaw=%.1f pitch=%.1f roll=%.1f\n",
           driver_yaw, driver_pitch, driver_roll);
    
    // NOTE: If switching from angle mode back to 4-point mode, coordinates
    // should ideally be read back from driver and inversely converted. That
    // logic is currently handled elsewhere.
    
    return 0;
}

// ============================================================================
// API implementations
// ============================================================================
static int keystone_4p_init_screen_info(void)
{
    // Check chip capability
    if (api_get_chip_id() != CHIP_ID_HC17XX) {
        printf("[Keystone4p] Not supported on this chip\n");
        return -1;
    }
    
    // Open HUDI display device
    hudi_handle hdl = NULL;
    int ret = hudi_display_open(&hdl);
    if (ret != 0 || hdl == NULL) {
        printf("[Keystone4p] hudi_display_open failed: %d\n", ret);
        return -1;
    }
    
    // Get screen information
    dis_area_t screen_area = {0};
    ret = hudi_display_screen_info_get(hdl, DIS_TYPE_HD, &screen_area);
    if (ret != 0) {
        printf("[Keystone4p] hudi_display_screen_info_get failed\n");
        hudi_display_close(hdl);
        return -1;
    }
    
    // Close HUDI handle (screen information already fetched)
    hudi_display_close(hdl);
    
    g_keystone_ctx.screen_width = screen_area.w;
    g_keystone_ctx.screen_height = screen_area.h;
    
    // Initialize original coordinates (full-screen rectangle)
    g_keystone_ctx.original_points[0][0] = 0;
    g_keystone_ctx.original_points[0][1] = 0;
    g_keystone_ctx.original_points[1][0] = 0;
    g_keystone_ctx.original_points[1][1] = screen_area.h;
    g_keystone_ctx.original_points[2][0] = screen_area.w;
    g_keystone_ctx.original_points[2][1] = screen_area.h;
    g_keystone_ctx.original_points[3][0] = screen_area.w;
    g_keystone_ctx.original_points[3][1] = 0;
    
    printf("[Keystone4p] Initialized: screen=%ux%u\n", 
           g_keystone_ctx.screen_width, g_keystone_ctx.screen_height);
    
    return 0;
}

int keystone_4p_adjust_point(keystone_4p_point_e point, keystone_4p_dir_e direction)
{
    // If current mode is not 4-point (e.g. angle mode), re-fetch 4-point coordinates
    // from driver first so that switching from coarse (angle) to fine (4-point)
    // adjustment is smooth.
    int current_mode = projector_get_keystone_4p_mode();
    if (current_mode != KEYSTONE_4P_MODE_POINT) {
        printf("[Keystone4p] Current mode is %d, reget coordinates from driver\n", current_mode);
        if (reget_keystone_4p_from_driver() != 0) {
            printf("[Keystone4p] Failed to reget from driver, continue anyway\n");
            // 继续执行，不返回错误
        }
    }
    
    // Adjust coordinates
    int ret = adjust_keystone_4p_point_coord(point, direction);
    if (ret == KEYSTONE_4P_ADJUST_NO_CHANGE) {
        return 0;
    }
    if (ret != 0) {
        return -1;
    }
    
    // Update step counters
    update_steps_after_adjust(point, direction);
    
    // Switch to 4-point mode
    projector_set_keystone_4p_mode(KEYSTONE_4P_MODE_POINT);
    
    // Apply to hardware
    return execute_set_keystone_4p();
}

int keystone_4p_reset(void)
{
    // Reset coordinates to original values
    float reset_points[4][2];
    memcpy(reset_points, g_keystone_ctx.original_points, sizeof(float) * 4 * 2);
    projector_set_keystone_4p_points(reset_points);
    
    // Reset steps
    memset(g_keystone_ctx.steps, 0, sizeof(g_keystone_ctx.steps));
    
    projector_set_keystone_4p_angle(0, 0, 0);

    // Apply to hardware
    int ret = execute_set_keystone_4p();
    if (ret == 0) {
        projector_save_zero_keystone_4p_driver_points();
    }
    
    printf("[Keystone4p] Reset to original position\n");
    
    return ret;
}

int keystone_4p_adjust_angle(keystone_angle_type_e angle_type, keystone_angle_dir_e direction)
{
    // Get current angles
    float yaw, pitch, roll;
    float max_val;

    projector_get_keystone_4p_angle(&yaw, &pitch, &roll);
    
    // Adjust according to angle type and direction
    float *target_angle = NULL;
    switch (angle_type) {
        case KEYSTONE_ANGLE_YAW:
            target_angle = &yaw;
            max_val = KEYSTONE_ANGLE_MAX_YAW;
            break;
        case KEYSTONE_ANGLE_PITCH:
            target_angle = &pitch;
            max_val = KEYSTONE_ANGLE_MAX_PITCH;
            break;
        case KEYSTONE_ANGLE_ROLL:
            target_angle = &roll;
            max_val = KEYSTONE_ANGLE_MAX_ROLL;
            break;
    }
    
    if (target_angle) {
        if (direction == KEYSTONE_ANGLE_DIR_UP) {
            *target_angle += KEYSTONE_ANGLE_ADJUST_STEP;
        } else if (direction == KEYSTONE_ANGLE_DIR_DOWN) {
            *target_angle -= KEYSTONE_ANGLE_ADJUST_STEP;
        } else if (direction == KEYSTONE_ANGLE_DIR_RESET) {
            *target_angle = 0.0f;
        }
        
        // Clamp to range
        if (*target_angle > max_val) *target_angle = max_val;
        if (*target_angle < -max_val) *target_angle = -max_val;
    }
    
    // Save new angles
    projector_set_keystone_4p_angle(yaw, pitch, roll);
    
    // Switch to angle mode
    projector_set_keystone_4p_mode(KEYSTONE_4P_MODE_ANGLE);
    
    // Apply to hardware
    return execute_set_keystone_angle();
}

int keystone_4p_get_steps(keystone_4p_steps_t *steps_info)
{
    if (!steps_info) {
        return -1;
    }
    
    // If not currently in 4-point mode, sync latest coordinates from driver first
    int current_mode = projector_get_keystone_4p_mode();
    if (current_mode != KEYSTONE_4P_MODE_POINT) {
        printf("[Keystone4p] Get steps: current mode is %d, sync from driver first\n", current_mode);
        if (reget_keystone_4p_from_driver() == 0) {
            // Re-fetch succeeded, steps have already been updated
        } else {
            // Re-fetch failed; derive steps from current coordinates
            calculate_keystone_4p_steps();
        }
    } else {
        // 4-point mode: derive steps from coordinates
        calculate_keystone_4p_steps();
    }
    
    memcpy(steps_info->steps, g_keystone_ctx.steps, sizeof(int) * 4 * 2);
    
    return 0;
}

int keystone_4p_get_angle(int *yaw, int *pitch, int *roll)
{
    float yaw_f, pitch_f, roll_f;
    projector_get_keystone_4p_angle(&yaw_f, &pitch_f, &roll_f);
    
    if (yaw)   *yaw = (int)(yaw_f * 100.0f);
    if (pitch) *pitch = (int)(pitch_f * 100.0f);
    if (roll)  *roll = (int)(roll_f * 100.0f);
    
    return 0;
}

int keystone_4p_restore_on_boot(void)
{
    // Check chip capability
    if (api_get_chip_id() != CHIP_ID_HC17XX) {
        return -1;
    }
    
    if (keystone_4p_init_screen_info() != 0) {
        return -1;
    }
    
    int i;
    int mode = projector_get_keystone_4p_mode();
    
    if (mode == KEYSTONE_4P_MODE_POINT) {
        // 4-point mode: check if there are any non-zero coordinates
        float points[4][2];
        projector_get_keystone_4p_points(points);
        
        // Check if all coordinates are zero
        bool allZero = true;
        for (i = 0; i < 4; i++) {
            if (points[i][0] != 0 || points[i][1] != 0) {
                allZero = false;
                break;
            }
        }

        if (allZero) {
            // Initialize to original coordinates
            for (i = 0; i < 4; i++) {
                points[i][0] = g_keystone_ctx.original_points[i][0];
                points[i][1] = g_keystone_ctx.original_points[i][1];
                g_keystone_ctx.steps[i][0] = 0;
                g_keystone_ctx.steps[i][1] = 0;
            }
            projector_set_keystone_4p_points(points);
        }

        bool has_adjustment = false;
        for (i = 0; i < 4; i++) {
            if (points[i][0] != g_keystone_ctx.original_points[i][0] ||
                points[i][1] != g_keystone_ctx.original_points[i][1]) {
                has_adjustment = true;
                break;
            }
        }
        
        if (has_adjustment) {
            calculate_keystone_4p_steps();
            execute_set_keystone_4p();
            printf("[Keystone4p] Restored 4-point mode on boot\n");
        } else {
            projector_save_zero_keystone_4p_driver_points();
        }
        
    } else if (mode == KEYSTONE_4P_MODE_ANGLE) {
        // 角度模式：检查是否有非零角度
        float yaw, pitch, roll;
        projector_get_keystone_4p_angle(&yaw, &pitch, &roll);
        
        if (yaw != 0.0f || pitch != 0.0f || roll != 0.0f) {
            execute_set_keystone_angle();
            printf("[Keystone4p] Restored angle mode on boot\n");
        } else {
            projector_save_zero_keystone_4p_driver_points();
        }
    }
    
    return 0;
}

int keystone_4p_reapply_on_flip_mode_change(void)
{
    int mode = projector_get_keystone_4p_mode();

#if 1    //The keystone 4p display is unaffected by flipping
    if (mode == KEYSTONE_4P_MODE_POINT) {
        return reget_keystone_4p_from_driver();
    } else if (mode == KEYSTONE_4P_MODE_ANGLE) {
        int ret = reget_keystone_4p_from_driver();
        if (ret == 0) {
            projector_set_keystone_4p_mode(KEYSTONE_4P_MODE_POINT);
        }
        return ret;
    }
#else
    //The keystone 4p display refreshed by flipping
    if (mode == KEYSTONE_4P_MODE_POINT) {
        return execute_set_keystone_4p();
    } else if (mode == KEYSTONE_4P_MODE_ANGLE) {
        return execute_set_keystone_angle();
    }
#endif
    
    return 0;
}

#endif