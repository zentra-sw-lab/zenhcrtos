#include <kernel/hexport.h>

int modtest3b_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest3b_func2);

int modtest3b_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest3b_func1);
