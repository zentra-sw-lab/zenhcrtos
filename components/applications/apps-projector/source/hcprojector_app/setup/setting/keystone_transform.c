/**
 * @file keystone_transform.c
 * @brief Implementation of coordinate transforms for 4-point keystone correction
 * @details Ported from apps-hstudio-projector/DisplayMgr/display_flip.c
 *
 * Core features:
 * - Forward transform: user coordinates → driver coordinates (rotation + mirror)
 * - Inverse transform: driver coordinates → user coordinates
 * - Angle transform: Euler angle rotation and mirroring
 */
#include "app_config.h"

#ifdef KEYSTONE_SUPPORT

#include "keystone_transform.h"
#include "factory_setting.h"
#include <string.h>
#include <stdio.h>

// Flip mode definitions (fallback, if not provided by factory_setting.h or app_config.h)
#ifndef FLIP_MODE_REAR
#define FLIP_MODE_REAR            0  // Rear projection on table (normal)
#define FLIP_MODE_CEILING_REAR    1  // Rear projection on ceiling
#define FLIP_MODE_FRONT           2  // Front projection on table
#define FLIP_MODE_CEILING_FRONT   3  // Front projection on ceiling
#endif

// ============================================================================
// Helper functions
// ============================================================================

/**
 * @brief Swap two float values
 */
static inline void swap_float(float *a, float *b)
{
    float temp = *a;
    *a = *b;
    *b = temp;
}

/**
 * @brief Swap coordinates of two 2D points
 */
static inline void swap_point(float p1[2], float p2[2])
{
    swap_float(&p1[0], &p2[0]);
    swap_float(&p1[1], &p2[1]);
}

#if 0
/**
 * @brief Get rotate and mirror parameters from flip_mode
 *
 * NOTE: Simplified implementation assuming no DTS-specific configuration.
 * If DTS configuration is needed, use get_rotate_by_flip_mode() and friends.
 */
static void get_rotate_mirror_from_flip_mode(int flip_mode, int *rotate, int *h_mirror)
{
    // Simplified mapping (assumes no DTS-specific override)
    switch (flip_mode) {
        case FLIP_MODE_REAR:            // Rear projection on table
            *rotate = 0;
            *h_mirror = 0;
            break;
        case FLIP_MODE_CEILING_REAR:    // Rear projection on ceiling
            *rotate = 2;  // 180°
            *h_mirror = 0;
            break;
        case FLIP_MODE_FRONT:           // Front projection on table
            *rotate = 0;
            *h_mirror = 1;
            break;
        case FLIP_MODE_CEILING_FRONT:   // Front projection on ceiling
            *rotate = 2;  // 180°
            *h_mirror = 1;
            break;
        default:
            *rotate = 0;
            *h_mirror = 0;
            break;
    }
}
#endif

// ============================================================================
// Core transform functions
// ============================================================================

/**
 * @brief Forward transform 4-point coordinates based on display parameters
 *
 * Transform order: 1) rotation  2) horizontal mirroring
 *
 * Point definition (counter-clockwise):
 *   Point 0 (x0,y0) = Top-Left
 *   Point 1 (x1,y1) = Bottom-Left
 *   Point 2 (x2,y2) = Bottom-Right
 *   Point 3 (x3,y3) = Top-Right
 */
void transform_keystone_4p_by_display_params(
    int rotate_type,
    int h_mirror,
    float input_points[4][2],
    float output_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height)
{
    float temp_points[4][2];
    float W = (float)screen_width;
    float H = (float)screen_height;

    // Step 1: apply rotation transform
    switch (rotate_type) {
        case 0:  // 0°: (x,y) → (x,y), A→x0 B→x1 C→x2 D→x3
            for (int i = 0; i < 4; i++) {
                temp_points[i][0] = input_points[i][0];
                temp_points[i][1] = input_points[i][1];
            }
            break;
            
        case 1:  // 90°: (x,y) → (y,W-x), A→x3 B→x0 C→x1 D→x2. The rotate of DTS IS 270°
            // New formula with scaling
            temp_points[0][0] = (H - input_points[1][1]) * W / H;  // (H-y)*W/H
            temp_points[0][1] = input_points[1][0] * H / W;        // x*H/W
            temp_points[1][0] = (H - input_points[2][1]) * W / H;
            temp_points[1][1] = input_points[2][0] * H / W;
            temp_points[2][0] = (H - input_points[3][1]) * W / H;
            temp_points[2][1] = input_points[3][0] * H / W;
            temp_points[3][0] = (H - input_points[0][1]) * W / H;
            temp_points[3][1] = input_points[0][0] * H / W;
            break;
            
        case 2:  // 180°: (x,y) → (W-x,H-y), A→x2 B→x3 C→x0 D→x1
            temp_points[0][0] = W - input_points[2][0];
            temp_points[0][1] = H - input_points[2][1];
            temp_points[1][0] = W - input_points[3][0];
            temp_points[1][1] = H - input_points[3][1];
            temp_points[2][0] = W - input_points[0][0];
            temp_points[2][1] = H - input_points[0][1];
            temp_points[3][0] = W - input_points[1][0];
            temp_points[3][1] = H - input_points[1][1];
            break;
            
        case 3:  // 270°: (x,y) → (H-y,x), A→x1 B→x2 C→x3 D→x0. . The rotate of DTS IS 90°
            // New formula with scaling
            temp_points[0][0] = input_points[3][1] * W / H;              // y*W/H
            temp_points[0][1] = (W - input_points[3][0]) * H / W;        // (W-x)*H/W
            temp_points[1][0] = input_points[0][1] * W / H;
            temp_points[1][1] = (W - input_points[0][0]) * H / W;
            temp_points[2][0] = input_points[1][1] * W / H;
            temp_points[2][1] = (W - input_points[1][0]) * H / W;
            temp_points[3][0] = input_points[2][1] * W / H;
            temp_points[3][1] = (W - input_points[2][0]) * H / W;
            break;
            
        default:  // Default: no transform
            memcpy(temp_points, input_points, sizeof(float) * 4 * 2);
            break;
    }

	/*
   	printf("[Keystone4p] mid temp: (x0,y0)(%.0f,%.0f) (x1,y1)(%.0f,%.0f) (x2,y2)(%.0f,%.0f) (x3,y3)(%.0f,%.0f)\n",
		temp_points[0][0], temp_points[0][1],
		temp_points[1][0], temp_points[1][1],
		temp_points[2][0], temp_points[2][1],
		temp_points[3][0], temp_points[3][1]);
	*/

    // Step 2: apply horizontal mirroring
    if (h_mirror) {
        // New mirroring logic: directly use screen width and reorder points
        output_points[0][0] = W - temp_points[3][0];
        output_points[0][1] = temp_points[3][1];
        output_points[1][0] = W - temp_points[2][0];
        output_points[1][1] = temp_points[2][1];
        output_points[2][0] = W - temp_points[1][0];
        output_points[2][1] = temp_points[1][1];
        output_points[3][0] = W - temp_points[0][0];
        output_points[3][1] = temp_points[0][1];
    } else {
        memcpy(output_points, temp_points, sizeof(float) * 4 * 2);
    }
}

/**
 * @brief Inverse-transform 4-point coordinates (driver → user) by display parameters
 */
void inverse_transform_keystone_4p_by_display_params(
    int rotate_type,
    int h_mirror,
    float transformed_points[4][2],
    float original_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height)
{
    float temp_points[4][2];
    float W = (float)screen_width;
    float H = (float)screen_height;
    
    // Step 1: inverse horizontal mirroring
    if (h_mirror) {
        // Forward transform always keeps driver-space X range normalized to screen_width,
        // even for rotate=90/270, so inverse mirror must use the same width baseline.
        uint16_t mirror_width = screen_width;
        
        // First restore point order: x0↔x3, x1↔x2
        float swapped_points[4][2];
        memcpy(swapped_points, transformed_points, sizeof(float) * 4 * 2);
        swap_point(swapped_points[0], swapped_points[3]);
        swap_point(swapped_points[1], swapped_points[2]);
        
        // Then apply mirror reversal
        for (int i = 0; i < 4; i++) {
            temp_points[i][0] = mirror_width - swapped_points[i][0];
            temp_points[i][1] = swapped_points[i][1];
        }
    } else {
        memcpy(temp_points, transformed_points, sizeof(float) * 4 * 2);
    }
    
    // Step 2: inverse rotation transform
    switch (rotate_type) {
        case 0:  // 0°: (x,y) → (x,y)
            memcpy(original_points, temp_points, sizeof(float) * 4 * 2);
            break;
            
        case 1:  // 90° inverse: (y,W-x) → (x,y), x0→B x1→C x2→D x3→A
            // New formula with scaling
            original_points[0][0] = temp_points[3][1] * W / H;                        // y'*W/H
            original_points[0][1] = H - (temp_points[3][0] * H / W);                  // H - (x'*H/W)
            original_points[1][0] = temp_points[0][1] * W / H;
            original_points[1][1] = H - (temp_points[0][0] * H / W);
            original_points[2][0] = temp_points[1][1] * W / H;
            original_points[2][1] = H - (temp_points[1][0] * H / W);
            original_points[3][0] = temp_points[2][1] * W / H;
            original_points[3][1] = H - (temp_points[2][0] * H / W);
            break;
            
        case 2:  // 180° inverse: (W-x,H-y) → (x,y), x0→C x1→D x2→A x3→B
            original_points[0][0] = W - temp_points[2][0];
            original_points[0][1] = H - temp_points[2][1];
            original_points[1][0] = W - temp_points[3][0];
            original_points[1][1] = H - temp_points[3][1];
            original_points[2][0] = W - temp_points[0][0];
            original_points[2][1] = H - temp_points[0][1];
            original_points[3][0] = W - temp_points[1][0];
            original_points[3][1] = H - temp_points[1][1];
            break;
            
        case 3:  // 270° inverse: (H-y,x) → (x,y), x0→D x1→A x2→B x3→C
            // New formula with scaling
            original_points[0][0] = W - (temp_points[1][1] * W / H);                  // W - (y'*W/H)
            original_points[0][1] = temp_points[1][0] * H / W;                        // x'*H/W
            original_points[1][0] = W - (temp_points[2][1] * W / H);
            original_points[1][1] = temp_points[2][0] * H / W;
            original_points[2][0] = W - (temp_points[3][1] * W / H);
            original_points[2][1] = temp_points[3][0] * H / W;
            original_points[3][0] = W - (temp_points[0][1] * W / H);
            original_points[3][1] = temp_points[0][0] * H / W;
            break;
            
        default:
            memcpy(original_points, temp_points, sizeof(float) * 4 * 2);
            break;
    }
}

/**
 * @brief Forward-transform keystone angles according to display parameters
 */
void transform_keystone_angle_by_display_params(
    int rotate_type,
    int h_mirror,
    float input_yaw, float input_pitch, float input_roll,
    float *output_yaw, float *output_pitch, float *output_roll)
{
    float temp_yaw, temp_pitch, temp_roll;
    
    // Step 1: apply rotation effect on angles
    switch (rotate_type) {
        case 0:  // 0°: no transform
            temp_yaw = input_yaw;
            temp_pitch = input_pitch;
            temp_roll = input_roll;
            break;
            
        case 1:  // 90°: X-axis→Y-axis, Y-axis→-X-axis
            temp_yaw = -input_pitch;
            temp_pitch = input_yaw;
            temp_roll = input_roll;
            break;
            
        case 2:  // 180°: X-axis→-X-axis, Y-axis→-Y-axis
            temp_yaw = -input_yaw;
            temp_pitch = -input_pitch;
            temp_roll = input_roll;
            break;
            
        case 3:  // 270°: X-axis→-Y-axis, Y-axis→X-axis
            temp_yaw = input_pitch;
            temp_pitch = -input_yaw;
            temp_roll = input_roll;
            break;

        default:
            temp_yaw = input_yaw;
            temp_pitch = input_pitch;
            temp_roll = input_roll;
            break;
    }
    
    // Step 2: apply horizontal mirroring
    if (h_mirror) {
        *output_yaw = -temp_yaw;
        *output_pitch = temp_pitch;
        *output_roll = -temp_roll;
    } else {
        *output_yaw = temp_yaw;
        *output_pitch = temp_pitch;
        *output_roll = temp_roll;
    }
}

extern void get_rotate_mirror_from_flip_mode(flip_mode_e mode, int *rotate, int *fbdev_rotate, int *h_flip, int *v_flip);

// ============================================================================
// Compatibility helpers (based on flip_mode)
// ============================================================================

void transform_keystone_4p_by_flip_mode(
    int flip_mode,
    float input_points[4][2],
    float output_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height)
{
    int rotate, fb_rotate, h_mirror, v_mirror;
    get_rotate_mirror_from_flip_mode(flip_mode, &rotate, &fb_rotate, &h_mirror, &v_mirror);
    
    transform_keystone_4p_by_display_params(
        rotate, h_mirror,
        input_points, output_points,
        screen_width, screen_height);
}

void inverse_transform_keystone_4p_by_flip_mode(
    int flip_mode,
    float transformed_points[4][2],
    float original_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height)
{
    int rotate, fb_rotate, h_mirror, v_mirror;
    get_rotate_mirror_from_flip_mode(flip_mode, &rotate, &fb_rotate, &h_mirror, &v_mirror);
    
    inverse_transform_keystone_4p_by_display_params(
        rotate, h_mirror,
        transformed_points, original_points,
        screen_width, screen_height);
}

void transform_keystone_angle_by_flip_mode(
    int flip_mode,
    float input_yaw, float input_pitch, float input_roll,
    float *output_yaw, float *output_pitch, float *output_roll)
{
    int rotate, fb_rotate, h_mirror, v_mirror;
    get_rotate_mirror_from_flip_mode(flip_mode, &rotate, &fb_rotate, &h_mirror, &v_mirror);
    
    transform_keystone_angle_by_display_params(
        rotate, h_mirror,
        input_yaw, input_pitch, input_roll,
        output_yaw, output_pitch, output_roll);
}

#endif