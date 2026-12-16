#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <malloc.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif
#include "lvgl/lvgl.h"
#include <hsvc/hsvc_com.h>
#include <hsvc/hsvc_bt.h>
#include "app/actions_public.h"

#define MAX_INPUT_DEVICES                   10
#define MAX_KEYPAD_INPUT_MSG_QUEUE          5
#define MAX_USER_INPUT_MSG_QUEUE            100
#define NO_WAIT_INPUT_MSG_QUEUE_THRESHOLD   80

#define FIRST_REPEAT_INTERVAL      350 //ms, the first repeated key would be generated if long pressing
#define SUBSEQUENT_REPEAT_INTERVAL 150 //ms, the subsequent repeated key would be generated if long pressing

typedef enum {
	INPUT_TYPE_IR = 0,
	INPUT_TYPE_ADC,
	INPUT_TYPE_GPIO,
	INPUT_TYPE_USER,
} input_type_e;

typedef struct input_msg {
	input_type_e type;
	struct input_event event;
	uint32_t key;
} input_msg_t;

struct input_queue {
	int max_queue_size;
	int rd;
	int wr;
	int count;
	input_msg_t msgs[0];
};

static lv_indev_t *g_indev_keypad;
static lv_indev_t *g_indev_user_event;
static struct input_queue *g_input_queue;
static struct input_queue *g_user_event_queue;
static pthread_mutex_t g_user_event_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_input_queue_mtx = PTHREAD_MUTEX_INITIALIZER;

static struct input_queue *input_queue_new(int msg_size)
{
	struct input_queue *q = (struct input_queue *)calloc(1, sizeof(*q) + sizeof(input_msg_t) * msg_size);
	q->max_queue_size = msg_size;
	return q;
}

static void input_queue_push(struct input_queue *q, struct input_msg *msg)
{
	int max = q->max_queue_size;
	if (q->count == max)
		return;

	q->msgs[q->wr] = *msg;
	q->wr = (q->wr + 1) % max;
	q->count++;
}

static bool input_queue_pop(struct input_queue *q, struct input_msg *msg)
{
	int max = q->max_queue_size;
	if (q->count == 0)
		return false;

	*msg = q->msgs[q->rd];
	q->rd = (q->rd + 1) % max;
	q->count--;

	return true;
}

static void input_queue_push_safe(struct input_queue *q, struct input_msg *msg, pthread_mutex_t *mtx)
{
	if (mtx) {
		pthread_mutex_lock(mtx);
	}
	input_queue_push(q, msg);
	if (mtx) {
		pthread_mutex_unlock(mtx);
	}
}

static bool input_queue_pop_safe(struct input_queue *q, struct input_msg *msg, pthread_mutex_t *mtx)
{
	bool ret;
	if (mtx) {
		pthread_mutex_lock(mtx);
	}
	ret = input_queue_pop(q, msg);
	if (mtx) {
		pthread_mutex_unlock(mtx);
	}
	return ret;
}

static uint16_t eventcode2hvk(uint16_t code)
{
	switch (code) {
	case KEY_NUMERIC_0: return HVK_NUM_0;
	case KEY_NUMERIC_1: return HVK_NUM_1;
	case KEY_NUMERIC_2: return HVK_NUM_2;
	case KEY_NUMERIC_3: return HVK_NUM_3;
	case KEY_NUMERIC_4: return HVK_NUM_4;
	case KEY_NUMERIC_5: return HVK_NUM_5;
	case KEY_NUMERIC_6: return HVK_NUM_6;
	case KEY_NUMERIC_7: return HVK_NUM_7;
	case KEY_NUMERIC_8: return HVK_NUM_8;
	case KEY_NUMERIC_9: return HVK_NUM_9;
	case KEY_POWER: return HVK_POWER;
	case KEY_AUDIO: return HVK_AUDIO;
	case KEY_MUTE: return HVK_MUTE;
	case KEY_ZOOM: return HVK_ZOOM;
	case KEY_SUBTITLE: return HVK_SUB;
	case KEY_TV: return HVK_TVRADIO;
	case KEY_VOLUMEUP: return HVK_V_UP;
	case KEY_VOLUMEDOWN: return HVK_V_DOWN;
	case KEY_TEXT: return HVK_TEXT;
	case KEY_LIST: return HVK_LIST;
	case KEY_MENU: return HVK_MENU;
	case KEY_EXIT: return HVK_ESCAPE;
	case KEY_EPG: return HVK_EPG;
	case KEY_AGAIN: return HVK_RECALL;
	case KEY_FAVORITES: return HVK_FAV;
	case KEY_LEFTSHIFT: return HVK_FB;
	case KEY_RIGHTSHIFT: return HVK_FF;
	case KEY_PLAY: return HVK_PLAY;
	case KEY_PAUSE: return HVK_PAUSE;
	case KEY_STOP: return HVK_STOP;
	case KEY_RECORD: return HVK_RECORD;
	case KEY_RED: return HVK_RED;
	case KEY_GREEN: return HVK_GREEN;
	case KEY_YELLOW: return HVK_YELLOW;
	case KEY_BLUE: return HVK_BLUE;
	case KEY_HOME: return HVK_HOME;
	case KEY_UP: return HVK_UP;
	case KEY_PAGEUP: return HVK_P_UP;
	case KEY_DOWN: return HVK_DOWN;
	case KEY_PAGEDOWN: return HVK_P_DOWN;
	case KEY_LEFT: return HVK_LEFT;
	case KEY_RIGHT: return HVK_RIGHT;
	case KEY_OK: return HVK_ENTER;
	case KEY_ENTER: return HVK_ENTER;
	case KEY_NEXT: return HVK_P_DOWN;
	case KEY_PREVIOUS: return HVK_P_UP;
	case KEY_ESC: return HVK_ESCAPE;
	case KEY_INFO: return HVK_INFO;
	case KEY_DELETE: return HVK_DELETE;
	case KEY_BACKSPACE: return HVK_BACK;
	default: break;
	}

	return code;
}

static bool event_preprocess(struct input_event *e)
{
	static uint32_t last_tick = 0;
	static uint32_t last_code = 0;
	static bool first_press = 0;
	uint32_t duration = 0;
	uint32_t interval = 0;

	if (e->value != 0 && e->value != 1 && e->type != EV_MSC)
		return false;
	if (e->value == 0 && e->code == 0)
		return false;

	if (e->type == EV_KEY) {
		if (e->value == 1) {
			// pressed
			last_tick = lv_tick_get();
			last_code = e->code;
			first_press = true;
			return true;
		} else if (e->value == 0) {
			// released
			e->code = last_code;
			last_code = 0;
			first_press = false;
			return true;
		}
	} else if (e->type == EV_MSC) {
		// repeat key
		duration = lv_tick_get() - last_tick;
		interval = first_press ? FIRST_REPEAT_INTERVAL : SUBSEQUENT_REPEAT_INTERVAL;
		if (last_code && duration > interval) {
			last_tick = lv_tick_get();
			e->code = last_code;
			e->value = 1;
			first_press = false;
			return true;
		}
	}

	return false;
}

static void *ui_input_keypad_task(void *arg)
{
	struct pollfd *pfd;
	uint8_t path[32];
	int fds[MAX_INPUT_DEVICES];
	input_type_e types[MAX_INPUT_DEVICES];
	int nfd = 0;
	int fd;
	int i;
	char name[128] = "Unknown";
	struct input_msg msg;

	for (i = 0; i < MAX_INPUT_DEVICES; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDONLY);
		if (fd < 0)
			continue;

		ioctl(fd, EVIOCGNAME(sizeof(name)), name);
		if (!strstr(name, "key")) {
			close(fd);
			continue;
		}

		fds[nfd] = fd;
		if (!strcmp(name, "rc_key")) {
			types[nfd] = INPUT_TYPE_IR;
		} else if (!strcmp(name, "adc_key")) {
			types[nfd] = INPUT_TYPE_ADC;
		} else {
			types[nfd] = INPUT_TYPE_GPIO;
		}

		nfd++;
	}

	printf("%s(), Input device num: %d\n", __func__, nfd);

	if (!nfd)
		return NULL;

	pfd = (struct pollfd *)malloc(sizeof(struct pollfd) * nfd);
	memset(pfd, 0, sizeof(struct pollfd) * nfd);

	for (i = 0; i < nfd; i++) {
		pfd[i].fd = fds[i];
		pfd[i].events = POLLIN | POLLRDNORM;
	}

	while (1) {
		if (poll(pfd, nfd, -1) <= 0) {
			continue;
		}

		for (i = 0; i < nfd; i++) {
			if (pfd[i].revents == 0)
				continue;

			if (read(fds[i], &msg.event, sizeof(struct input_event)) != sizeof(struct input_event))
				continue;

			if (actions_get_key_disable()) {
				continue;
			}

			if (!event_preprocess(&msg.event))
				continue;

			msg.type = types[i];
			msg.key = eventcode2hvk(msg.event.code);
			input_queue_push_safe(g_input_queue, &msg, &g_input_queue_mtx);
		}
		usleep(5000);
	}

	for (i = 0; i < nfd; i++) {
		close(fds[i]);
	}
	
	free(g_input_queue);
	free(g_user_event_queue);
	free(pfd);
	return 0;
}

void ui_user_event_write(uint32_t key, bool dont_wait)
{
	struct input_msg msg;
	msg.type = INPUT_TYPE_USER;
	msg.key = key;
	msg.event.value = 1;

	if (dont_wait) {
		pthread_mutex_lock(&g_user_event_mtx);
		if (g_user_event_queue->count < NO_WAIT_INPUT_MSG_QUEUE_THRESHOLD) {
			input_queue_push(g_user_event_queue, &msg);
			msg.event.value = 0;
			input_queue_push(g_user_event_queue, &msg);
		}
		pthread_mutex_unlock(&g_user_event_mtx);
	} else {
		pthread_mutex_lock(&g_user_event_mtx);
		if (g_user_event_queue->count < MAX_USER_INPUT_MSG_QUEUE) {
			input_queue_push(g_user_event_queue, &msg);
		} else {
			//remove the eldest message while the message queue is full!
			input_msg_t dummy;
			input_queue_pop(g_user_event_queue, &dummy);
			input_queue_push(g_user_event_queue, &msg);
		}
		pthread_mutex_unlock(&g_user_event_mtx);

		msg.event.value = 0;

		pthread_mutex_lock(&g_user_event_mtx);
		if (g_user_event_queue->count < MAX_USER_INPUT_MSG_QUEUE) {
			input_queue_push(g_user_event_queue, &msg);
		} else {
			//remove the eldest message while the message queue is full!
			input_msg_t dummy;
			input_queue_pop(g_user_event_queue, &dummy);
			input_queue_push(g_user_event_queue, &msg);
		}
		pthread_mutex_unlock(&g_user_event_mtx);
	}
}

void ui_input_keypad_set_group(lv_group_t *group)
{
	lv_indev_set_group(g_indev_keypad, group);
	lv_indev_set_group(g_indev_user_event, group);
}

#if LVGL_VERSION_MAJOR >= 9
static void ui_input_keypad_read(lv_indev_t *indev, lv_indev_data_t * data)
#else
static void ui_input_keypad_read(lv_indev_drv_t * indev_drv, lv_indev_data_t * data)
#endif
{
	input_msg_t msg;

	if (!input_queue_pop_safe(g_input_queue, &msg, &g_input_queue_mtx))
		return;

	//If Key power takes effect in press state, it very easily to waking up from
	//standby, because the pressing may last for 200+ms then press key passed to stanby code.
	//So we use released state of power key to enter standby.
	if (HVK_POWER == msg.key)
		data->state = (msg.event.value == 0) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	else
		data->state = (msg.event.value == 1) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;

	data->key = msg.key;
}

#if LVGL_VERSION_MAJOR >= 9
static void ui_user_event_read(lv_indev_t *indev, lv_indev_data_t * data)
#else
static void ui_user_event_read(lv_indev_drv_t * indev_drv, lv_indev_data_t * data)
#endif
{
	int ret;
	input_msg_t msg;

	pthread_mutex_lock(&g_user_event_mtx);
	ret = input_queue_pop(g_user_event_queue, &msg);
	pthread_mutex_unlock(&g_user_event_mtx);
	if (!ret)
		return;

	data->state = (msg.event.value == 1) ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
	data->key = msg.key;
}

void ui_send_user_key(uint16_t key_code, int press)
{
	input_msg_t msg = { 0, };

	msg.type = INPUT_TYPE_IR;
	msg.event.value = press ? 1 : 0;
	msg.key = eventcode2hvk(key_code);

	input_queue_push_safe(g_input_queue, &msg, &g_input_queue_mtx);
}

static void bt_topic_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_BT_NOTIFY_INPUT_EVENT: {
		if (actions_get_key_disable()) {
			return;
		}

		input_msg_t msg;
		msg.type = INPUT_TYPE_IR;
		msg.event.type = notify->inputEvent.type;
		msg.event.code = notify->inputEvent.code;
		msg.event.value = notify->inputEvent.value;
		msg.key = eventcode2hvk(msg.event.code);
		input_queue_push_safe(g_input_queue, &msg, &g_input_queue_mtx);
		break;
	}

	default:
		break;
	}
}
void ui_input_keypad_init(lv_group_t *group)
{
	pthread_t thread_id = 0;
	pthread_attr_t attr;

	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = bt_topic_notify_callback };
	SAMGR_SubscribeTopic(&topic, &c1);

	g_input_queue = input_queue_new(MAX_KEYPAD_INPUT_MSG_QUEUE);
#if LVGL_VERSION_MAJOR >= 9
	g_indev_keypad = lv_indev_create();
	lv_indev_set_type(g_indev_keypad, LV_INDEV_TYPE_KEYPAD);
	lv_indev_set_read_cb(g_indev_keypad, ui_input_keypad_read);
#else
	static lv_indev_drv_t keypad_driver;
	lv_indev_drv_init(&keypad_driver);
	keypad_driver.type = LV_INDEV_TYPE_KEYPAD;
	keypad_driver.read_cb = ui_input_keypad_read;
	g_indev_keypad = lv_indev_drv_register(&keypad_driver);
#endif

	g_user_event_queue = input_queue_new(MAX_USER_INPUT_MSG_QUEUE);
#if LVGL_VERSION_MAJOR >= 9
	g_indev_user_event = lv_indev_create();
	lv_indev_set_type(g_indev_user_event, LV_INDEV_TYPE_KEYPAD);
	lv_indev_set_read_cb(g_indev_user_event, ui_user_event_read);
#else
	static lv_indev_drv_t user_event_driver;
	lv_indev_drv_init(&user_event_driver);
	user_event_driver.type = LV_INDEV_TYPE_KEYPAD;
	user_event_driver.read_cb = ui_user_event_read;
	g_indev_user_event = lv_indev_drv_register_ext(&user_event_driver, 10);
#endif

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	int pid = pthread_create(&thread_id, &attr, ui_input_keypad_task, NULL);
	assert(pid == 0);
	pthread_attr_destroy(&attr);
}
