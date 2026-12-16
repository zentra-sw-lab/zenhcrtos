#include <kernel/hexport.h>

int modtest4c_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest4c_func2);

int modtest4c_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest4c_func1);
