#include <lvgl/lvgl.h>
#include <pthread.h>
#include <kernel/lib/console.h>
#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include "ui.h"

extern int SAMGR_BootstrapInit(void);
struct termios orig_termios;
static void init_terminal_settings(void) {
	struct termios cur_termios;
	tcgetattr(STDIN_FILENO, &cur_termios);
	orig_termios = cur_termios;
	cur_termios.c_iflag &= ~(ICRNL);
	cur_termios.c_lflag &= ~(ICANON | ECHO);
	tcsetattr(STDIN_FILENO, TCSANOW, &cur_termios);
}

static void restore_terminal_settings(void) {
	tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
}

static int init_pty(void)
{
	int master_fd = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
	if (master_fd < 0) {
		perror("posix_openpt");
		return -1;
	}
	if (grantpt(master_fd) || unlockpt(master_fd)) {
		perror("grantpt/unlockpt");
		close(master_fd);
		return -1;
	}
	char slave_path[256];
	if (ptsname_r(master_fd, slave_path, sizeof(slave_path)) < 0) {
		close(master_fd);
		return -1;
	}
	printf("Slave PTY: %s\n", slave_path);

	char dev_path[64];
	/* TODO: app name get by config */
	sprintf(dev_path, "/dev/pty_app_projector");
	unlink(dev_path);
	if (symlink(slave_path, dev_path) == -1) {
		perror("symlink");
		return -1;
	}
	return master_fd;
}

static void app_main(void)
{
	int master_fd = init_pty();
	if (master_fd < 0) {
		printf("init pty failed\n");
		return;
	}
	dup2(master_fd, STDIN_FILENO);

	init_terminal_settings();

	SAMGR_BootstrapInit();
	console_init();
	console_run_cmd("app");
	console_start();
	for (;;) {
		sleep(1);
	}
	close(master_fd);
	close(STDIN_FILENO);
	restore_terminal_settings();
}

int main(void)
{
	app_main();
	return 0;
}
