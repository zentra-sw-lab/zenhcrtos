#include <stdio.h>
#include <kernel/lib/console.h>
#include <kernel/hexport.h>
#include <kernel/module.h>
#include <linux/mutex.h>
#include "modtest1.h"

static DEFINE_MUTEX(modmutex);

int modtest1_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest1_func2);

int modtest1_func1(int a, int b)
{
	int r;
	mutex_lock(&modmutex);
	r = a + b;
	mutex_unlock(&modmutex);
	return r;
}

HEXPORT_SYMBOL(modtest1_func1);

static int mod_console_test_start(int argc, char *argv[])
{
	printf("hello, this is %s\r\n", __func__);
	return 0;
}

CONSOLE_CMD(modcmd, NULL, mod_console_test_start, CONSOLE_CMD_MODE_SELF, "dynamic module console cmd test entry")

static int mod1_init(void)
{
	printf("module auto init %s\r\n", __func__);
	return 0;
}

static int mod1_exit(void)
{
	printf("module auto exit %s\r\n", __func__);
	return 0;
}

module_driver(mod1, mod1_init, mod1_exit, 0)
