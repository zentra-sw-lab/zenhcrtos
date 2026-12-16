/**
 * @file keystone_4p_core.h
 * @brief Core logic module for 4-point keystone correction
 * @details Ported from apps-hstudio-projector/DisplayMgr/display_mgr.c
 *
 * Main features:
 * - 4-point coordinate adjustment (with boundary checks and step calculation)
 * - Angle parameter adjustment (yaw / pitch / roll)
 * - Steps counter management
 * - HUDI API encapsulation
 * - Automatic restore on system boot
 */

#ifndef __KEYSTONE_4P_CORE_H__
#define __KEYSTONE_4P_CORE_H__

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// Constants
// ============================================================================

// Step size: 1% of screen dimension per adjustment
#define KEYSTONE_4P_ADJUST_STEP   1.0f
// Minimum scaling: 70% of full screen
#define KEYSTONE_4P_MIN_SCALE    55.0f//70.0f
// Angle adjustment step: 0.5 degree per step
#define KEYSTONE_ANGLE_ADJUST_STEP  0.5f

#define KEYSTONE_ANGLE_MAX_YAW      45
#define KEYSTONE_ANGLE_MAX_PITCH    45
#define KEYSTONE_ANGLE_MAX_ROLL     90     

// ============================================================================
// Enumerations
// ============================================================================

/**
 * @brief Direction for 4-point coordinate adjustment
 */
typedef enum {
    KEYSTONE_4P_DIR_UP = 0,
    KEYSTONE_4P_DIR_DOWN,
    KEYSTONE_4P_DIR_LEFT,
    KEYSTONE_4P_DIR_RIGHT,
} keystone_4p_dir_e;

/**
 * @brief Point index for 4-point keystone (corresponds to driver coordinates)
 */
typedef enum {
    KEYSTONE_4P_POINT_TOP_LEFT = 0,     ///< Top-left corner (x0,y0)
    KEYSTONE_4P_POINT_BOTTOM_LEFT,      ///< Bottom-left corner (x1,y1)
    KEYSTONE_4P_POINT_BOTTOM_RIGHT,     ///< Bottom-right corner (x2,y2)
    KEYSTONE_4P_POINT_TOP_RIGHT,        ///< Top-right corner (x3,y3)
} keystone_4p_point_e;

/**
 * @brief Angle type for keystone correction
 */
typedef enum {
    KEYSTONE_ANGLE_YAW = 0,    ///< Yaw (horizontal / left-right)
    KEYSTONE_ANGLE_PITCH,      ///< Pitch (vertical / up-down)
    KEYSTONE_ANGLE_ROLL,       ///< Roll (rotation)
} keystone_angle_type_e;

/**
 * @brief Direction for angle adjustment
 */
typedef enum {
    KEYSTONE_ANGLE_DIR_DOWN = 0,  ///< Decrease
    KEYSTONE_ANGLE_DIR_UP,        ///< Increase
    KEYSTONE_ANGLE_DIR_RESET,     ///< Reset to 0
} keystone_angle_dir_e;

// ============================================================================
// Data structures
// ============================================================================

/**
 * @brief Step information for 4-point keystone
 */
typedef struct {
    int steps[4][2];  ///< [point index][X/Y direction]
} keystone_4p_steps_t;

/**
 * @brief Angle information (integer values ×100)
 */
typedef struct {
    int yaw;    ///< yaw × 100
    int pitch;  ///< pitch × 100
    int roll;   ///< roll × 100
} keystone_angle_info_t;

// ============================================================================
// API prototypes
// ============================================================================

/**
 * @brief Adjust 4-point keystone coordinates
 *
 * @param point     Point to adjust
 * @param direction Adjustment direction
 * @return 0 on success, -1 on failure
 */
int keystone_4p_adjust_point(keystone_4p_point_e point, keystone_4p_dir_e direction);

/**
 * @brief Reset all 4 points to original rectangle
 *
 * @return 0 on success, -1 on failure
 */
int keystone_4p_reset(void);

/**
 * @brief Adjust angle parameters
 *
 * @param angle_type Angle type (yaw/pitch/roll)
 * @param direction  Adjustment direction (increase/decrease/reset)
 * @return 0 on success, -1 on failure
 */
int keystone_4p_adjust_angle(keystone_angle_type_e angle_type, keystone_angle_dir_e direction);

/**
 * @brief Query 4-point adjustment step counters
 *
 * @param steps_info Output step information
 * @return 0 on success, -1 on failure
 */
int keystone_4p_get_steps(keystone_4p_steps_t *steps_info);

/**
 * @brief Query angle parameters (integer ×100)
 *
 * @param yaw    Output yaw×100
 * @param pitch  Output pitch×100
 * @param roll   Output roll×100
 * @return 0 on success, -1 on failure
 */
int keystone_4p_get_angle(int *yaw, int *pitch, int *roll);

/**
 * @brief Restore 4-point keystone state at system boot
 *
 * Automatically restores keystone correction based on saved mode and parameters.
 *
 * @return 0 on success, -1 on failure
 */
int keystone_4p_restore_on_boot(void);

/**
 * @brief Re-apply keystone settings after flip mode (projection mode) changes
 *
 * @return 0 on success, -1 on failure
 */
int keystone_4p_reapply_on_flip_mode_change(void);

/**
 * @brief Refresh 4-point keystone step labels when UI window is visible
 */
void keystone_4p_refresh_steps_display(void);

#ifdef __cplusplus
}
#endif

#endif /* __KEYSTONE_4P_CORE_H__ */
