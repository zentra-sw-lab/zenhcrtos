/**
 * @file keystone_transform.h
 * @brief Coordinate and angle transform helpers for 4-point keystone correction
 * @details Handle coordinate and angle transforms when projection (flip) mode changes.
 *
 * Ported from apps-hstudio-projector/display_flip.c
 */

#ifndef __KEYSTONE_TRANSFORM_H__
#define __KEYSTONE_TRANSFORM_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Forward-transform 4-point coordinates based on rotation and mirror parameters
 *
 * @param rotate_type    Rotation type (0=0°, 1=90°, 2=180°, 3=270°)
 * @param h_mirror       Horizontal mirror (0=none, 1=mirrored)
 * @param input_points   Input coordinates (user space) [4][2]
 * @param output_points  Output coordinates (driver space) [4][2]
 * @param screen_width   Screen width (physical resolution)
 * @param screen_height  Screen height (physical resolution)
 */
void transform_keystone_4p_by_display_params(
    int rotate_type,
    int h_mirror,
    float input_points[4][2],
    float output_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height);

/**
 * @brief Inverse-transform 4-point coordinates (driver→user) based on rotation and mirror
 *
 * @param rotate_type         Rotation type
 * @param h_mirror            Horizontal mirror
 * @param transformed_points  Transformed coordinates (driver space) [4][2]
 * @param original_points     Original coordinates (user space) [4][2]
 * @param screen_width        Screen width
 * @param screen_height       Screen height
 */
void inverse_transform_keystone_4p_by_display_params(
    int rotate_type,
    int h_mirror,
    float transformed_points[4][2],
    float original_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height);

/**
 * @brief Forward-transform angle parameters based on rotation and mirror
 *
 * @param rotate_type  Rotation type
 * @param h_mirror     Horizontal mirror
 * @param input_yaw    Input yaw angle
 * @param input_pitch  Input pitch angle
 * @param input_roll   Input roll angle
 * @param output_yaw   Output yaw angle
 * @param output_pitch Output pitch angle
 * @param output_roll  Output roll angle
 */
void transform_keystone_angle_by_display_params(
    int rotate_type,
    int h_mirror,
    float input_yaw, float input_pitch, float input_roll,
    float *output_yaw, float *output_pitch, float *output_roll);

/**
 * @brief Forward-transform 4-point coordinates based on projection mode (flip_mode)
 *
 * This is a compatibility helper that converts flip_mode into rotate+mirror parameters.
 *
 * @param flip_mode     Projection mode (FLIP_MODE_REAR, etc.)
 * @param input_points  Input coordinates [4][2]
 * @param output_points Output coordinates [4][2]
 * @param screen_width  Screen width
 * @param screen_height Screen height
 */
void transform_keystone_4p_by_flip_mode(
    int flip_mode,
    float input_points[4][2],
    float output_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height);

/**
 * @brief Inverse-transform 4-point coordinates based on projection mode
 *
 * @param flip_mode          Projection mode
 * @param transformed_points Transformed coordinates [4][2]
 * @param original_points    Original coordinates [4][2]
 * @param screen_width       Screen width
 * @param screen_height      Screen height
 */
void inverse_transform_keystone_4p_by_flip_mode(
    int flip_mode,
    float transformed_points[4][2],
    float original_points[4][2],
    uint16_t screen_width,
    uint16_t screen_height);

/**
 * @brief Transform angle parameters based on projection mode
 *
 * @param flip_mode    Projection mode
 * @param input_yaw    Input yaw angle
 * @param input_pitch  Input pitch angle
 * @param input_roll   Input roll angle
 * @param output_yaw   Output yaw angle
 * @param output_pitch Output pitch angle
 * @param output_roll  Output roll angle
 */
void transform_keystone_angle_by_flip_mode(
    int flip_mode,
    float input_yaw, float input_pitch, float input_roll,
    float *output_yaw, float *output_pitch, float *output_roll);

#ifdef __cplusplus
}
#endif

#endif /* __KEYSTONE_TRANSFORM_H__ */
