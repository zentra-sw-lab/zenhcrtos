#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_EBOOK

#include <getopt.h>
#include <hsvc/hsvc_api.hpp>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include <ctype.h>
#include <string>
#include <unistd.h>
#include <unordered_set>
#include <vector>

#include "actions_common.hpp"
#include "eez-flow.h"
#include "flows.h"
#include "fonts.h"
#include "images.h"
#include "music_play_list.hpp"
#include "structs.h"
#include "styles.h"
#include "ui.h"
#include "vars.h"
#include "actions_public_resource_id.h"

static void hide_vbar(bool hidden);
static void get_full_path_and_start_read(void);

// clang-format off
#define ACTION_USER_EVENT_DISK_IS_REMOVED                            ACTION_USER_EVENT(SCREEN_ID_IDD_EBOOK, 0)
#define ACTION_USER_EVENT_STATE_MUSIC_EOS                            ACTION_USER_EVENT(SCREEN_ID_IDD_EBOOK, 1)
// clang-format on

#define ICON_FOLDER "\uF114 "
namespace {
	class PlaylistInfo {
	private:
		char *file_path_;
	public:
		int select_id;
		int playing_id;
		unsigned int total;
		unsigned int dir_count;
		unsigned int file_count;
		PlaylistInfo()
			: file_path_(nullptr)
			, select_id(0)
			, playing_id(0)
			, total(0)
			, dir_count(0)
			, file_count(0)
		{
		}
		~PlaylistInfo()
		{
			if (file_path_) {
				::free(file_path_);
				file_path_ = nullptr;
			}
		}

		const char *file_path() const {
			return file_path_;
		}

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}
	};

	class PlayCtrl {
	private:
		char *file_path_;
		char *dir_path_;
	public:
		PlaylistInfo playlist;
		unsigned int type_filter;

		bool is_play_from_filelist_session;
		bool recursive;
		bool is_only_update_books;
		char full_path[HSVC_FMGR_MAX_PATH_LEN];
		char tmp_buf[128];
		bool is_music_list_visible;
		std::vector<HsvcFmgrItem> fmgr_items;

		PlayCtrl()
			: file_path_(nullptr)
			, dir_path_(nullptr)
			, type_filter(0)
			, is_play_from_filelist_session(false)
			, recursive(false)
			, is_music_list_visible(false)
		{
			::memset(tmp_buf, 0, sizeof(tmp_buf));
		}
		~PlayCtrl()
		{
			if (dir_path_) {
				::free(dir_path_);
				dir_path_ = nullptr;
			}
			if (file_path_) {
				::free(file_path_);
				file_path_ = nullptr;
			}
			fmgr_items.clear();
		}

		inline const char *file_path() const {
			return file_path_;
		}

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}

		inline const char *dir_path() const {
			return dir_path_;
		}

		inline void dir_path(const char *f) {
			if (dir_path_)
				::free(dir_path_);
			dir_path_ = strdup(f);
		}
	};
}

static idv_struct_ebook_infoValue g_ebook_info;
static lv_timer_t *g_timer;
static PlayCtrl *g_play_ctrl;

static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_play_session_id = INVALID_SESSION_ID;
static int32_t g_ebook_session_id = INVALID_SESSION_ID;

static HSVC::FmgrApi *g_fmgr_ebook;
static HSVC::FmgrApi *g_fmgr_music;
static HSVC::AvApi *g_music;
static HSVC::EbookApi *g_ebook;
static HSVC::PdfEbookApi *g_pdf_ebook;

enum class EbookRenderMode {
	Text,
	Pdf,
};

static EbookRenderMode g_render_mode = EbookRenderMode::Text;
static lv_img_dsc_t *g_pdf_page_img = nullptr;

typedef struct {
	int viewportWidth;
	int viewportHeight;
	int contentWidth;
	int contentHeight;
	int scrollY;
} PdfPageViewState;

static PdfPageViewState g_pdf_page_view = { 0 };

static lv_group_t *g_ebook_screen_group;
static int32_t g_ebook_screen_objs[] = {
	WIDGET_ID_IDD_EBOOK,
};

static lv_group_t *g_ebook_control_group;
static int32_t g_ebook_control_objs[] = {
	WIDGET_ID_IDC_EBOOK_BAR_PREV_PAGE,
	WIDGET_ID_IDC_EBOOK_BAR_NEXT_PAGE,
	WIDGET_ID_IDC_EBOOK_BAR_PREV_SECTION,
	WIDGET_ID_IDC_EBOOK_BAR_NEXT_SECTION,
	WIDGET_ID_IDC_EBOOK_BAR_STOP,
	WIDGET_ID_IDC_EBOOK_BAR_MUSIC_OPEN,
	WIDGET_ID_IDC_EBOOK_BAR_LIST,
	WIDGET_ID_IDC_EBOOK_BAR_INFO,
	WIDGET_ID_IDC_EBOOK_BAR_RESOURCE,
};

static lv_group_t *g_ebook_list_group;

static lv_group_t *g_ebook_info_group;
static int32_t g_ebook_info_objs[] = {
	WIDGET_ID_IDC_EBOOK_INFO_QUIT,
};

static lv_group_t *g_ebook_music_group;

struct musiclist_info {
	char *file_path;
	int select_id;
	unsigned int total;
	bool is_root;
};

static std::vector<musiclist_info> g_music_list_info_array;
std::unordered_set<std::string> g_selected_music_list;
static bool g_is_fmgr_music_list_subscribed = false;
static void subscribe_fmgr_music_list_notify_topic(bool subscribe);
static void update_music_list(void);

static MusicPlayList g_music_play_list{};

struct music_session_data {
	char musiclist_curdir[HSVC_FMGR_MAX_PATH_LEN];
	struct musiclist_info musiclist;
	lv_obj_t *music_list_prev_circular;
	bool music_playing;
};

static int32_t g_music_session_id = INVALID_SESSION_ID;
static music_session_data *g_music_data;

static lv_group_t *g_group;

static void calculate_ebook_size(int fileSize, char *infoSize)
{
	if (fileSize <= 1024) {
		sprintf(infoSize, "%d B", fileSize);
	} else if (1024 < fileSize && fileSize <= 1024 * 1024) {
		float KbSize = (fileSize * 1.0) / 1024;
		sprintf(infoSize, "%.2f KB", KbSize);
	} else if (1024 * 1024 < fileSize) {
		float MbSize = (fileSize * 1.0) / (1024 * 1024);
		sprintf(infoSize, "%.2f MB", MbSize);
	}
}

static void free_pdf_page_image(void)
{
	lv_obj_t *img_obj = action_get_obj(WIDGET_ID_IDC_EBOOK_IMAGE_AREA);
	if (img_obj)
		lv_img_set_src(img_obj, nullptr);

	if (g_pdf_page_img) {
		::free(g_pdf_page_img);
		g_pdf_page_img = nullptr;
	}
	memset(&g_pdf_page_view, 0, sizeof(g_pdf_page_view));
}

static void set_ebook_render_widgets(EbookRenderMode mode)
{
	lv_obj_t *text_obj = action_get_obj(WIDGET_ID_IDC_EBOOK_DISPLAY_AREA);
	lv_obj_t *img_obj = action_get_obj(WIDGET_ID_IDC_EBOOK_IMAGE_AREA);

	if (mode == EbookRenderMode::Pdf) {
		if (text_obj)
			lv_obj_add_flag(text_obj, LV_OBJ_FLAG_HIDDEN);
		if (img_obj)
			lv_obj_clear_flag(img_obj, LV_OBJ_FLAG_HIDDEN);
	} else {
		if (img_obj)
			lv_obj_add_flag(img_obj, LV_OBJ_FLAG_HIDDEN);
		if (text_obj)
			lv_obj_clear_flag(text_obj, LV_OBJ_FLAG_HIDDEN);
	}
}

static bool is_pdf_file(const char *path)
{
	const char *ext;
	char lower_ext[8];
	size_t i;

	if (!path)
		return false;

	ext = strrchr(path, '.');
	if (!ext)
		return false;

	for (i = 0; i < sizeof(lower_ext) - 1 && ext[i]; ++i)
		lower_ext[i] = (char)tolower((unsigned char)ext[i]);
	lower_ext[i] = '\0';
	return strcmp(lower_ext, ".pdf") == 0;
}

static int get_file_size_by_path(const char *path)
{
	struct stat st;

	if (!path)
		return -1;
	if (stat(path, &st) != 0)
		return -1;
	return (int)st.st_size;
}

static lv_obj_t *get_pdf_image_obj(void)
{
	return action_get_obj(WIDGET_ID_IDC_EBOOK_IMAGE_AREA);
}

static lv_obj_t *get_pdf_viewport_obj(void)
{
	lv_obj_t *img_obj = get_pdf_image_obj();
	return img_obj ? lv_obj_get_parent(img_obj) : nullptr;
}

static void prepare_pdf_render_widgets(void)
{
	lv_obj_t *img_obj = get_pdf_image_obj();
	lv_obj_t *viewport = get_pdf_viewport_obj();

	if (img_obj)
		lv_obj_clear_flag(img_obj, LV_OBJ_FLAG_SCROLLABLE);
	if (viewport)
		lv_obj_clear_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);
}

static void get_pdf_viewport_size(int *width, int *height)
{
	lv_obj_t *viewport = get_pdf_viewport_obj();

	if (width)
		*width = viewport ? lv_obj_get_width(viewport) : 0;
	if (height)
		*height = viewport ? lv_obj_get_height(viewport) : 0;
}

static void update_pdf_image_layout(void)
{
	lv_obj_t *img_obj = get_pdf_image_obj();
	int y;

	if (!img_obj)
		return;

	y = 0;
	if (g_pdf_page_view.contentHeight <= g_pdf_page_view.viewportHeight) {
		y = (g_pdf_page_view.viewportHeight - g_pdf_page_view.contentHeight) / 2;
	} else {
		y = -g_pdf_page_view.scrollY;
	}

	lv_obj_set_align(img_obj, LV_ALIGN_TOP_MID);
	lv_obj_set_pos(img_obj, 0, y);
}

static bool pdf_can_scroll_down(void)
{
	return g_render_mode == EbookRenderMode::Pdf &&
	       g_pdf_page_view.contentHeight > g_pdf_page_view.viewportHeight &&
	       g_pdf_page_view.scrollY + g_pdf_page_view.viewportHeight < g_pdf_page_view.contentHeight;
}

static bool pdf_can_scroll_up(void)
{
	return g_render_mode == EbookRenderMode::Pdf &&
	       g_pdf_page_view.contentHeight > g_pdf_page_view.viewportHeight &&
	       g_pdf_page_view.scrollY > 0;
}

static bool pdf_scroll_down(void)
{
	int step;
	int maxScroll;

	if (!pdf_can_scroll_down())
		return false;

	step = (g_pdf_page_view.viewportHeight * 4) / 5;
	if (step <= 0)
		step = g_pdf_page_view.viewportHeight;
	if (step <= 0)
		step = 1;

	maxScroll = g_pdf_page_view.contentHeight - g_pdf_page_view.viewportHeight;
	g_pdf_page_view.scrollY += step;
	if (g_pdf_page_view.scrollY > maxScroll)
		g_pdf_page_view.scrollY = maxScroll;
	update_pdf_image_layout();
	return true;
}

static bool pdf_scroll_up(void)
{
	int step;

	if (!pdf_can_scroll_up())
		return false;

	step = (g_pdf_page_view.viewportHeight * 4) / 5;
	if (step <= 0)
		step = g_pdf_page_view.viewportHeight;
	if (step <= 0)
		step = 1;

	g_pdf_page_view.scrollY -= step;
	if (g_pdf_page_view.scrollY < 0)
		g_pdf_page_view.scrollY = 0;
	update_pdf_image_layout();
	return true;
}

static void update_pdf_page_image(const HSVC::PdfEbookApi::PageInfo &pageInfo, const std::vector<unsigned char> &pageData)
{
	lv_img_dsc_t *img;

	free_pdf_page_image();
	img = (lv_img_dsc_t *)::malloc(sizeof(lv_img_dsc_t) + pageInfo.size);
	if (!img)
		return;

#if LVGL_VERSION_MAJOR >= 9
	img->header.magic = LV_IMAGE_HEADER_MAGIC;
	img->header.cf = LV_COLOR_FORMAT_ARGB8888;
#else
	img->header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
	img->header.always_zero = 0;
	img->header.reserved = 0;
#endif
	img->header.w = pageInfo.width;
	img->header.h = pageInfo.height;
	img->data_size = pageInfo.size;
	img->data = (const uint8_t *)img + sizeof(lv_img_dsc_t);
	memcpy((void *)img->data, pageData.data(), pageInfo.size);
	g_pdf_page_img = img;
	prepare_pdf_render_widgets();
	lv_obj_set_size(get_pdf_image_obj(), LV_SIZE_CONTENT, LV_SIZE_CONTENT);
	lv_img_set_src(get_pdf_image_obj(), (const void *)g_pdf_page_img);
#if LVGL_VERSION_MAJOR == 8
	lv_img_set_size_mode(get_pdf_image_obj(), LV_IMG_SIZE_MODE_REAL);
#endif
	get_pdf_viewport_size(&g_pdf_page_view.viewportWidth, &g_pdf_page_view.viewportHeight);
	g_pdf_page_view.contentWidth = pageInfo.width;
	g_pdf_page_view.contentHeight = pageInfo.height;
	g_pdf_page_view.scrollY = 0;
	update_pdf_image_layout();
}

static void reset_ebookinfo(void)
{
	g_ebook_info.name("");
	g_ebook_info.content("");
	if (g_music_data)
		g_ebook_info.have_music(g_music_data->music_playing);
	g_ebook_info.size("");
	g_ebook_info.percent("");
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
	free_pdf_page_image();
	set_ebook_render_widgets(EbookRenderMode::Text);
	g_render_mode = EbookRenderMode::Text;
}

static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		if (action_is_path_on_drive(g_play_ctrl->playlist.file_path(), "/media", notify->mountPoint)) {
			action_input_user_event_force(ACTION_USER_EVENT_DISK_IS_REMOVED);
		}
		break;
	default:
		break;
	}
}

static void ebook_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_ebook_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_EOS:
		printf("av_notify_callback HSVC_AV_NOTIFY_STATE_EOS\r\n");

		break;
	case HSVC_AV_NOTIFY_STATE_PLAYING:
		printf("av_notify_callback HSVC_AV_NOTIFY_STATE_PLAYING\r\n");

		break;
	case HSVC_AV_NOTIFY_STATE_PAUSED:
		printf("av_notify_callback HSVC_AV_NOTIFY_STATE_PAUSED\r\n");

		break;
	case HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED:
		printf("av_notify_callback HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED\r\n");

		break;
	default:
		break;
	}
}

static void fmgr_music_list_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		g_selected_music_list.clear();
		break;
	default:
		break;
	}
}

static void subscribe_fmgr_music_list_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = {.identity = INVALID_IDENTITY, .Notify = fmgr_music_list_notify_callback};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_fmgr_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = {.identity = INVALID_IDENTITY, .Notify = fmgr_notify_callback};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_ebook_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_EBOOK_NOTIFY;
	Consumer c1 = {.identity = INVALID_IDENTITY, .Notify = ebook_notify_callback};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void photo_music_play_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_music_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_music_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_EOS:
		action_input_user_event(ACTION_USER_EVENT_STATE_MUSIC_EOS);
		break;
	default:
		break;
	}
}

static void subscribe_music_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = {.identity = INVALID_IDENTITY, .Notify = photo_music_play_notify_callback};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void on_close_play_session(int32_t sessionId, void *cookie)
{
	g_play_session_id = INVALID_SESSION_ID;

	if (g_play_ctrl->is_play_from_filelist_session)
		g_session_id = INVALID_SESSION_ID;

	lv_obj_clean(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST));
	subscribe_fmgr_notify_topic(false);
	if (g_play_ctrl) {
		delete g_play_ctrl;
		g_play_ctrl = NULL;
	}
	printf("[Close session of playctrl]\r\n");
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	printf("[Close session of filelist]\r\n");
}

static void on_close_ebook_session(int32_t sessionId, void *cookie)
{
	g_ebook_session_id = INVALID_SESSION_ID;
	subscribe_ebook_notify_topic(false);
	reset_ebookinfo();

	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
	printf("[Close session of ebook]\r\n");
}

static void on_close_music_session(int32_t sessionId, void *cookie)
{
	g_music_session_id = INVALID_SESSION_ID;
	subscribe_music_notify_topic(false);
	g_music_list_info_array.clear();
	g_music_play_list.clear();
	if (g_music_data) {
		::free(g_music_data);
		g_music_data = NULL;
	}
	printf("[Close session of music]\r\n");
}

static void init_display_items(void)
{
	hide_vbar(false);
	if (!g_ebook_screen_group) {
		g_ebook_screen_group =
			action_lv_group_create(g_ebook_screen_objs, ACTION_ARRAY_SIZE(g_ebook_screen_objs));
		action_lv_group_defocus(g_ebook_screen_group);
	}
	if (!g_ebook_control_group) {
		g_ebook_control_group =
			action_lv_group_create(g_ebook_control_objs, ACTION_ARRAY_SIZE(g_ebook_control_objs));
		action_lv_group_defocus(g_ebook_control_group);
	}
	if (!g_ebook_list_group) {
		g_ebook_list_group = action_lv_group_create(NULL, 0);
	}
	if (!g_ebook_info_group) {
		g_ebook_info_group = action_lv_group_create(g_ebook_info_objs, ACTION_ARRAY_SIZE(g_ebook_info_objs));
		action_lv_group_defocus(g_ebook_info_group);
	}
	if (!g_ebook_music_group) {
		g_ebook_music_group = action_lv_group_create(NULL, 0);
	}

	if (!g_group) {
		g_group = action_input_set_group(g_ebook_control_group);
	} else {
		g_group = action_input_set_group(g_group);
	}

	reset_ebookinfo();
	g_play_ctrl->is_only_update_books = false;
}

static void ebook_open_next_section()
{
	int iFilePlayIndex = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;
	int iFileNum = g_play_ctrl->playlist.file_count;

	if (iFilePlayIndex + 1 < iFileNum) {
		g_play_ctrl->playlist.playing_id += 1;
		g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id;

		if (!lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), LV_OBJ_FLAG_HIDDEN)) {
			action_lv_group_focus_next(g_ebook_list_group);
		}
		get_full_path_and_start_read();
	}
}

static void ebook_open_pre_section()
{
	int iFilePlayIndex = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;

	if (iFilePlayIndex - 1 >= 0) {
		g_play_ctrl->playlist.playing_id -= 1;
		g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id;

		if (!lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), LV_OBJ_FLAG_HIDDEN)) {
			action_lv_group_focus_prev(g_ebook_list_group);
		}
		get_full_path_and_start_read();
	}
}

static void get_ebook_page(int32 msgId)
{
	char infoPercent[32];
	int ret = 0;

	if (g_render_mode == EbookRenderMode::Pdf) {
		HSVC::PdfEbookApi::PageInfo pageInfo;
		std::vector<unsigned char> pageData;

		if (msgId == HSVC_EBOOK_MSG_CUR_PAGE)
			ret = g_pdf_ebook->CurPage(pageInfo, pageData);
		else if (msgId == HSVC_EBOOK_MSG_PRE_PAGE)
			ret = g_pdf_ebook->PrevPage(pageInfo, pageData);
		else if (msgId == HSVC_EBOOK_MSG_NEXT_PAGE)
			ret = g_pdf_ebook->NextPage(pageInfo, pageData);
		else
			return;

		if (ret != 0)
			return;

		update_pdf_page_image(pageInfo, pageData);
		g_ebook_info.content("");
		sprintf(infoPercent, "%.2f%%", pageInfo.percent * 100);
		g_ebook_info.percent(infoPercent);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
		return;
	}

	std::vector<char> pageContent;
	float percent = 0.0f;
	if (msgId == HSVC_EBOOK_MSG_CUR_PAGE)
		ret = g_ebook->CurPage(pageContent, percent);
	else if (msgId == HSVC_EBOOK_MSG_PRE_PAGE)
		ret = g_ebook->PrevPage(pageContent, percent);
	else if (msgId == HSVC_EBOOK_MSG_NEXT_PAGE)
		ret = g_ebook->NextPage(pageContent, percent);
	else
		return;

	if (ret != 0)
		return;

	g_ebook_info.content(pageContent.data());
	sprintf(infoPercent, "%.2f%%", percent * 100);
	g_ebook_info.percent(infoPercent);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
}

static void get_ebook_pre_page()
{
	get_ebook_page(HSVC_EBOOK_MSG_PRE_PAGE);
}

static void get_ebook_next_page()
{
	get_ebook_page(HSVC_EBOOK_MSG_NEXT_PAGE);
}

static void get_ebook_cur_page()
{
	get_ebook_page(HSVC_EBOOK_MSG_CUR_PAGE);
}

static void get_full_path_and_start_read(void)
{
	auto itemId = g_play_ctrl->playlist.playing_id;
	unsigned int numSubtt = 0;
	int fileSize = -1;
	if (g_fmgr_ebook->GetItemFullPath(itemId, numSubtt, g_play_ctrl->full_path))
		return;
	g_play_ctrl->playlist.file_path(g_play_ctrl->full_path);
	fileSize = get_file_size_by_path(g_play_ctrl->playlist.file_path());

	free_pdf_page_image();

	if (is_pdf_file(g_play_ctrl->playlist.file_path())) {
		int displayHeight = 0;
		int displayWidth = 0;
		get_pdf_viewport_size(&displayWidth, &displayHeight);
		int pageCount = g_pdf_ebook->Create(g_play_ctrl->playlist.file_path(), displayHeight, displayWidth);
		if (pageCount <= 0)
			return;

		g_render_mode = EbookRenderMode::Pdf;
		set_ebook_render_widgets(g_render_mode);
		g_ebook_info.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
		if (fileSize > 0) {
			char infoSize[32];
			calculate_ebook_size(fileSize, infoSize);
			g_ebook_info.size(infoSize);
		}
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
		get_ebook_cur_page();
		return;
	}

	int fontHeight = 25;
	int fontWidth = 24;
	int displayHeight = lv_obj_get_height(action_get_obj(WIDGET_ID_IDC_EBOOK_DISPLAY_AREA));
	int displayWidth = lv_obj_get_width(action_get_obj(WIDGET_ID_IDC_EBOOK_DISPLAY_AREA));
	int filesize = g_ebook->Create(g_play_ctrl->playlist.file_path(), fontHeight, fontWidth, displayHeight, displayWidth);
	if (filesize <= 0)
		return;
	g_render_mode = EbookRenderMode::Text;
	set_ebook_render_widgets(g_render_mode);
	char infoSize[32];
	calculate_ebook_size(fileSize > 0 ? fileSize : filesize, infoSize);
	g_ebook_info.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
	g_ebook_info.size(infoSize);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
	get_ebook_cur_page();
}

static void set_playlist_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label)
		lv_label_set_text(label, fmgr_item.name);
}

static void update_playlist(bool force_update = false)
{
	bool is_list_visable = !lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), LV_OBJ_FLAG_HIDDEN);
	if (is_list_visable || force_update) {
		std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
		auto num = g_fmgr_ebook->GetItems(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total, fmgr_items);
		action_update_list_content(WIDGET_ID_IDC_EBOOK_PLAYLIST, g_ebook_list_group, fmgr_items,
			set_playlist_item_content, UpdateListFocusMode::eReserve);
		unsigned int idx = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;
		lv_obj_t *focus_obj = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), idx);
		if (focus_obj)
			action_lv_group_focus_obj(focus_obj);
	}
}

void action_ebook_list_item_on_defocus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

void action_ebook_list_item_on_focus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
	}
}

static void update_ebookinfo_and_start_read(void)
{
	if (g_play_ctrl->is_play_from_filelist_session) {
		g_fmgr_ebook->GetListInfo(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
		g_play_ctrl->playlist.file_count = g_play_ctrl->playlist.total - g_play_ctrl->playlist.dir_count;
		if (g_play_ctrl->playlist.file_count == 0)
			return;
		g_play_ctrl->is_only_update_books = false;
		update_playlist();
		get_full_path_and_start_read();
	}
}

static inline void set_lv_checkbox_checked(lv_obj_t *obj, bool checked)
{
	if (checked)
		lv_obj_add_state(obj, LV_STATE_CHECKED);
	else
		lv_obj_clear_state(obj, LV_STATE_CHECKED);
}

static inline void update_music_list_select_state(void)
{
	std::string curdir = g_music_data->musiclist_curdir;
	curdir += '/';
	// step the return item
	int index = 1;
	FOR_EACH_ITEM_OF_LIST_IDC_EBOOK_MUSIC_LIST_IN_SCREEN_IDD_EBOOK(obj, index) {
		std::string full_file_name = curdir + g_play_ctrl->fmgr_items.at(index).name;
		auto it = g_selected_music_list.find(full_file_name);
		set_lv_checkbox_checked(obj, it != g_selected_music_list.end());
	}
}

static void new_musiclist(const char *dir)
{
	printf("[new musiclist from %s]\r\n", dir);
	unsigned int dirCount;
	g_fmgr_music->NewFileList(dir, dirCount, g_music_data->musiclist.total);
	// add return entry
	++g_music_data->musiclist.total;
	update_music_list();
	update_music_list_select_state();
	lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_EBOOK_MUSIC_LIST),
		g_music_data->musiclist.select_id);
	if (obj_focus)
		action_lv_group_focus_obj(obj_focus);
}

static inline void music_list_open_session(void)
{
	g_fmgr_music->SetParams(HSVC_FMGR_FILE_TYPE_MUSIC | HSVC_FMGR_FILE_TYPE_DIR, false);
	g_fmgr_music->OpenSession(g_ebook_session_id);
	g_music_data->musiclist_curdir[0] = '\0';
	strcat(g_music_data->musiclist_curdir, "/media");
	new_musiclist(g_music_data->musiclist_curdir);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	if (!g_fmgr_ebook)
		g_fmgr_ebook = new HSVC::FmgrApi();
	if (!g_fmgr_music)
		g_fmgr_music = new HSVC::FmgrApi();
	if (!g_music)
		g_music = new HSVC::AvApi();
	if (!g_ebook)
		g_ebook = new HSVC::EbookApi();
	if (!g_pdf_ebook)
		g_pdf_ebook = new HSVC::PdfEbookApi();

	if (g_play_session_id == INVALID_SESSION_ID) {
		g_play_ctrl = new PlayCtrl;
		if (!g_play_ctrl)
			return;
		g_play_session_id = SAMGR_CreateSession("playctrl");
		action_register_session(g_play_session_id);
		subscribe_fmgr_notify_topic(true);
		Binder binder = {on_close_play_session, NULL};
		SAMGR_AddSessionBinder(g_play_session_id, &binder, NULL);
	}
	if (!g_is_fmgr_music_list_subscribed) {
		subscribe_fmgr_music_list_notify_topic(true);
		g_is_fmgr_music_list_subscribed = true;
	}

	args.Pop("type-filter", g_play_ctrl->type_filter);
	args.Pop("recursive", g_play_ctrl->recursive);
	const char *str;
	if (args.Pop("file-path", str)) {
		g_play_ctrl->file_path(str);
	}
	if (args.Pop("dir-path", str)) {
		g_play_ctrl->dir_path(str);
	}
	int id;
	if (args.Pop("start-id", id)) {
		g_play_ctrl->playlist.select_id =
		g_play_ctrl->playlist.playing_id = id;
	}
	if (args.Pop("filelist-session", g_session_id)) {
		action_reuse_session(g_session_id);
		g_play_ctrl->is_play_from_filelist_session = true;
	}

	if (g_session_id == INVALID_SESSION_ID) {
		g_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_session_id);
		Binder binder = {on_close_session, NULL};
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
	}

	if (g_ebook_session_id == INVALID_SESSION_ID) {
		g_ebook_session_id = SAMGR_CreateSession("ebook");
		action_register_session(g_ebook_session_id);
		subscribe_ebook_notify_topic(true);
		Binder binder = {on_close_ebook_session, NULL};
		SAMGR_AddSessionBinder(g_ebook_session_id, &binder, NULL);
		/* pause autosleep timer when play ebook */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);
	}

	if (g_music_session_id == INVALID_SESSION_ID) {
		g_music_session_id = SAMGR_CreateSession("musicplay");
		action_register_session(g_music_session_id);
		g_music_data = (music_session_data *)::malloc(sizeof(music_session_data));
		if (!g_music_data)
			return;
		memset(g_music_data, 0, sizeof(music_session_data));
		g_music_data->musiclist.is_root = true;
		subscribe_music_notify_topic(true);
		Binder binder = {on_close_music_session, NULL};
		SAMGR_AddSessionBinder(g_music_session_id, &binder, NULL);
	}

	g_fmgr_ebook->SetParams(g_play_ctrl->type_filter, g_play_ctrl->recursive);
	g_fmgr_ebook->OpenSession(g_session_id);

	HsvcAvSetPlayerArgsReq req;
	req = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	req.closeVp = 0;
	req.playAttachedFile = 0;
	req.backstagePlay = 1;
	req.multiSrc = MULTI_DIS_MP1; //MULTI_DIS_MP2
	g_music->OpenSession(g_music_session_id, req);

	g_ebook->OpenSession(g_ebook_session_id);
	g_pdf_ebook->OpenSession(g_ebook_session_id);

	init_display_items();
	update_playlist();
	update_ebookinfo_and_start_read();
	music_list_open_session();
}

void action_ebook_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_ebook_on_screen_unload(void *flowState, lv_event_t *e)
{
	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	free_pdf_page_image();
}

static void change_group_to_g_ebook_control(void)
{
	g_group = action_input_set_group(g_ebook_control_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_CONTROL_AREA, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_PLAYLIST, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_INFO_AREA, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_LIST_CLOSE, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST_CLOSE, true);
}

static void change_group_to_g_ebook_screen(void)
{
	g_group = action_input_set_group(g_ebook_screen_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_CONTROL_AREA, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_PLAYLIST, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_INFO_AREA, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, true);
}

static void change_group_to_g_ebook_list(void)
{
	update_playlist(true);
	g_group = action_input_set_group(g_ebook_list_group);
	int list_idx = g_play_ctrl->playlist.select_id - g_play_ctrl->playlist.dir_count;
	if (list_idx >= 0) {
		lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), list_idx);
		action_lv_group_focus_obj(obj_focus);
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_CONTROL_AREA, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_LIST_CLOSE, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_PLAYLIST, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_INFO_AREA, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, true);
}

static void change_group_to_g_ebook_info(void)
{
	g_group = action_input_set_group(g_ebook_info_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_CONTROL_AREA, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_PLAYLIST, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_INFO_AREA, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, true);
}

static void change_group_to_g_ebook_music(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_CONTROL_AREA, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST_CLOSE, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_PLAYLIST, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_INFO_AREA, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, false);
	g_group = action_input_set_group(g_ebook_music_group);
	new_musiclist(g_music_data->musiclist_curdir);
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	g_timer = NULL;
	action_lv_group_defocus(g_group);
	change_group_to_g_ebook_screen();
	g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id;
	g_play_ctrl->is_only_update_books = true;
}

static void hide_vbar(bool hidden)
{
	if (hidden) {
		if (g_timer) {
			lv_timer_del(g_timer);
			timer_hide_vbar(g_timer);
		}
	} else {
		if (g_timer == NULL) {
			g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
			lv_timer_set_repeat_count(g_timer, 1);
			lv_timer_reset(g_timer);
		} else {
			lv_timer_reset(g_timer);
		}
		if (g_group == g_ebook_screen_group) {
			action_lv_group_defocus(g_group);
			change_group_to_g_ebook_control();
		}
	}
}

static void hide_music_list(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_music_list_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST_CLOSE, true);
	} else {
		g_play_ctrl->is_music_list_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_EBOOK_MUSIC_LIST_CLOSE, false);
	}
}

static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e)
{
	action_set_screen_load_args(WIDGET_ID_IDD_FILELIST, ScreenArgs("start-id", g_play_ctrl->playlist.playing_id));
	action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

static void __action_ebook_screen_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_UP) {
		if (!pdf_scroll_up())
			get_ebook_pre_page();
	} else if (key == HVK_DOWN) {
		if (!pdf_scroll_down())
			get_ebook_next_page();
	} else if (key == HVK_ESCAPE) {
		change_screen_to_idd_filelist(flowState, e);
	} else if (ACTION_USER_EVENT_TO_SCREEN_ID(key) == SCREEN_ID_IDD_EBOOK) {
		return;
	} else if (key == HVK_ENTER) {
		return;
	}
}

static void __action_ebook_control_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_UP) {
	} else if (key == HVK_DOWN) {
	} else if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_lv_group_defocus(g_group);
		hide_vbar(true);
	}
}

static void __action_ebook_list_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_LEFT) {
	} else if (key == HVK_RIGHT) {
	} else if (key == HVK_ESCAPE) {
		g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id;
		action_lv_group_defocus(g_group);
		change_group_to_g_ebook_control();
	}
}

static void __action_ebook_info_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		action_lv_group_defocus(g_group);
		change_group_to_g_ebook_control();
	}
}

static inline void clear_music_list_select_state(void)
{
	int index = 0;
	FOR_EACH_ITEM_OF_LIST_IDC_EBOOK_MUSIC_LIST_IN_SCREEN_IDD_EBOOK(obj, index) {
		set_lv_checkbox_checked(obj, false);
	}
}

static void set_music_list_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label) {
		if (fmgr_item.type == HSVC_FMGR_FILE_TYPE_DIR) {
			char name[sizeof(ICON_FOLDER) + sizeof(fmgr_item.name)];
			snprintf(name, sizeof(name), "%s%s", ICON_FOLDER, fmgr_item.name);
			lv_label_set_text(label, name);
		} else {
			lv_label_set_text(label, fmgr_item.name);
		}
	}
}

static void update_music_list(void)
{
	std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
	auto num = g_fmgr_music->GetItems(0, g_music_data->musiclist.total, fmgr_items);

	// insert the return item to the head
	HsvcFmgrItem return_item = { 0 };
	return_item.type = HSVC_FMGR_FILE_TYPE_DIR;
	strcpy(return_item.name, "..");
	fmgr_items.insert(fmgr_items.begin(), return_item);

	action_update_list_content(WIDGET_ID_IDC_EBOOK_MUSIC_LIST, g_ebook_music_group, fmgr_items,
		set_music_list_item_content, UpdateListFocusMode::eReserve);
}

static void music_list_on_return(void *flowState, lv_event_t *e)
{
	clear_music_list_select_state();
	if (g_music_data->musiclist.is_root)
		return;
	g_music_data->musiclist = g_music_list_info_array.back();
	g_music_list_info_array.pop_back();

	char *lastSlash = strrchr(g_music_data->musiclist_curdir, '/');
	if (lastSlash)
		*lastSlash = '\0';
	new_musiclist(g_music_data->musiclist_curdir);
}

static void music_list_enter_dir(int item_id)
{
	clear_music_list_select_state();
	g_music_list_info_array.push_back(g_music_data->musiclist);
	g_music_data->musiclist.is_root = false;
	g_music_data->musiclist.select_id = 0;
	g_music_data->musiclist.total = 0;

	unsigned int numSubtt;
	g_fmgr_music->GetItemFullPath(item_id, numSubtt, g_music_data->musiclist_curdir);
	new_musiclist(g_music_data->musiclist_curdir);
}

static void __action_ebook_music_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	unsigned int index = (unsigned int)lv_event_get_user_data(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_LEFT) {
		music_list_on_return(flowState, e);
	} else if (key == HVK_RIGHT) {
		std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
		if (strcmp(fmgr_items.at(index).name, "..") == 0)
			music_list_on_return(flowState, e);
		else if (fmgr_items.at(index).type == HSVC_FMGR_FILE_TYPE_DIR)
			music_list_enter_dir(index - 1);
	} else if (key == HVK_ESCAPE) {
		hide_music_list(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_ebook_control_group);
	}
}

static void music_start_play()
{
	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	std::string file_path = g_music_play_list.get_next_music();
	int16 len = sizeof(HsvcAvCreateReq) + file_path.size() + 1;
	HsvcAvCreateReq *req = (HsvcAvCreateReq *)::malloc(len);
	if (!req)
		return;

	memset(req, 0, len);
	req->offsetUri = sizeof(*req);
	strcat(req->buf, file_path.c_str());
	printf("play music from \"%s\"\r\n", file_path.c_str());
	g_music->CreateAndPlay(file_path.c_str());
}

void action_ebook_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == ACTION_USER_EVENT_STATE_MUSIC_EOS) {
		if (g_selected_music_list.size())
			music_start_play();
		else {
			g_music_data->music_playing = false;
			g_ebook_info.have_music(g_music_data->music_playing);
			flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
		}
	} else if (key == ACTION_USER_EVENT_DISK_IS_REMOVED) {
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
		return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	if (g_group == g_ebook_screen_group) {
		__action_ebook_screen_on_key(flowState, e);
		return;
	}
	if (key != HVK_V_UP && key != HVK_V_DOWN
		&& ACTION_USER_EVENT_TO_SCREEN_ID(key) != SCREEN_ID_IDD_PHOTO
		&& ACTION_USER_EVENT_TO_SCREEN_ID(key) != SCREEN_ID_IDD_TOP)
		hide_vbar(false);

	if (g_group == g_ebook_control_group) {
		__action_ebook_control_on_key(flowState, e);
	} else if (g_group == g_ebook_list_group) {
		__action_ebook_list_on_key(flowState, e);
	} else if (g_group == g_ebook_info_group) {
		__action_ebook_info_on_key(flowState, e);
	} else if (g_group == g_ebook_music_group) {
		__action_ebook_music_on_key(flowState, e);
	}
}

static void music_stop()
{
	g_music->Stop();
	g_music_play_list.clear();
}

static void __action_music_open_close(void *flowState, lv_event_t *e)
{
	if (g_music_data->music_playing) {
		g_music_data->music_playing = !g_music_data->music_playing;
		music_stop();
	} else {
		if (g_selected_music_list.size()) {
			g_music_data->music_playing = !g_music_data->music_playing;
			g_music_play_list.update_music_list(g_selected_music_list);
			music_start_play();
		}
	}
	g_ebook_info.have_music(g_music_data->music_playing);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO, g_ebook_info);
}

static void __action_ebook_control_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	switch (id) {
	case WIDGET_ID_IDC_EBOOK_BAR_PREV_PAGE: {
		get_ebook_pre_page();
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_NEXT_PAGE: {
		get_ebook_next_page();
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_PREV_SECTION: {
		ebook_open_pre_section();
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_NEXT_SECTION: {
		ebook_open_next_section();
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_STOP: {
		change_screen_to_idd_filelist(flowState, e);
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_MUSIC_OPEN: {
		__action_music_open_close(flowState, e);
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_LIST:
		if (!lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_EBOOK_PLAYLIST), LV_OBJ_FLAG_HIDDEN))
			change_group_to_g_ebook_control();
		else
			change_group_to_g_ebook_list();
		break;
	case WIDGET_ID_IDC_EBOOK_BAR_INFO: {
		change_group_to_g_ebook_info();
		break;
	}
	case WIDGET_ID_IDC_EBOOK_BAR_RESOURCE: {
		if (!lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_EBOOK_MUSIC_LIST), LV_OBJ_FLAG_HIDDEN))
			change_group_to_g_ebook_control();
		else
			change_group_to_g_ebook_music();
		break;
	}
	default:

		break;
	}
}

static void __action_ebook_list_on_click(void *flowState, lv_event_t *e)
{
	unsigned int index = (unsigned int)e->user_data;
	if (index >= g_play_ctrl->playlist.total - g_play_ctrl->playlist.dir_count)
		return;
	g_group = action_input_set_group(g_ebook_list_group);
	lv_obj_t *obj_selected = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_selected);
	g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
		g_play_ctrl->playlist.dir_count + index;
	get_full_path_and_start_read();
}

static void __action_ebook_info_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_EBOOK_INFO_QUIT) {
		action_lv_group_defocus(g_group);
		change_group_to_g_ebook_control();
	}
}

static void __action_ebook_music_on_click(void *flowState, lv_event_t *e)
{
	unsigned int index = (unsigned int)e->user_data;
	if (index >= g_music_data->musiclist.total) {
		return;
	}
	
	g_music_data->musiclist.select_id = index;
	g_group = action_input_set_group(g_ebook_music_group);
	lv_obj_t *obj_selected = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_selected);
	std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;

	if (strcmp(fmgr_items.at(index).name, "..") == 0) {
		music_list_on_return(flowState, e);
	} else if (fmgr_items.at(index).type == HSVC_FMGR_FILE_TYPE_DIR) {
		// index-1 is used to subtract the return entry to get the real id
		music_list_enter_dir(index - 1);
	} else {
		std::string file_full_name = g_music_data->musiclist_curdir;
		file_full_name += "/";
		file_full_name += fmgr_items.at(index).name;
		auto it = g_selected_music_list.find(file_full_name);
		if (it == g_selected_music_list.end()) {
			g_selected_music_list.insert(file_full_name);
			set_lv_checkbox_checked(obj_selected, true);
		} else {
			g_selected_music_list.erase(it);
			set_lv_checkbox_checked(obj_selected, false);
		}
		if (g_music_data->music_playing)
			g_music_play_list.update_music_list(g_selected_music_list);
	}
}

void action_ebook_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (g_group == g_ebook_screen_group) {
		hide_vbar(false);
		return;
	}
	hide_vbar(false);
	if (group == 1)
		return __action_ebook_control_on_click(flowState, e);
	else if (group == 2)
		return __action_ebook_info_on_click(flowState, e);
	else if (group == 3 && id == WIDGET_ID_IDC_EBOOK_LIST_CLOSE)
		change_group_to_g_ebook_control();
	else if (group == 4 && id == WIDGET_ID_IDC_EBOOK_MUSIC_LIST_CLOSE)
		change_group_to_g_ebook_control();
	else if (g_group == g_ebook_list_group)
		__action_ebook_list_on_click(flowState, e);
	else if (g_group == g_ebook_music_group)
		__action_ebook_music_on_click(flowState, e);
}

void action_ebook_on_playlist_scroll(void *flowState, lv_event_t *e)
{
	if (lv_event_get_code(e) == LV_EVENT_SCROLL_BEGIN) {
		if (g_timer)
			lv_timer_pause(g_timer);
	} else if (lv_event_get_code(e) == LV_EVENT_SCROLL_END) {
		if (g_timer) {
			lv_timer_reset(g_timer);
			lv_timer_resume(g_timer);
		}
	}
}
#else
void action_ebook_list_item_on_defocus(void *flowState, lv_event_t * e) { }
void action_ebook_list_item_on_focus(void *flowState, lv_event_t * e) { }
void action_ebook_on_click(void *flowState, lv_event_t * e) { }
void action_ebook_on_key(void *flowState, lv_event_t * e) { }
void action_ebook_on_playlist_scroll(void *flowState, lv_event_t * e) { }
void action_ebook_on_screen_load(void *flowState, lv_event_t * e) { }
void action_ebook_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
