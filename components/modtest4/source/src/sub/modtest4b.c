#include <kernel/hexport.h>

int modtest4b_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest4b_func2);

int modtest4b_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest4b_func1);
