#include <kernel/hexport.h>

int modtest4a_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest4a_func2);

int modtest4a_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest4a_func1);

int modtest4_funcc(void)
{
	int a = __LINE__;
	return a;
}

HEXPORT_SYMBOL(modtest4_funcc);
