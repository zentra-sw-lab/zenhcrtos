#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <sys/ioctl.h>
#include <hcuapi/pwm.h>
#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

enum pwm_cmd_action {
	PWM_CMD_ACTION_START = 0,
	PWM_CMD_ACTION_BRAKE,
	PWM_CMD_ACTION_STANDBY,
	PWM_CMD_ACTION_RESTART,
	PWM_CMD_ACTION_REVERSE,
	PWM_CMD_ACTION_FORWARD,
	PWM_CMD_ACTION_IMM_START,
};

static int parse_cmd_action(const char *text, enum pwm_cmd_action *action)
{
	if (!strcmp(text, "start")) {
		*action = PWM_CMD_ACTION_START;
		return 0;
	}

	if (!strcmp(text, "brake")) {
		*action = PWM_CMD_ACTION_BRAKE;
		return 0;
	}

	if (!strcmp(text, "standby")) {
		*action = PWM_CMD_ACTION_STANDBY;
		return 0;
	}

	if (!strcmp(text, "restart")) {
		*action = PWM_CMD_ACTION_RESTART;
		return 0;
	}

	if (!strcmp(text, "reverse")) {
		*action = PWM_CMD_ACTION_REVERSE;
		return 0;
	}

	if (!strcmp(text, "forward")) {
		*action = PWM_CMD_ACTION_FORWARD;
		return 0;
	}

	if (!strcmp(text, "imm-start")) {
		*action = PWM_CMD_ACTION_IMM_START;
		return 0;
	}

	return -1;
}

static int parse_toggle_mode(const char *text, uint8_t *mode)
{
	if (!strcmp(text, "standby")) {
		*mode = MOTOR_TOGGLE_STANDBY_MODE;
		return 0;
	}

	if (!strcmp(text, "forward")) {
		*mode = MOTOR_TOGGLE_FORWARD_MODE;
		return 0;
	}

	if (!strcmp(text, "reverse")) {
		*mode = MOTOR_TOGGLE_REVERSE_MODE;
		return 0;
	}

	if (!strcmp(text, "brake")) {
		*mode = MOTOR_TOGGLE_BRAKE_MODE;
		return 0;
	}

	*mode = atoi(text);
	return 0;
}

/* About How to calculated PWM frequency
 * freq = 27M / (div * (h_val + l_val));
 * h_val = duty_ns / div /37;
 * l_val = (period_ns - duty_ns) / div /37;
 * To meet the adjustable level of 1%,
 * the h_val and l_val have following requirements:
 *      Max(h_val + l_val) = 65535;
 *      Min(h_val + l_val) = 100;
 * the div can set in make menuconfig:
 *      CONFIG_RANGE_411Hz_270KHz: div = 1;
 *      CONFIG_RANGE_206Hz_135KHz: div = 2;
 *      CONFIG_RANGE_103Hz_67KHz : div = 4;
 *      CONFIG_RANGE_50Hz_33KHz  : div = 8;
 *      CONFIG_RANGE_AUTO_SET    : when use only one channel ,
 *                                 div will auto calculated to meet with the frequency you set;
 * if div = 1; the rang is 411(Hz)-270(KHz),
 * you can set bigger than 270(KHz), but adjustable level may not be 1%;
 */

static void print_usage(const char *prog)
{
        printf("Usage: %s \n", prog);
        puts("  -s --start     		start pwm device id\n"
	     "  -p --period_ns  	set period_ns\n"
	     "  -d --duty_ns		set duty_ns\n"
	     "  -P --ploarity		set ploarity\n"
	     "  -S --stop		stop pwm device id\n");
}

static int pwm_test(int argc, char *argv[])
{
	int fd;
	int id = 0;
	bool stop_t = false;
	char path[64] = { 0 };
	struct pwm_info_s info = { 0 };
	uint32_t period_ns, duty_ns, polarity;
	period_ns = 1000000;
	duty_ns = 500000;
	polarity = 0;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "start",         1, 0, 's' },
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "stop",          1, 0, 'S' },
			{ "polarity",      1, 0, 'P' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "s:p:d:S:P:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 's':
			id = atoi(optarg);
			break;
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'P':
			polarity = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			id = atoi(optarg);
			break;
		default:
			print_usage(argv[0]);
			return -1;
		}
	}

	sprintf(path, "/dev/pwm%d", id);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", path);
		return 0;
	}

	if (stop_t == true) {
		printf("stop %s test\n", path);
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	info.polarity = polarity;
	info.period_ns = period_ns;
	info.duty_ns = duty_ns;
	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);

	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("start %s test\n", path);

	return 0;
}

CONSOLE_CMD(pwm_test, NULL, pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

#if defined(CONFIG_SOC_HC17XX)

static void print_usage_pulse(const char *prog)
{
        printf("Usage: %s \n", prog);
        puts("  -s --start     		start pwm device id\n"
	     "  -p --period_ns  	set period_ns\n"
	     "  -d --duty_ns		set duty_ns\n"
	     "  -P --ploarity		set ploarity\n"
	     "  -n --cnt_num		set pulse num\n"
	     "  -S --stop		stop pwm device id\n");
}

static int pulse_pwm_test(int argc, char *argv[])
{
	int fd;
	int id = 0;
	bool stop_t = false;
	char path[64] = { 0 };
	struct pwm_info_s info = { 0 };
	uint32_t period_ns, duty_ns, polarity, cnt_num;
	period_ns = 1000000;
	duty_ns = 500000;
	polarity = 0;
	cnt_num = 8;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "start",         1, 0, 's' },
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "cnt_num",         1, 0, 'n' },
			{ "stop",          1, 0, 'S' },
			{ "polarity",      1, 0, 'P' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "s:p:d:S:P:n:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 's':
			id = atoi(optarg);
			break;
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'P':
			polarity = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'n':
			cnt_num = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			id = atoi(optarg);
			break;
		default:
			print_usage_pulse(argv[0]);
			return -1;
		}
	}

	sprintf(path, "/dev/pulse_pwm%d", id);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", path);
		return 0;
	}

	if (stop_t == true) {
		printf("stop %s test\n", path);
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	info.polarity = polarity;
	info.period_ns = period_ns;
	info.duty_ns = duty_ns;
	info.cnt_num = cnt_num;
	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);

	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("start %s test\n", path);

	return 0;
}

CONSOLE_CMD(pulse_pwm_test, NULL, pulse_pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

static void print_usage_complementry_pwm(const char *prog)
{
        printf("Usage: %s \n", prog);
        puts("  -s --start     		start pwm device id\n"
	     "  -p --period_ns  	set period_ns\n"
	     "  -d --duty_ns		set duty_ns\n"
	     "  -P --ploarity		set ploarity\n"
	     "  -D --death_time		set death_time\n"
	     "  -S --stop		stop pwm device id\n");
}

static int complementry_pwm_test(int argc, char *argv[])
{
	int fd;
	int id = 0;
	bool stop_t = false;
	char path[64] = { 0 };
	struct pwm_info_s info = { 0 };
	uint32_t period_ns, duty_ns;
	uint8_t pwm_death_time = 5;
	bool pwm_cp_brake_pol = 0;
	period_ns = 1000000;
	duty_ns = 500000;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "start",         1, 0, 's' },
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "stop",          1, 0, 'S' },
			{ "death_time",      1, 0, 'D' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "s:p:d:S:P:n:D:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 's':
			id = atoi(optarg);
			break;
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'D':
			pwm_death_time = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			id = atoi(optarg);
			break;
		default:
			print_usage_complementry_pwm(argv[0]);
			return -1;
		}
	}

	sprintf(path, "/dev/complementary_pwm%d", id);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", path);
		return 0;
	}

	if (stop_t == true) {
		printf("stop %s test\n", path);
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	info.pwm_cp_brake_pol = pwm_cp_brake_pol;
	info.period_ns = period_ns;
	info.duty_ns = duty_ns;
	info.pwm_death_time = pwm_death_time;
	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);

	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("start %s test\n", path);

	return 0;
}

CONSOLE_CMD(complementry_pwm_test, NULL, complementry_pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

static void print_usage_complementry_pwm_cmd(const char *prog)
{
	printf("Usage: %s\n", prog);
	puts("  -i --id            complementary pwm id\n"
	     "  -m --mode          brake|standby\n");
}

static int complementry_pwm_cmd_test(int argc, char *argv[])
{
	int fd;
	int id = 0;
	char path[64] = { 0 };
	enum pwm_cmd_action action = PWM_CMD_ACTION_BRAKE;
	const char *mode_text = "brake";

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "id",           1, 0, 'i' },
			{ "mode",         1, 0, 'm' },
			{ "NULL",         0, 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "i:m:", lopts, NULL);
		if (c == -1)
			break;

		switch (c) {
		case 'i':
			id = atoi(optarg);
			break;
		case 'm':
			mode_text = optarg;
			if (parse_cmd_action(optarg, &action)) {
				print_usage_complementry_pwm_cmd(argv[0]);
				return -1;
			}
			break;
		default:
			print_usage_complementry_pwm_cmd(argv[0]);
			return -1;
		}
	}

	if (action != PWM_CMD_ACTION_BRAKE &&
	    action != PWM_CMD_ACTION_STANDBY) {
		print_usage_complementry_pwm_cmd(argv[0]);
		return -1;
	}

	sprintf(path, "/dev/complementary_pwm%d", id);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", path);
		return 0;
	}

	if (action == PWM_CMD_ACTION_BRAKE)
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_BRAKE);
	else
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_STANDBY);

	close(fd);
	printf("%s %s test\n", mode_text, path);
	return 0;
}

CONSOLE_CMD(complementry_pwm_cmd_test, NULL, complementry_pwm_cmd_test, CONSOLE_CMD_MODE_SELF, "pwm complementary immediate cmd test")

static struct pwm_info_s dc_info = { 0 };
static uint32_t period_ns, duty_ns, polarity, cnt_num, motor_toggle_mode;

static int dc_pwm_test(int argc, char *argv[])
{
	int ret;
	int fd;
	bool stop_t = false;
	period_ns = 1000000;
	duty_ns = 500000;
	polarity = 0;
	cnt_num = 8;
	motor_toggle_mode = 0;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "cnt_num",         1, 0, 'n' },
			{ "stop",          1, 0, 'S' },
			{ "polarity",      1, 0, 'P' },
			{ "toggle_mode",      1, 0, 'm' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "p:d:SP:n:m:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'P':
			polarity = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'n':
			cnt_num = atoi(optarg);
			break;
		case 'm':
			motor_toggle_mode = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			break;
		default:
			print_usage(argv[0]);
			return -1;
		}
	}

	fd = open("/dev/dc_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("open fail /dev/dc_motor_pwm\n");
		return 0;
	}

	if (stop_t == true) {
		printf("stop /dev/dc_motor_pwm test\n");
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	dc_info.period_ns = period_ns;
	dc_info.polarity = polarity;
	dc_info.duty_ns = duty_ns;
	dc_info.cnt_num = cnt_num;
	dc_info.reload_time = 0;
	dc_info.motor_toggle_mode = motor_toggle_mode;
	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&dc_info);

	ret = ioctl(fd, PWMIOC_START);
	close(fd);

	printf("start /dev/dc_motor_pwm test %d\n",ret);

	return 0;
}

CONSOLE_CMD(dc_pwm_test, NULL, dc_pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

#define DELAY_TIME	(30 * 1000)
static int dc_pwm_ioctl_test(int argc, char *argv[])
{
	int fd = open("/dev/dc_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("open fail /dev/dc_motor_pwm\n");
		return 0;
	}

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_START, (unsigned long)&dc_info);
	usleep(DELAY_TIME);

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_BRAKE);
	usleep(DELAY_TIME);

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_RESTART, (unsigned long)&dc_info);
	usleep(DELAY_TIME);

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_REVERSE);
	usleep(DELAY_TIME);

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_STANDBY);
	usleep(DELAY_TIME);

	close(fd);

	return 0;
}

CONSOLE_CMD(dc_pwm_ioctl_test, NULL, dc_pwm_ioctl_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

static void dc_pwm_cmd_print_usage(const char *prog)
{
	printf("Usage: %s\n", prog);
	puts("  -m --mode          start|brake|restart|reverse|standby|forward|imm-start\n"
	     "  -p --period_ns     set period_ns\n"
	     "  -d --duty_ns       set duty_ns\n"
	     "  -P --polarity      set polarity\n"
	     "  -n --cnt_num       set cnt_num\n"
	     "  -r --reload_time   set reload_time\n"
	     "  -t --toggle_mode   standby|forward|reverse|brake\n");
}

static int dc_pwm_cmd_test(int argc, char *argv[])
{
	int fd;
	enum pwm_cmd_action action = PWM_CMD_ACTION_START;
	const char *mode_text = "start";
	struct pwm_info_s info = { 0 };

	info.period_ns = 1000000;
	info.duty_ns = 500000;
	info.polarity = 0;
	info.cnt_num = 65535;
	info.reload_time = 0;
	info.motor_toggle_mode = MOTOR_TOGGLE_FORWARD_MODE;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "mode",         1, 0, 'm' },
			{ "period_ns",    1, 0, 'p' },
			{ "duty_ns",      1, 0, 'd' },
			{ "polarity",     1, 0, 'P' },
			{ "cnt_num",      1, 0, 'n' },
			{ "reload_time",  1, 0, 'r' },
			{ "toggle_mode",  1, 0, 't' },
			{ "NULL",         0, 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "m:p:d:P:n:r:t:", lopts, NULL);
		if (c == -1)
			break;

		switch (c) {
		case 'm':
			mode_text = optarg;
			if (parse_cmd_action(optarg, &action)) {
				dc_pwm_cmd_print_usage(argv[0]);
				return -1;
			}
			break;
		case 'p':
			info.period_ns = atoi(optarg);
			break;
		case 'd':
			info.duty_ns = atoi(optarg);
			break;
		case 'P':
			info.polarity = atoi(optarg);
			break;
		case 'n':
			info.cnt_num = atoi(optarg);
			break;
		case 'r':
			info.reload_time = atoi(optarg);
			break;
		case 't':
			if (parse_toggle_mode(optarg, &info.motor_toggle_mode)) {
				dc_pwm_cmd_print_usage(argv[0]);
				return -1;
			}
			break;
		default:
			dc_pwm_cmd_print_usage(argv[0]);
			return -1;
		}
	}

	fd = open("/dev/dc_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("open fail /dev/dc_motor_pwm\n");
		return 0;
	}

	switch (action) {
	case PWM_CMD_ACTION_START:
		ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);
		ioctl(fd, PWMIOC_START);
		break;
	case PWM_CMD_ACTION_BRAKE:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_BRAKE);
		break;
	case PWM_CMD_ACTION_STANDBY:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_STANDBY);
		break;
	case PWM_CMD_ACTION_RESTART:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_RESTART, (unsigned long)&info);
		break;
	case PWM_CMD_ACTION_REVERSE:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_REVERSE);
		break;
	case PWM_CMD_ACTION_FORWARD:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_FORWARD);
		break;
	case PWM_CMD_ACTION_IMM_START:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_START, (unsigned long)&info);
		break;
	default:
		close(fd);
		dc_pwm_cmd_print_usage(argv[0]);
		return -1;
	}

	close(fd);
	printf("%s /dev/dc_motor_pwm test\n", mode_text);
	return 0;
}

CONSOLE_CMD(dc_pwm_cmd_test, NULL, dc_pwm_cmd_test, CONSOLE_CMD_MODE_SELF, "pwm dc immediate cmd test")

static int group_pwm_test(int argc, char *argv[])
{
	int fd;
	int id = 0;
	bool stop_t = false;
	char path[64] = { 0 };
	struct pwm_info_s info = { 0 };
	uint32_t period_ns, duty_ns, polarity;
	period_ns = 1000000;
	duty_ns = 500000;
	polarity = 0;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "start",         1, 0, 's' },
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "stop",          1, 0, 'S' },
			{ "polarity",      1, 0, 'P' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "s:p:d:S:P:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 's':
			id = atoi(optarg);
			break;
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'P':
			polarity = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			id = atoi(optarg);
			break;
		default:
			print_usage(argv[0]);
			return -1;
		}
	}

	fd = open("/dev/group_pwm", O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", "/dev/group_pwm");
		return 0;
	}

	if (stop_t == true) {
		printf("stop %s test\n", "/dev/group_pwm");
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	info.period_ns = period_ns;
	info.duty_ns = duty_ns;

	info.pwm_grp_phs_ofst[0] = 0;
	info.pwm_grp_phs_ofst[1] = 1;
	info.pwm_grp_phs_ofst[2] = 2;
	info.pwm_grp_phs_ofst[3] = 3;

	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);

	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("start %s test\n", "/dev/group_pwm");

	return 0;
}

CONSOLE_CMD(group_pwm_test, NULL, group_pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

struct pwm_info_s step_info = { 0 };
static TaskHandle_t step_pwm_task_handle;

static void step_pwm_start_task(void *arg)
{
	int fd;

	fd = open("/dev/step_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", "/dev/step_motor_pwm");
		step_pwm_task_handle = NULL;
		vTaskDelete(NULL);
		return;
	}

	ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&step_info);
	ioctl(fd, PWMIOC_START);
	close(fd);
	printf("start %s test done\n", "/dev/step_motor_pwm");

	step_pwm_task_handle = NULL;
	vTaskDelete(NULL);
}

static void step_pwm_print_usage(const char *prog)
{
        printf("Usage: %s \n", prog);
        puts("  -s --start     		start pwm device id\n"
	     "  -p --period_ns  	set period_ns\n"
	     "  -d --duty_ns		set duty_ns\n"
	     "  -b --beat		set beat\n"
	     "  -P --ploarity		set ploarity\n"
	     "  -n --ploarity		set cnt_num\n"
	     "  -S --stop		stop pwm device id\n");
}

static int step_pwm_test(int argc, char *argv[])
{
	int fd;
	bool stop_t = false;
	uint32_t period_ns, duty_ns, beat, cnt_num;
	period_ns = 1000000;
	duty_ns = 500000;
	beat = 4;
	cnt_num = 65535;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "start",         1, 0, 's' },
			{ "period_ns",     1, 0, 'p' },
			{ "duty_ns",       1, 0, 'd' },
			{ "stop",          1, 0, 'S' },
			{ "cnt_num",         1, 0, 'n' },
			{ "beat",         1, 0, 'b' },
			{ "NULL",   	0, 0, 0 },
		};

		int c;

		c = getopt_long(argc, argv, "s:p:d:S:P:b:n:", lopts, NULL);

		if (c == -1) {
			break;
		}

		switch(c) {
		case 's':
			break;
		case 'p':
			period_ns = atoi(optarg);
			break;
		case 'd':
			duty_ns = atoi(optarg);
			break;
		case 'n':
			cnt_num = atoi(optarg);
			break;
		case 'b':
			beat = atoi(optarg);
			break;
		case 'S':
			stop_t = true;
			break;
		default:
			 step_pwm_print_usage(argv[0]);
			return -1;
		}
	}

	fd = open("/dev/step_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("%s open fail\n", "/dev/step_motor_pwm");
		return 0;
	}

	if (stop_t == true) {
		printf("stop %s test\n", "/dev/step_motor_pwm");
		ioctl(fd, PWMIOC_STOP);
		close(fd);
		return 0;
	}

	close(fd);

	if (step_pwm_task_handle) {
		eTaskState state = eTaskGetState(step_pwm_task_handle);

		if (state != eDeleted && state != eInvalid) {
			printf("step pwm task is running\n");
			return -1;
		}

		step_pwm_task_handle = NULL;
	}

	step_info.period_ns = period_ns;
	step_info.duty_ns = duty_ns;
	step_info.cnt_num = cnt_num;

	if (beat == 8)
		step_info.step_per_beat = STEP_MOTOR_8_BEAT;
	else
		step_info.step_per_beat = STEP_MOTOR_4_BEAT;

	step_info.motor_toggle_mode = MOTOR_TOGGLE_REVERSE_MODE;

	for (uint8_t i = 0; i < beat; i++)
		step_info.step_per_beat_todo[i] = i + 1;

	if (xTaskCreate(step_pwm_start_task, "step_pwm_test",
			configTASK_STACK_DEPTH, NULL,
			portPRI_TASK_NORMAL, &step_pwm_task_handle) != pdTRUE) {
		step_pwm_task_handle = NULL;
		printf("step pwm task create failed\n");
		return -1;
	}

	printf("start %s test in task\n", "/dev/step_motor_pwm");

	return 0;
}

CONSOLE_CMD(step_pwm_test, NULL, step_pwm_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

#define DELAY_TIME2	(30 * 1000)
static int step_pwm_ioctl_test(int argc, char *argv[])
{
	int fd = open("/dev/step_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("open fail /dev/dc_motor_pwm\n");
		return 0;
	}

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_BRAKE);
	usleep(DELAY_TIME2);

	ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_STANDBY);
	usleep(DELAY_TIME2);

	close(fd);

	return 0;
}

CONSOLE_CMD(step_pwm_ioctl_test, NULL, step_pwm_ioctl_test, CONSOLE_CMD_MODE_SELF, "pwm test operations")

static void step_pwm_cmd_print_usage(const char *prog)
{
	printf("Usage: %s\n", prog);
	puts("  -m --mode          brake|standby|restart|reverse|forward|imm-start\n"
	     "  -p --period_ns     set period_ns\n"
	     "  -d --duty_ns       set duty_ns\n"
	     "  -n --cnt_num       set cnt_num\n"
	     "  -b --beat          4|8\n"
	     "  -t --toggle_mode   forward|reverse\n");
}

static int step_pwm_cmd_test(int argc, char *argv[])
{
	int fd;
	enum pwm_cmd_action action = PWM_CMD_ACTION_BRAKE;
	const char *mode_text = "brake";
	struct pwm_info_s info = { 0 };

	info.period_ns = 1000000;
	info.duty_ns = 500000;
	info.cnt_num = 65535;
	info.step_per_beat = STEP_MOTOR_4_BEAT;
	info.motor_toggle_mode = MOTOR_TOGGLE_FORWARD_MODE;

	opterr = 0;
	optind = 0;

	while (1) {
		static const struct option lopts[] = {
			{ "mode",         1, 0, 'm' },
			{ "period_ns",    1, 0, 'p' },
			{ "duty_ns",      1, 0, 'd' },
			{ "cnt_num",      1, 0, 'n' },
			{ "beat",         1, 0, 'b' },
			{ "toggle_mode",  1, 0, 't' },
			{ "NULL",         0, 0, 0 },
		};
		int c;

		c = getopt_long(argc, argv, "m:p:d:n:b:t:", lopts, NULL);
		if (c == -1)
			break;

		switch (c) {
		case 'm':
			mode_text = optarg;
			if (parse_cmd_action(optarg, &action)) {
				step_pwm_cmd_print_usage(argv[0]);
				return -1;
			}
			break;
		case 'p':
			info.period_ns = atoi(optarg);
			break;
		case 'd':
			info.duty_ns = atoi(optarg);
			break;
		case 'n':
			info.cnt_num = atoi(optarg);
			break;
		case 'b':
			if (atoi(optarg) == 8)
				info.step_per_beat = STEP_MOTOR_8_BEAT;
			else
				info.step_per_beat = STEP_MOTOR_4_BEAT;
			break;
		case 't':
			if (parse_toggle_mode(optarg, &info.motor_toggle_mode)) {
				step_pwm_cmd_print_usage(argv[0]);
				return -1;
			}
			break;
		default:
			step_pwm_cmd_print_usage(argv[0]);
			return -1;
		}
	}

	for (uint8_t i = 0; i < 8; i++)
		info.step_per_beat_todo[i] = i + 1;

	fd = open("/dev/step_motor_pwm", O_RDWR);
	if (fd < 0) {
		printf("open fail /dev/step_motor_pwm\n");
		return 0;
	}

	switch (action) {
	case PWM_CMD_ACTION_START:
		ioctl(fd, PWMIOC_SETCHARACTERISTICS, (unsigned long)&info);
		ioctl(fd, PWMIOC_START);
		break;
	case PWM_CMD_ACTION_BRAKE:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_BRAKE);
		break;
	case PWM_CMD_ACTION_STANDBY:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_STANDBY);
		break;
	case PWM_CMD_ACTION_RESTART:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_RESTART, (unsigned long)&info);
		break;
	case PWM_CMD_ACTION_REVERSE:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_REVERSE);
		break;
	case PWM_CMD_ACTION_FORWARD:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_FORWARD);
		break;
	case PWM_CMD_ACTION_IMM_START:
		ioctl(fd, PWMIOC_MOTOR_IMMEDIATELY_START, (unsigned long)&info);
		break;
	default:
		close(fd);
		step_pwm_cmd_print_usage(argv[0]);
		return -1;
	}

	close(fd);
	printf("%s /dev/step_motor_pwm test\n", mode_text);
	return 0;
}

CONSOLE_CMD(step_pwm_cmd_test, NULL, step_pwm_cmd_test, CONSOLE_CMD_MODE_SELF, "pwm step immediate cmd test")
#endif
