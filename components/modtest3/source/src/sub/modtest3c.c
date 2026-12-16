#include <kernel/hexport.h>

int modtest3c_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest3c_func2);

int modtest3c_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest3c_func1);
