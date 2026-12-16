/**
 * @file keystone_4p.c
 * @brief 4-point keystone correction adjustment interface
 * @details Ported from apps-hstudio-projector/actions_idd_setting_keystone_4p.cpp
 * 
 * UI Layout:
 * - 4 direction buttons (top-left, top-right, bottom-left, bottom-right)
 * - Center circular indicator + direction arrows
 * - Bottom reset and exit buttons
 * - Real-time Steps value display
 */

#include "app_config.h"

#ifdef KEYSTONE_SUPPORT

#include "setup.h"
#include "screen.h"
#include "factory_setting.h"
#include "com_api.h"
#include "osd_com.h"
#include "keystone_4p_core.h"
#include "key_event.h"
#include "lvgl/lvgl.h"
#include <stdio.h>
#include <string.h>

// ============================================================================
// Image resource references (from ui_rsc/1280x720/image/setup/keystone/)
// ============================================================================

// Declare image resources (defined in corresponding .c files)
LV_IMG_DECLARE(img_idb_dirs_normal);        // 4-direction normal image
LV_IMG_DECLARE(img_idb_dirs_focus);  // 4-direction focus image
LV_IMG_DECLARE(img_idb_dir_left);        // Left arrow
LV_IMG_DECLARE(img_idb_dir_right);       // Right arrow
LV_IMG_DECLARE(img_idb_dir_up);          // Up arrow
LV_IMG_DECLARE(img_idb_dir_down);        // Down arrow
LV_IMG_DECLARE(img_idb_keystone_circle);      // Circular background
LV_IMG_DECLARE(img_idb_keystone_angle);       // Angle icon (optional)

// ============================================================================
// Color definitions
// ============================================================================

#define KEYSTONE_4P_BG_COLOR       lv_color_hex(0x7092bf)  // Background color
#define KEYSTONE_4P_BORDER_COLOR   lv_color_hex(0xe1e3e5)  // Border color
#define KEYSTONE_4P_TEXT_COLOR     lv_color_white()        // Text color

// ============================================================================
// Focus ID enumeration (defined using X-Macro)
// ============================================================================

enum {
	DIR_UP = 0,
	DIR_DOWN,
	DIR_LEFT,
	DIR_RIGHT
};

// X-Macro: Define focus mapping relationships
// X(id_index, id_up, id_down, id_left, id_right)
#define KEYSTONE_4P_FOCUS_MAP() \
	X(FOCUS_LEFT_TOP,     FOCUS_RESET,       FOCUS_LEFT_BOTTOM,  FOCUS_EXIT,         FOCUS_RIGHT_TOP)    \
	X(FOCUS_RIGHT_TOP,    FOCUS_EXIT,        FOCUS_RIGHT_BOTTOM, FOCUS_LEFT_TOP,     FOCUS_LEFT_BOTTOM)  \
	X(FOCUS_LEFT_BOTTOM,  FOCUS_LEFT_TOP,    FOCUS_RESET,        FOCUS_RIGHT_TOP,    FOCUS_RIGHT_BOTTOM) \
	X(FOCUS_RIGHT_BOTTOM, FOCUS_RIGHT_TOP,   FOCUS_EXIT,         FOCUS_LEFT_BOTTOM,  FOCUS_RESET)        \
	X(FOCUS_RESET,        FOCUS_LEFT_BOTTOM, FOCUS_LEFT_TOP,     FOCUS_RIGHT_BOTTOM, FOCUS_EXIT)         \
	X(FOCUS_EXIT,         FOCUS_RIGHT_BOTTOM,FOCUS_RIGHT_TOP,    FOCUS_RESET,        FOCUS_LEFT_TOP)

// Generate enumeration
enum {
#define X(idx, up, down, left, right) idx,
	KEYSTONE_4P_FOCUS_MAP()
#undef X
	FOCUS_COUNT
};

// Generate focus mapping table
static const int g_focus_navigation[FOCUS_COUNT][4] = {
#define X(idx, up, down, left, right) { up, down, left, right },
	KEYSTONE_4P_FOCUS_MAP()
#undef X
};

extern lv_timer_t *timer_setting;
// ============================================================================
// Global variables
// ============================================================================

static lv_obj_t *g_keystone_4p_window = NULL;  // Window container
static lv_obj_t *g_btn_dirs[4] = {NULL};       // 4 direction buttons
static lv_obj_t *g_img_cycle = NULL;           // Center circle
static lv_obj_t *g_img_arrow_h = NULL;         // Horizontal arrow
static lv_obj_t *g_img_arrow_v = NULL;         // Vertical arrow
static lv_obj_t *g_label_steps_x = NULL;       // X direction steps display
static lv_obj_t *g_label_steps_y = NULL;       // Y direction steps display
static lv_obj_t *g_btn_reset = NULL;           // Reset button
static lv_obj_t *g_btn_exit = NULL;            // Exit button

static lv_group_t *g_keystone_4p_group = NULL;  // Focus group
static lv_group_t *g_prev_group = NULL;         // Saved group before entry
static lv_obj_t *g_prev_obj = NULL;             // Saved focus object before entry

static int g_current_focus = FOCUS_LEFT_TOP;   // Current focus
static bool g_edit_mode = false;                // Edit mode flag

static void keystone_4p_window_destroy(void);

// Array of all focusable objects (in focus ID order: 4 direction buttons, reset, exit)
static lv_obj_t* get_focusable_obj(int focus_id)
{
	switch (focus_id) {
		case FOCUS_LEFT_TOP:     return g_btn_dirs[0];
		case FOCUS_RIGHT_TOP:    return g_btn_dirs[1];
		case FOCUS_LEFT_BOTTOM:  return g_btn_dirs[2];
		case FOCUS_RIGHT_BOTTOM: return g_btn_dirs[3];
		case FOCUS_RESET:        return g_btn_reset;
		case FOCUS_EXIT:         return g_btn_exit;
		default:                 return NULL;
	}
}

// Get focus ID from object
static int get_focus_id_from_obj(lv_obj_t *obj)
{
	if (!obj) return -1;
	
	for (int i = 0; i < FOCUS_COUNT; i++) {
		if (get_focusable_obj(i) == obj) {
			return i;
		}
	}
	return -1;
}

// Direction icon mapping table [focus_id] = {horizontal arrow, vertical arrow}
static const struct {
	const lv_img_dsc_t *h_arrow;
	const lv_img_dsc_t *v_arrow;
} g_arrow_map[4] = {
	{&img_idb_dir_right, &img_idb_dir_down},  // Top-left: right, down
	{&img_idb_dir_left,  &img_idb_dir_down},  // Top-right: left, down
	{&img_idb_dir_right, &img_idb_dir_up},    // Bottom-left: right, up
	{&img_idb_dir_left,  &img_idb_dir_up},    // Bottom-right: left, up
};

// Mapping from focus ID to step index
static const int g_focus_to_steps_idx[4] = {
	0,  // FOCUS_LEFT_TOP     → steps[0]
	3,  // FOCUS_RIGHT_TOP    → steps[3]
	1,  // FOCUS_LEFT_BOTTOM  → steps[1]
	2,  // FOCUS_RIGHT_BOTTOM → steps[2]
};

// ============================================================================
// Helper functions
// ============================================================================

static inline bool is_direction_button(int focus_id)
{
	return (focus_id >= FOCUS_LEFT_TOP && focus_id <= FOCUS_RIGHT_BOTTOM);
}

// ============================================================================
// UI update functions
// ============================================================================

/**
 * @brief Update direction button image (normal/focus)
 */
static void update_button_image(int focus_id, bool highlight)
{
	if (!is_direction_button(focus_id) || !g_btn_dirs[focus_id])
		return;

	lv_obj_t *img = lv_obj_get_child(g_btn_dirs[focus_id], 0);
	if (img) {
		lv_img_set_src(img, highlight ? &img_idb_dirs_focus : &img_idb_dirs_normal);
	}
}

/**
 * @brief Update direction arrows in center circle
 */
static void update_direction_arrows(int focus_id)
{
	if (!is_direction_button(focus_id))
		return;

	if (g_img_arrow_h && g_img_arrow_v) {
		lv_img_set_src(g_img_arrow_h, g_arrow_map[focus_id].h_arrow);
		lv_img_set_src(g_img_arrow_v, g_arrow_map[focus_id].v_arrow);
	}
}

/**
 * @brief Update cycle control visibility
 */
static void update_cycle_visibility(int focus_id)
{
	if (!g_img_cycle)
		return;

	if (is_direction_button(focus_id)) {
		lv_obj_clear_flag(g_img_cycle, LV_OBJ_FLAG_HIDDEN);
		if (g_img_arrow_h) lv_obj_clear_flag(g_img_arrow_h, LV_OBJ_FLAG_HIDDEN);
		if (g_img_arrow_v) lv_obj_clear_flag(g_img_arrow_v, LV_OBJ_FLAG_HIDDEN);
		if (g_label_steps_x) lv_obj_clear_flag(g_label_steps_x, LV_OBJ_FLAG_HIDDEN);
		if (g_label_steps_y) lv_obj_clear_flag(g_label_steps_y, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(g_img_cycle, LV_OBJ_FLAG_HIDDEN);
		if (g_img_arrow_h) lv_obj_add_flag(g_img_arrow_h, LV_OBJ_FLAG_HIDDEN);
		if (g_img_arrow_v) lv_obj_add_flag(g_img_arrow_v, LV_OBJ_FLAG_HIDDEN);
		if (g_label_steps_x) lv_obj_add_flag(g_label_steps_x, LV_OBJ_FLAG_HIDDEN);
		if (g_label_steps_y) lv_obj_add_flag(g_label_steps_y, LV_OBJ_FLAG_HIDDEN);
	}
}

/**
 * @brief Update steps display
 */
static void update_steps_display(int focus_id)
{
	if (!is_direction_button(focus_id))
		return;

	keystone_4p_steps_t steps_info;
	if (keystone_4p_get_steps(&steps_info) != 0) {
		return;
	}

	int idx = g_focus_to_steps_idx[focus_id];
	
	if (g_label_steps_x) {
		lv_label_set_text_fmt(g_label_steps_x, "%d", steps_info.steps[idx][0]);
	}
	if (g_label_steps_y) {
		lv_label_set_text_fmt(g_label_steps_y, "%d", steps_info.steps[idx][1]);
	}
}

void keystone_4p_refresh_steps_display(void)
{
	if (!g_keystone_4p_window || !lv_obj_is_valid(g_keystone_4p_window))
		return;

	update_cycle_visibility(g_current_focus);
	update_direction_arrows(g_current_focus);
	update_steps_display(g_current_focus);
	lv_obj_invalidate(g_keystone_4p_window);
}

/**
 * @brief Unified update when focus changes
 * @param new_focus New focus ID (g_current_focus is still the old focus at this point)
 */
static void on_focus_changed(int new_focus)
{
	// In browse mode, ensure all direction buttons show normal image
	if (!g_edit_mode) {
		// Restore old focus button image (g_current_focus is the old focus)
		if (is_direction_button(g_current_focus)) {
			update_button_image(g_current_focus, false);  // Restore normal image
		}
		// Update new focus button image (browse mode shows normal)
		if (is_direction_button(new_focus)) {
			update_button_image(new_focus, false);  // Show normal image
		}
	}
	// Note: In edit mode, images are managed by enter_edit_mode/exit_edit_mode, not handled here
	
	update_cycle_visibility(new_focus);
	update_direction_arrows(new_focus);
	update_steps_display(new_focus);
}

// ============================================================================
// UI creation functions
// ============================================================================

/**
 * @brief Create 4 direction buttons
 */
static void create_direction_buttons(lv_obj_t *parent)
{
	// Position definition [focus_id] = {x, y} (relative to 1280x720)
	// static const struct {
	// 	lv_coord_t x, y;
	// } positions[4] = {
	// 	{110, 90},    // Top-left
	// 	{1050, 90},   // Top-right
	// 	{110, 530},   // Bottom-left
	// 	{1050, 530},  // Bottom-right
	// };
	static const struct {
		lv_coord_t x, y;
	} positions[4] = {
		{ LV_PCT(2), LV_PCT(2) },    // Top-left
		{ LV_PCT(92), LV_PCT(2) },   // Top-right
		{ LV_PCT(2), LV_PCT(84) },   // Bottom-left
		{ LV_PCT(92), LV_PCT(84) },  // Bottom-right
	};
	
	for (int i = 0; i < 4; i++) {
		g_btn_dirs[i] = lv_obj_create(parent);
		lv_obj_set_size(g_btn_dirs[i], 80, 80);
		lv_obj_set_pos(g_btn_dirs[i], positions[i].x, positions[i].y);
		lv_obj_set_style_bg_opa(g_btn_dirs[i], LV_OPA_TRANSP, 0);
		// Set rectangular border: width 4, color 0xe1e3e5 (shown in browse mode)
		lv_obj_set_style_border_width(g_btn_dirs[i], 4, 0);
		lv_obj_set_style_border_color(g_btn_dirs[i], KEYSTONE_4P_BORDER_COLOR, LV_PART_MAIN | LV_STATE_FOCUSED);
		lv_obj_set_style_border_opa(g_btn_dirs[i], LV_OPA_COVER, LV_PART_MAIN | LV_STATE_FOCUSED);
		lv_obj_set_style_border_opa(g_btn_dirs[i], LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
		lv_obj_clear_flag(g_btn_dirs[i], LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_add_flag(g_btn_dirs[i], LV_OBJ_FLAG_CLICKABLE);
		
		// Add image (initial state is normal)
		lv_obj_t *img = lv_img_create(g_btn_dirs[i]);
		lv_img_set_src(img, &img_idb_dirs_normal);
		lv_obj_center(img);
	}
}

/**
 * @brief Create center circle and direction indicators
 */
static void create_center_indicators(lv_obj_t *parent)
{
	// Center circular background
	g_img_cycle = lv_img_create(parent);
	lv_img_set_src(g_img_cycle, &img_idb_keystone_circle);
	lv_obj_center(g_img_cycle);
	
	// Horizontal arrow (initial is right arrow)
	g_img_arrow_h = lv_img_create(g_img_cycle);
	lv_img_set_src(g_img_arrow_h, &img_idb_dir_right);
	lv_obj_align(g_img_arrow_h, LV_ALIGN_TOP_LEFT, LV_PCT(20), LV_PCT(11));

	// Steps display (inside circle)
	g_label_steps_x = lv_label_create(parent);
	lv_label_set_text(g_label_steps_x, "0");
	lv_obj_set_style_text_color(g_label_steps_x, KEYSTONE_4P_TEXT_COLOR, 0);
	lv_obj_set_style_text_font(g_label_steps_x, osd_font_get(FONT_NORMAL), 0);
	lv_obj_align_to(g_label_steps_x, g_img_arrow_h, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
	
	// Vertical arrow (initial is down arrow)
	g_img_arrow_v = lv_img_create(g_img_cycle);
	lv_img_set_src(g_img_arrow_v, &img_idb_dir_down);
	lv_obj_align(g_img_arrow_v, LV_ALIGN_BOTTOM_LEFT, LV_PCT(20), LV_PCT(-11));
	
	g_label_steps_y = lv_label_create(parent);
	lv_label_set_text(g_label_steps_y, "0");
	lv_obj_set_style_text_color(g_label_steps_y, KEYSTONE_4P_TEXT_COLOR, 0);
	lv_obj_set_style_text_font(g_label_steps_y, osd_font_get(FONT_NORMAL), 0);
	lv_obj_align_to(g_label_steps_y, g_img_arrow_v, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
}

/**
 * @brief Create control buttons (reset, exit)
 */
static void create_control_buttons(lv_obj_t *parent)
{
	// Reset button (border width 4, color 0xe1e3e5)
	g_btn_reset = lv_btn_create(parent);
	lv_obj_set_size(g_btn_reset, LV_PCT(15), LV_PCT(8));
	lv_obj_set_pos(g_btn_reset, 350, 635);

	lv_obj_set_style_bg_color(g_btn_reset, lv_color_hex(0x4dd0e1), LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_bg_opa(g_btn_reset, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_border_color(g_btn_reset, KEYSTONE_4P_BORDER_COLOR, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_border_opa(g_btn_reset, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_bg_opa(g_btn_reset, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_border_opa(g_btn_reset, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_border_width(g_btn_reset, 4, 0);  // Border width 4
	lv_obj_add_flag(g_btn_reset, LV_OBJ_FLAG_CLICKABLE);

	lv_obj_t *label_reset = lv_label_create(g_btn_reset);
	set_label_text2(label_reset, STR_RESET, FONT_NORMAL);
	lv_obj_set_style_text_color(label_reset, KEYSTONE_4P_TEXT_COLOR, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_text_color(label_reset, lv_color_black(), LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_center(label_reset);
	
	// Exit button (border width 4, color 0xe1e3e5)
	g_btn_exit = lv_btn_create(parent);
	lv_obj_set_size(g_btn_exit, LV_PCT(15), LV_PCT(8));
	lv_obj_set_pos(g_btn_exit, 750, 635);

	lv_obj_set_style_bg_color(g_btn_exit, lv_color_hex(0x4dd0e1), LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_bg_opa(g_btn_exit, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_border_color(g_btn_exit, KEYSTONE_4P_BORDER_COLOR, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_border_opa(g_btn_exit, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_set_style_bg_opa(g_btn_exit, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_border_opa(g_btn_exit, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_border_width(g_btn_exit, 4, 0);  // Border width 4
	lv_obj_add_flag(g_btn_exit, LV_OBJ_FLAG_CLICKABLE);
	
	lv_obj_t *label_exit = lv_label_create(g_btn_exit);
	set_label_text2(label_exit, STR_INFO_EXIT, FONT_NORMAL);
	lv_obj_set_style_text_color(label_exit, KEYSTONE_4P_TEXT_COLOR, LV_PART_MAIN | LV_STATE_DEFAULT);
	lv_obj_set_style_text_color(label_exit, lv_color_black(), LV_PART_MAIN | LV_STATE_FOCUSED);
	lv_obj_center(label_exit);
}

// ============================================================================
// Edit mode management
// ============================================================================

static void enter_edit_mode(void)
{
	if (!is_direction_button(g_current_focus))
		return;
	g_edit_mode = true;
	update_button_image(g_current_focus, true);  // Switch to focus image (img_idb_dirs_focus)
	// Freeze group to prevent focus switching in edit mode
	if (g_keystone_4p_group) {
		lv_group_focus_freeze(g_keystone_4p_group, true);
	}
	printf("[Keystone4p UI] Enter edit mode, focus=%d\n", g_current_focus);
}

static void exit_edit_mode(void)
{
	if (g_edit_mode) {
		// Restore normal image (img_idb_dirs_normal), return to browse mode
		update_button_image(g_current_focus, false);
		g_edit_mode = false;
		// Unfreeze group to allow focus switching
		if (g_keystone_4p_group) {
			lv_group_focus_freeze(g_keystone_4p_group, false);
		}
		printf("[Keystone4p UI] Exit edit mode, back to browse mode\n");
	}
}

/**
 * @brief Update focus (unified focus switching logic)
 * @param new_focus New focus ID
 * @note This function uniformly handles focus switching, including:
 *       - Call on_focus_changed (using old focus g_current_focus)
 *       - Update g_current_focus
 *       - Trigger LVGL focus switching
 */
static void update_focus(int new_focus)
{
	if (new_focus < 0 || new_focus >= FOCUS_COUNT || new_focus == g_current_focus) {
		return;
	}
	
	// Note: on_focus_changed internally uses g_current_focus as the old focus
	// So need to call on_focus_changed before updating g_current_focus
	on_focus_changed(new_focus);  // At this point g_current_focus is still the old focus
	
	// Update focus
	g_current_focus = new_focus;
	
	// Use LVGL group to switch focus (this triggers LV_EVENT_FOCUSED event, but we've removed the handler, no impact on functionality)
	lv_obj_t *focus_obj = get_focusable_obj(new_focus);
	if (focus_obj && g_keystone_4p_group) {
		lv_group_focus_obj(focus_obj);
	}
}

// ============================================================================
// Event handling
// ============================================================================

static void keystone_4p_window_event_handler(lv_event_t *e)
{
	lv_event_code_t code = lv_event_get_code(e);
	
	// All focus switching logic is uniformly handled in key processing through update_focus()
	// Removed LV_EVENT_FOCUSED handling because:
	// 1. All focus switching is triggered by keys
	// 2. update_focus() has already completed all state updates
	// 3. LV_EVENT_FOCUSED events triggered by lv_group_focus_obj() will be ignored, no impact on functionality
	
	if (code == LV_EVENT_KEY) {

        if(timer_setting) {
            lv_timer_pause(timer_setting);
            lv_timer_reset(timer_setting);
            lv_timer_resume(timer_setting);
        }

        uint32_t key = lv_indev_get_key(lv_indev_get_act());
		if (g_edit_mode) {
			// ========== Edit mode: adjust coordinates ==========
			if (key == LV_KEY_ESC) {
				exit_edit_mode();
			} else if ( key == LV_KEY_LEFT || key <= LV_KEY_RIGHT ||
						key == LV_KEY_UP || key <= LV_KEY_DOWN
					) {
				// Map focus to point
				keystone_4p_point_e point = (keystone_4p_point_e)g_focus_to_steps_idx[g_current_focus];
				
				// Map key to direction
				keystone_4p_dir_e direction;
				switch (key) {
					case LV_KEY_UP:    direction = KEYSTONE_4P_DIR_UP; break;
					case LV_KEY_DOWN:  direction = KEYSTONE_4P_DIR_DOWN; break;
					case LV_KEY_LEFT:  direction = KEYSTONE_4P_DIR_LEFT; break;
					case LV_KEY_RIGHT: direction = KEYSTONE_4P_DIR_RIGHT; break;
					default: return;
				}
				
				// Execute adjustment
				if (keystone_4p_adjust_point(point, direction) == 0) {
					update_steps_display(g_current_focus);  // Update display
				}
			}
		} else {
			// ========== Browse mode: switch focus ==========
			if (key == LV_KEY_ENTER) {
				if (g_current_focus == FOCUS_RESET) {
					// Reset function
					keystone_4p_reset();
					update_steps_display(g_current_focus);
					printf("[Keystone4p UI] Reset executed\n");
				} else if (g_current_focus == FOCUS_EXIT) {
					// Exit window
					projector_sys_param_save();  // Save parameters
					keystone_4p_window_destroy();
					turn_to_setup_root();
					printf("[Keystone4p UI] Window closed\n");
				} else if (is_direction_button(g_current_focus)) {
					// Enter edit mode
					enter_edit_mode();
				}
			} else if (key == LV_KEY_ESC) {
				// Exit window
				projector_sys_param_save();
				keystone_4p_window_destroy();
				turn_to_setup_root();
			} else if ( key == LV_KEY_LEFT || key <= LV_KEY_RIGHT ||
						key == LV_KEY_UP || key <= LV_KEY_DOWN ) {
				// Focus navigation (browse mode) - use custom navigation mapping
				int dir_idx = (key == LV_KEY_UP) ? DIR_UP :
				              (key == LV_KEY_DOWN) ? DIR_DOWN :
				              (key == LV_KEY_LEFT) ? DIR_LEFT : DIR_RIGHT;
				
				int new_focus = g_focus_navigation[g_current_focus][dir_idx];
				update_focus(new_focus);
			}
		}
	}
}

static void keystone4p_event_handler(lv_event_t * e)
{
	lv_event_code_t event = lv_event_get_code(e);
	lv_obj_t * ta = lv_event_get_target(e);

	if (ta == g_keystone_4p_window){
		if(event == LV_EVENT_DELETE) {
			printf("delete g_keystone_4p_window\n");
		}
	}

}

// ============================================================================
// Main entry functions
// ============================================================================

/**
 * @brief Create 4-point keystone correction window
 * 
 * @param parent Parent container (unused, kept for compatibility, actually uses lv_layer_top())
 */
void keystone_4p_window_create(lv_obj_t *parent)
{
//	(void)parent;  // Unused, kept for compatibility
	
	if (g_keystone_4p_window) {
		printf("[Keystone4p UI] Window already exists, deleting old one\n");
		keystone_4p_window_destroy();
	}
	
	printf("[Keystone4p UI] Starting window creation...\n");
	
	// Create full-screen window container (use lv_layer_top() to ensure it's on top)
	printf("[Keystone4p UI] Creating window container...\n");
//	g_keystone_4p_window = lv_obj_create(lv_layer_top());
	g_keystone_4p_window = lv_obj_create(parent);
	if (!g_keystone_4p_window) {
		printf("[Keystone4p UI] Error: Failed to create window container\n");
		return;
	}
	
	lv_obj_set_size(g_keystone_4p_window, LV_PCT(100), LV_PCT(100));
	lv_obj_set_style_radius(g_keystone_4p_window, 0, LV_PART_MAIN);
	lv_obj_set_pos(g_keystone_4p_window, 0, 0);
	lv_obj_set_style_bg_color(g_keystone_4p_window, KEYSTONE_4P_BG_COLOR, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(g_keystone_4p_window, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_border_width(g_keystone_4p_window, 0, LV_PART_MAIN);
	lv_obj_clear_flag(g_keystone_4p_window, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_event_cb(g_keystone_4p_window, keystone4p_event_handler, LV_EVENT_ALL, NULL);

	lv_obj_t *frame = lv_obj_create(g_keystone_4p_window);
	lv_obj_set_size(frame, LV_PCT(92), LV_PCT(80));
	lv_obj_align(frame, LV_ALIGN_LEFT_MID, LV_PCT(4), LV_PCT(-4));
	lv_obj_set_style_bg_color(frame, KEYSTONE_4P_BG_COLOR, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, LV_PART_MAIN);
	lv_obj_set_style_border_color(frame, KEYSTONE_4P_BORDER_COLOR, LV_PART_MAIN);
	lv_obj_set_style_border_width(frame, 6, LV_PART_MAIN);
	lv_obj_clear_flag(frame, LV_OBJ_FLAG_SCROLLABLE);

	// Top title text "4-point keystone correction    Manual"
	lv_obj_t *label_title_top = lv_label_create(frame);
	lv_label_set_text(label_title_top, api_rsc_string_get(STR_KEYSTONE_4P_MANUAL));
	lv_obj_set_style_text_color(label_title_top, KEYSTONE_4P_TEXT_COLOR, 0);
	lv_obj_set_style_text_font(label_title_top, osd_font_get(FONT_NORMAL), 0);
	lv_obj_align(label_title_top, LV_ALIGN_CENTER, LV_PCT(0), LV_PCT(-25));

	// Create UI elements
	printf("[Keystone4p UI] Creating UI elements...\n");
	create_direction_buttons(frame);
	create_center_indicators(frame);
	create_control_buttons(g_keystone_4p_window);
	
	//key former focus status
	//g_current_focus = FOCUS_LEFT_TOP;
	g_edit_mode = false;
	on_focus_changed(g_current_focus);
	
	// Save group and focus object before entry
	g_prev_group = lv_group_get_default();
	if (g_prev_group) {
		g_prev_obj = lv_group_get_focused(g_prev_group);
	} else {
		g_prev_obj = NULL;
	}
	
	// Create focus group and add all focusable objects
	g_keystone_4p_group = lv_group_create();
	if (!g_keystone_4p_group) {
		printf("[Keystone4p UI] Failed to create group\n");
		lv_obj_del(g_keystone_4p_window);
		g_keystone_4p_window = NULL;
		return;
	}
	key_set_group(g_keystone_4p_group);
	
	// Add all buttons to group (in focus ID order)
	for (int i = 0; i < FOCUS_COUNT; i++) {
		lv_obj_t *obj = get_focusable_obj(i);
		if (obj) {
			// Add event handler for each button
			lv_obj_add_event_cb(obj, keystone_4p_window_event_handler, LV_EVENT_ALL, NULL);
			lv_group_add_obj(g_keystone_4p_group, obj);
		}
	}
	
	// Set initial focus
	lv_obj_t *initial_focus_obj = get_focusable_obj(g_current_focus);
	if (initial_focus_obj) {
		lv_group_focus_obj(initial_focus_obj);
	}
	
	// No need for move_foreground, as lv_layer_top() is already on top
	
	// Force refresh display
	lv_refr_now(lv_disp_get_default());
	
	printf("[Keystone4p UI] Window created successfully\n");
}

/**
 * @brief Destroy 4-point keystone correction window
 */
static void keystone_4p_window_destroy(void)
{
	// Restore original group and focus object
	extern lv_indev_t* indev_keypad;
	if (g_prev_group && lv_obj_is_valid(g_prev_obj)) {
		// Check if current group is still keystone_4p_group to avoid restoring deleted group
		if (lv_group_get_default() == g_keystone_4p_group || lv_group_get_default() == g_prev_group) {
			lv_group_set_default(g_prev_group);
			if (indev_keypad) {
				lv_indev_set_group(indev_keypad, g_prev_group);
			}
			lv_group_focus_obj(g_prev_obj);
		}
	}
	
	// Clean up group
	if (g_keystone_4p_group) {
		lv_group_del(g_keystone_4p_group);
	}
	g_keystone_4p_group = NULL;
	
	// Clean up window
	if (g_keystone_4p_window && lv_obj_is_valid(g_keystone_4p_window)) {
		lv_obj_del(g_keystone_4p_window);
		printf("[Keystone4p UI] Window destroyed\n");
	}
	g_keystone_4p_window = NULL;
	g_edit_mode = false;
	
	// Clear saved group and object
	g_prev_group = NULL;
	g_prev_obj = NULL;
}

#endif