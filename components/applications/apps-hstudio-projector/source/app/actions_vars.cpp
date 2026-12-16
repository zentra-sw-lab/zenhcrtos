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

static int32_t idv_usb_available;
static int32_t idv_sd_available;
int32_t get_var_idv_usb_available()
{
	return idv_usb_available;
}
void set_var_idv_usb_available(int32_t value)
{
	idv_usb_available = value;
}

int32_t get_var_idv_sd_available()
{
	return idv_sd_available;
}
void set_var_idv_sd_available(int32_t value)
{
	idv_sd_available = value;
}

static int32_t idv_usb_plug_inout = -1;
int32_t get_var_idv_usb_plug_inout()
{
	return idv_usb_plug_inout;
}
void set_var_idv_usb_plug_inout(int32_t value)
{
	idv_usb_plug_inout = value;
}

static int32_t idv_sd_plug_inout = -1;
int32_t get_var_idv_sd_plug_inout()
{
	return idv_sd_plug_inout;
}
void set_var_idv_sd_plug_inout(int32_t value)
{
	idv_sd_plug_inout = value;
}

static int32_t idv_bar_value = 0;
int32_t get_var_idv_slider_value()
{
	return idv_bar_value;
}
void set_var_idv_slider_value(int32_t value)
{
	idv_bar_value = value;
}

static char idv_wiredcast_apk_package[128] = { 0 };
const char *get_var_idv_wiredcast_apk_package()
{
	return idv_wiredcast_apk_package;
}
void set_var_idv_wiredcast_apk_package(const char *value)
{
	strncpy(idv_wiredcast_apk_package, value, sizeof(idv_wiredcast_apk_package) / sizeof(char));
	idv_wiredcast_apk_package[sizeof(idv_wiredcast_apk_package) / sizeof(char) - 1] = 0;
}

static int32_t idv_iptv_page = 0;
int32_t get_var_idv_iptv_page()
{
	return idv_iptv_page;
}

void set_var_idv_iptv_page(int32_t value)
{
	idv_iptv_page = value;
}

char idv_iptv_page_info[32] = { 0 };
const char *get_var_idv_iptv_page_info()
{
	return idv_iptv_page_info;
}
void set_var_idv_iptv_page_info(const char *value)
{
	strncpy(idv_iptv_page_info, value, sizeof(idv_iptv_page_info) / sizeof(char));
	idv_iptv_page_info[sizeof(idv_iptv_page_info) / sizeof(char) - 1] = 0;
}

static int32_t idv_video_msg = -1;
int32_t get_var_idv_video_msg()
{
	return idv_video_msg;
}
void set_var_idv_video_msg(int32_t value)
{
	idv_video_msg = value;
}

static int32_t idv_img_subtt = 0;
int32_t get_var_idv_img_subtt()
{
	return idv_img_subtt;
}
void set_var_idv_img_subtt(int32_t value)
{
	idv_img_subtt = value;
}

static char idv_subtt[256] = { 0 };
const char *get_var_idv_text_subtt()
{
	return idv_subtt;
}
void set_var_idv_text_subtt(const char *value)
{
	strncpy(idv_subtt, value, sizeof(idv_subtt) / sizeof(char));
	idv_subtt[sizeof(idv_subtt) / sizeof(char) - 1] = 0;
}

static bool idv_my_device_opt_dis = false;
bool get_var_idv_my_device_opt_dis()
{
	return idv_my_device_opt_dis;
}
void set_var_idv_my_device_opt_dis(bool value)
{
	idv_my_device_opt_dis = value;
}

static int32_t idv_my_device_sel_idx = 0;
int32_t get_var_idv_my_device_sel_idx()
{
	return idv_my_device_sel_idx;
}
void set_var_idv_my_device_sel_idx(int32_t value)
{
	idv_my_device_sel_idx = value;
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

int32_t idv_language_id;
int32_t get_var_idv_language_id() {
	return idv_language_id;
}
void set_var_idv_language_id(int32_t value) {
	idv_language_id = value;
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

static bool idv_bluetooth_animate;
bool get_var_idv_bluetooth_animate() {
	return idv_bluetooth_animate;
}
void set_var_idv_bluetooth_animate(bool value) {
	idv_bluetooth_animate = value;
}

static char idv_top_pop_msg_choice[100] = { 0 };
const char *get_var_idv_top_pop_msg_choice() {
	return idv_top_pop_msg_choice;
}
void set_var_idv_top_pop_msg_choice(const char *value) {
	strncpy(idv_top_pop_msg_choice, value, sizeof(idv_top_pop_msg_choice) / sizeof(char));
	idv_top_pop_msg_choice[sizeof(idv_top_pop_msg_choice) / sizeof(char) - 1] = 0;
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

static char idv_top_demo_str[100] = { 0 };
const char *get_var_idv_top_demo_str() {
	return idv_top_demo_str;
}
void set_var_idv_top_demo_str(const char *value) {
	strncpy(idv_top_demo_str, value, sizeof(idv_top_demo_str) / sizeof(char));
	idv_top_demo_str[sizeof(idv_top_demo_str) / sizeof(char) - 1] = 0;
}

static char idv_wirelesscast_hclink_apk_url[256] = { 0 };
const char *get_var_idv_wirelesscast_hclink_apk_url()
{
	return idv_wirelesscast_hclink_apk_url;
}
void set_var_idv_wirelesscast_hclink_apk_url(const char *value)
{
	strncpy(idv_wirelesscast_hclink_apk_url, value, sizeof(idv_wirelesscast_hclink_apk_url) / sizeof(char));
	idv_wirelesscast_hclink_apk_url[sizeof(idv_wirelesscast_hclink_apk_url) / sizeof(char) - 1] = 0;
}
