#include <string.h>

#include "screens.h"
#include "images.h"
#include "fonts.h"
#include "actions.h"
#include "vars.h"
#include "styles.h"
#include "ui.h"
#include "structs.h"
#include "eez-flow.h"

#include <string.h>
#include <stdio.h>

const char *get_var_ids(int languageID, int resourceID)
{
	eez::Assets *assets = g_mainAssets;
	auto language = static_cast<eez::Language*>(assets->languages[languageID]);
	const char *translations = static_cast<const char*>(language->translations[resourceID]);
	return translations;
}

static char idv_top_icon_msg[16] = "\uF0F3";
const char *get_var_idv_top_icon_msg()
{
	return idv_top_icon_msg;
}
void set_var_idv_top_icon_msg(const char *value)
{
	strncpy(idv_top_icon_msg, value, sizeof(idv_top_icon_msg) / sizeof(char));
	idv_top_icon_msg[sizeof(idv_top_icon_msg) / sizeof(char) - 1] = 0;
}

static char idv_top_text_msg[256];
const char *get_var_idv_top_text_msg() {
	return idv_top_text_msg;
}
void set_var_idv_top_text_msg(const char *value) {
	strncpy(idv_top_text_msg, value, sizeof(idv_top_text_msg) / sizeof(char));
	idv_top_text_msg[sizeof(idv_top_text_msg) / sizeof(char) - 1] = 0;
}

char idv_top_buffing_str[100] = { 0 };
const char *get_var_idv_top_buffing_str() {
	return idv_top_buffing_str;
}
void set_var_idv_top_buffing_str(const char *value) {
	strncpy(idv_top_buffing_str, value, sizeof(idv_top_buffing_str) / sizeof(char));
	idv_top_buffing_str[sizeof(idv_top_buffing_str) / sizeof(char) - 1] = 0;
}

char idv_p2p_msg_text[100] = { 0 };
const char *get_var_idv_p2p_msg_text() {
	return idv_p2p_msg_text;
}
void set_var_idv_p2p_msg_text(const char *value) {
	strncpy(idv_p2p_msg_text, value, sizeof(idv_p2p_msg_text) / sizeof(char));
	idv_p2p_msg_text[sizeof(idv_p2p_msg_text) / sizeof(char) - 1] = 0;
}

char idv_wirelesscast_msg_text[100] = { 0 };
const char *get_var_idv_wirelesscast_msg_text() {
	return idv_wirelesscast_msg_text;
}
void set_var_idv_wirelesscast_msg_text(const char *value) {
	strncpy(idv_wirelesscast_msg_text, value, sizeof(idv_wirelesscast_msg_text) / sizeof(char));
	idv_wirelesscast_msg_text[sizeof(idv_wirelesscast_msg_text) / sizeof(char) - 1] = 0;
}

char idv_demo_str[100] = { 0 };
const char *get_var_idv_demo_str() {
	return idv_demo_str;
}
void set_var_idv_demo_str(const char *value) {
	strncpy(idv_demo_str, value, sizeof(idv_demo_str) / sizeof(char));
	idv_demo_str[sizeof(idv_demo_str) / sizeof(char) - 1] = 0;
}

bool idv_wifi_is_ready;
bool get_var_idv_wifi_is_ready() {
    return idv_wifi_is_ready;
}
void set_var_idv_wifi_is_ready(bool value) {
    idv_wifi_is_ready = value;
}

static int32_t idv_upgrade_progress;
int32_t get_var_idv_upgrade_progress() {
	return idv_upgrade_progress;
}
void set_var_idv_upgrade_progress(int32_t value) {
	idv_upgrade_progress = value;
}

static char idv_upgrade_text_msg[100] = { 0 };
const char *get_var_idv_upgrade_text_msg() {
	return idv_upgrade_text_msg;
}
void set_var_idv_upgrade_text_msg(const char *value) {
	strncpy(idv_upgrade_text_msg, value, sizeof(idv_upgrade_text_msg) / sizeof(char));
	idv_upgrade_text_msg[sizeof(idv_upgrade_text_msg) / sizeof(char) - 1] = 0;
}
