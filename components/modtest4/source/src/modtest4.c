#include <stdio.h>
#include <kernel/hexport.h>
#include <modtest3.h>
#include "modtest4.h"

static const char g_str[] = "hello, world";

static inline int string_length(const char *s)
{
	int r = 0;
	for (; *s; ++s, ++r)
		;
	return r;
}

int modtest4_func2(int a, int b, int c)
{
	int r = c + modtest4_func1(a, b) + modtest4_func1(c, a) + modtest4_funcc() + string_length(g_str);
	printf("[%s: %d] r = %d\r\n", __FILE__, __LINE__, r);
	r += modtest4_func1(a, b);
	printf("[%s: %d] r + modtest1_func1(a, b) = %d\r\n", __FILE__, __LINE__, r);
	return r;
}

HEXPORT_SYMBOL(modtest4_func2);

int modtest4_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest4_func1);
