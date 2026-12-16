#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <getopt.h>
#include <semaphore.h>
#include "com_api.h"
#include "key_event.h"
#include <kernel/lib/console.h>

#ifdef __linux__
#include <linux/input.h>
#else
#include <generated/br2_autoconf.h>
#include <hcuapi/input.h>
#include <kernel/delay.h>
#endif

/*
* Define BR2_PACKAGE_SIMU_KEY_TEST, you can sending special keys for overnight testing:
* 1. Enable/Disable remote key to avoid other disturbings
* 2. Simulate sending keys for overnight testing
* 3. Tesing keys defined in g_def_test_group[], you can set your testing keys
*
* Note, this code is for overnight testing. Disable it before release to customer!!!
*/

#ifdef BR2_PACKAGE_SIMU_KEY_TEST

typedef struct {
	uint32_t key_code;
	char key_name[32];
} KeyMapping;

typedef struct {
	KeyMapping key_map;
	uint32_t duration; // key duration
} KeyTestGroup;

#define KEY_DEF(KEY_CODE) KEY_CODE, #KEY_CODE

#define MSLEEP(ms) usleep(ms*1000);

static volatile char g_key_test_exit = 0;
static pthread_t g_test_thread_id = 0;
static sem_t g_sem_exit;
static bool g_show_verbose = false;
static int g_test_count = 0;
static KeyTestGroup *g_test_group = NULL;
static char g_test_file[256] = { 0, };
static char g_test_cmd_str[256] = { 0, };
static uint32_t g_test_cmd_interval = 0;;
static uint32_t g_test_total_cnt = 0;

static const KeyMapping g_key_map[] = {
	{ KEY_DEF(KEY_OK) },
	{ KEY_DEF(KEY_MENU) },
	{ KEY_DEF(KEY_POWER) },
	{ KEY_DEF(KEY_UP) },
	{ KEY_DEF(KEY_DOWN) },
	{ KEY_DEF(KEY_LEFT) },
	{ KEY_DEF(KEY_RIGHT) },
	{ KEY_DEF(KEY_EPG) },
	{ KEY_DEF(KEY_MUTE) },
	{ KEY_DEF(KEY_ZOOM) },
	{ KEY_DEF(KEY_VOLUMEUP) },
	{ KEY_DEF(KEY_VOLUMEDOWN) },
	{ KEY_DEF(KEY_PLAY) },
	{ KEY_DEF(KEY_PAUSE) },
	{ KEY_DEF(KEY_STOP) },
	{ KEY_DEF(KEY_ESC) },
	{ KEY_DEF(KEY_EXIT) },
	{ KEY_DEF(KEY_RED) },
	{ KEY_DEF(KEY_GREEN) },
};

static int g_key_map_size = sizeof(g_key_map)/sizeof(g_key_map[0]);

static KeyTestGroup g_def_test_group[] = {
	{ { KEY_DEF(KEY_OK) }, 5000 },
	{ { KEY_DEF(KEY_MENU) }, 100 },
	{ { KEY_DEF(KEY_DOWN) }, 100 },

	{ { KEY_DEF(KEY_OK) }, 3000 },
	{ { KEY_DEF(KEY_MENU) }, 100 },
	{ { KEY_DEF(KEY_DOWN) }, 100 },

	{ { KEY_DEF(KEY_OK) }, 700 },
	{ { KEY_DEF(KEY_MENU) }, 100 },
	{ { KEY_DEF(KEY_DOWN) }, 100 },

	{ { KEY_DEF(KEY_OK) }, 700 },
	{ { KEY_DEF(KEY_MENU) }, 100 },
	{ { KEY_DEF(KEY_DOWN) }, 100 },
};

static uint32_t g_cmd_total_tick = 0;
static uint32_t g_cmd_last_tick = 0;
static void clear_cmd_tick(void)
{
	g_cmd_total_tick = 0;
	g_cmd_last_tick = 0;
}

static void execute_cmd(void)
{
	extern uint32_t custom_tick_get(void);

	uint32_t cur_tick = custom_tick_get();

	if (!g_test_cmd_interval || !strlen(g_test_cmd_str))
		return;

	if (g_cmd_last_tick)
		g_cmd_total_tick += cur_tick - g_cmd_last_tick;
	g_cmd_last_tick = cur_tick;

	if (g_cmd_total_tick >= (g_test_cmd_interval*1000)) {
		g_cmd_total_tick = 0;
		printf("** time to do: %s(%ld) ****\n", g_test_cmd_str, g_test_cmd_interval);
		console_run_cmd(g_test_cmd_str);
	}
}

#define CHECK_BREAK() { if (g_key_test_exit) break; }
static void *key_test_task(void *param)
{
	int i;

	printf(" ** Start testing **\n");
	for (i = 0; i < g_test_count; i ++)
		printf("[   key: %s, %dms ]\n", g_test_group[i].key_map.key_name, (int)g_test_group[i].duration);
	printf(" ********************\n");

	g_test_total_cnt = 0;
	while (!g_key_test_exit) {
		for (i = 0; i < g_test_count; i ++) {
			api_key_queue_send(g_test_group[i].key_map.key_code, 1);
			CHECK_BREAK();

			MSLEEP(200);

			api_key_queue_send(g_test_group[i].key_map.key_code, 0);

			if (g_show_verbose)
				printf("keytest: %s(%d) - %ld\n", g_test_group[i].key_map.key_name, (int)g_test_group[i].key_map.key_code,
					g_test_total_cnt);
			
			CHECK_BREAK();
			MSLEEP(g_test_group[i].duration);
			CHECK_BREAK();

			g_test_total_cnt ++;
		}
		CHECK_BREAK();

		MSLEEP(500);

		execute_cmd();
	}

	sem_post(&g_sem_exit);
	printf("\n****** exit key test ******\n");
	return NULL;
}

static void print_help(void)
{
	printf("Usage: keytest [OPTIONS]  start Simulate key testing\n");
	printf("  -d: start testing with default keys\n");
	printf("  -p \"KEY_OK,2000; KEY_MENU,1000;...\": start testing programmable\n");
	printf("      support keys:\n");
	for (int i = 0; i < sizeof(g_key_map)/sizeof(g_key_map[0]); i ++)
		printf("           %s\n", g_key_map[i].key_name);
//	printf("  -f <file>: start testing with script file\n");
	printf("  -h: show help message\n");
	printf("  -v: show key message\n");
	printf("  -c \"mem free, 1000\": run command(mem free) every 1000s\n");
	printf("  -t: stop test!!\n");
}

static void to_upper(char *str)
{
	for (int i = 0; str[i]; i++) {
		str[i] = toupper(str[i]);
	}
}

static void trim_space(char *str)
{
	int start = 0; 
	int end = strlen(str) - 1;
    
	while (isspace(str[start]))
		start++;
    
	while (end >= 0 && isspace(str[end]))
		end--;
    
	if (start > 0 || end < (int)strlen(str) - 1) {
		int len = end - start + 1;
		memmove(str, str + start, len);
		str[len] = '\0';
	}
}

static int get_key_value(const char *key_name)
{
	for (int i = 0; i < g_key_map_size; i++) {
		if (strcmp(key_name, g_key_map[i].key_name) == 0) {
			return g_key_map[i].key_code;
		}
	}

    return -1;
}

static KeyTestGroup *parse_parameters(const char *param_str, int *count)
{
	if (!param_str || *param_str == '\0')
		return NULL;

	char *str = strdup(param_str);
	if (!str)
		return NULL;

	KeyTestGroup *key_group = NULL;
	int capacity = 5;
	int size = 0;
	key_group = malloc(capacity * sizeof(KeyTestGroup));
	if (!key_group) {
		free(str);
		return NULL;
	}

	char *outer_saveptr = NULL;
	char *group = strtok_r(str, ";", &outer_saveptr);

	bool fail = false;
	while (group != NULL) {
		trim_space(group);
		if (strlen(group) == 0) {
			group = strtok_r(NULL, ";", &outer_saveptr);
			continue;
		}

		char *inner_saveptr = NULL;
		char *key_name = strtok_r(group, ",", &inner_saveptr);
		char *delay_str = strtok_r(NULL, ",", &inner_saveptr);
        
		if (!key_name || !delay_str || strtok_r(NULL, ",", &inner_saveptr)) {
			fprintf(stderr, "Error: Invalid group format '%s'\n", group);
			fail = true;
			break;
		}        

		trim_space(key_name);
		trim_space(delay_str);
		to_upper(key_name);

		int key_val = get_key_value(key_name);
		if (key_val < 0) {
			fprintf(stderr, "Error: Unknown key '%s'\n", key_name);
			fail = true;
			break;
		}

		char *endptr;
		long delay = strtol(delay_str, &endptr, 10);
		if (*endptr != '\0' || delay < 0) {
			fprintf(stderr, "Error: Invalid delay '%s'\n", delay_str);
		}
        
		if (size >= capacity) {
			capacity *= 2;
			KeyTestGroup *new_group = realloc(key_group, capacity * sizeof(KeyTestGroup));
			if (!new_group) {
				fail = true;
				break;
			}
			key_group = new_group;
		}

		key_group[size].key_map.key_code = (uint32_t)key_val;
		strcpy(key_group[size].key_map.key_name, key_name);
		key_group[size].duration = (uint32_t)delay;
		size++;

		group = strtok_r(NULL, ";", &outer_saveptr);
    }

    if (str)
    	free(str);

    if (key_group && fail) {
    	free(key_group);
    	return NULL;
    }

    *count = size;
    return key_group;
}

static void key_test_stop(void)
{
	if (g_test_thread_id) {
		printf("****** key test stop ******\n");
		printf("****** test count: %d *****\n", (int)g_test_total_cnt);
		api_key_disable(false);
		g_key_test_exit = 1;

		sem_wait(&g_sem_exit);
		sem_destroy(&g_sem_exit);
		g_test_thread_id = 0;
	}
	//if g_test_group is mallocated, free it first
	if (g_test_group && g_test_group != g_def_test_group)
		free(g_test_group);

	g_test_group = NULL;
	g_test_count = 0;
	g_show_verbose = false;
	memset(g_test_cmd_str, 0, sizeof(g_test_cmd_str));
	clear_cmd_tick();
}

static int key_test(int argc, char *argv[])
{
	int opt;
	opterr = 0;
	optind = 0;

	if (argc > 1) {
		while ((opt = getopt(argc, &argv[0], "vp:dtf:hc:")) != EOF) {
			switch (opt) {
			case 'v':
				g_show_verbose = true;
				break;
			case 'p':
				if (!g_test_group && !g_test_thread_id) {
					KeyTestGroup *key_group = NULL;
					int key_count = 0;

					key_group = parse_parameters(optarg, &key_count);
					if (key_group) {
						g_test_count = key_count;
						g_test_group = key_group;
					} else {
						return -1;						
					}
				}
				break;
			case 'd':
				if (!g_test_group && !g_test_thread_id) {
					g_test_count = sizeof(g_def_test_group)/sizeof(g_def_test_group[0]);
					g_test_group = g_def_test_group;
				}
				break;
			case 't':
				key_test_stop();
				return 0;
			case 'f':
				if (!g_test_group && !g_test_thread_id) {
					strncpy(g_test_file, optarg, sizeof(g_test_file));
					printf("**** NOT support: To be done *****\n");
				}
				break;
			case 'c':
				printf("** command: %s**\n", optarg);
				if (optarg && strlen(optarg)) {
					char *delim = ",";
					char *token;
					char *rest = optarg;
					char tmp_str[128];

					token = strtok_r(optarg, delim, &rest);
					if (token != NULL){
						strncpy(tmp_str, token, sizeof(tmp_str));
						trim_space(tmp_str);
						strncpy(g_test_cmd_str, tmp_str, sizeof(g_test_cmd_str));

						token = strtok_r(NULL, delim, &rest);
						strncpy(tmp_str, token, sizeof(tmp_str));
						trim_space(tmp_str);
						g_test_cmd_interval = (uint32_t)atoi(tmp_str);

						printf("** set cmd: %s, %ld seconds ***\n", g_test_cmd_str, g_test_cmd_interval);
					}
				} else {
					printf("** clear cmds ***\n");
					memset(g_test_cmd_str, 0, sizeof(g_test_cmd_str));
				}
				break;
			case 'h':
				print_help();
				break;
			default:
				break;
			}
		}
	} else {
		print_help();
		return 0;
	}

	if (g_test_thread_id) {
		printf("****** key test already start!!! ******\n");
		return 0;
	}

	if (strlen(g_test_cmd_str) || (g_test_count && g_test_group)) {
		printf("****** key test start ******\n");
		api_key_disable(true);

		g_key_test_exit = 0;
		sem_init(&g_sem_exit, 0, 0);
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, 0x2000);
		pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED); //release task resource itself
		if (pthread_create(&g_test_thread_id, &attr, key_test_task, NULL)) {
			pthread_attr_destroy(&attr);
			return -1;
		}
		pthread_attr_destroy(&attr);
	}

	return 0;
}

static int key_onoff(int argc, char *argv[])
{
	if (2 == argc && 0 == atoi(argv[1]))	{
		api_key_disable(true);
		printf("****** key off ******\n");
	} else { 
		api_key_disable(false);
		printf("****** key on ******\n");
	}

	return 0;
}

const char keytest_help[] = "Simulate press key test: keytest 1, start; keytest 0, stop";
const char keyonoff_help[] = "Turn on/off key: keyonoff 1, on; keyonoff 0, off";

//Start/stop key simutlate test
//"keytest 1" start
//"keytest 0" stop
CONSOLE_CMD(keytest , NULL , key_test , CONSOLE_CMD_MODE_SELF , keytest_help)

//Enable/disable key.
//keyonoff 0: key off
//keyonoff 1: key on
CONSOLE_CMD(keyonoff , NULL , key_onoff , CONSOLE_CMD_MODE_SELF , keyonoff_help)

#endif //end of #ifdef KEY_SIMU_TEST
