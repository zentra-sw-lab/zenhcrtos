#include <stdio.h>
#include <kernel/hexport.h>
#include <modtest1.h>
#include "modtest2.h"

static int volatile g_a = 114514;
static int volatile g_b;

static const char g_str[] = "hello, world";

static inline int string_length(const char *s)
{
	int r = 0;
	for (; *s; ++s, ++r)
		;
	return r;
}

int modtest2_func1(int a, int b)
{
	int c = a + b;
	int d = a / b;
	g_a += c + d + a + b;
	g_b += g_a / 2;
	return g_a;
}

HEXPORT_SYMBOL(modtest2_func1);

int modtest2_func_b(int a, int b, int c)
{
	int r = g_b + c + modtest2_func1(a, b) + modtest2_func1(c, a) + modtest2_funcc() + string_length(g_str);
	printf("[%s: %d] r = %d\r\n", __FILE__, __LINE__, r);
	r += modtest1_func1(a, b);
	printf("[%s: %d] r + modtest1_func1(a, b) = %d\r\n", __FILE__, __LINE__, r);
	r += modtest1_func2(a, b, c);
	printf("[%s: %d] r + modtest1_func2(a, b, c) = %d\r\n", __FILE__, __LINE__, r);
	return r;
}

HEXPORT_SYMBOL(modtest2_func_b);

int modtest2_func_d(int a, int b)
{
	int r = a + b;
	printf("[%s: %d] printf: a + b = %d\r\n", __FILE__, __LINE__, a + b);
	fprintf(stderr, "[%s: %d] fprintf: a + b = %d\r\n", __FILE__, __LINE__, a + b);
	return r;
}

HEXPORT_SYMBOL(modtest2_func_d);

char *modtest2_func_e(const char *s)
{
	return strdup(s);
}

HEXPORT_SYMBOL(modtest2_func_e);
