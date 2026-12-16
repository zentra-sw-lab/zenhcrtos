#include <kernel/hexport.h>
#include "modtest3.h"

int modtest3_func2(int a, int b, int c)
{
	return a + b + c;
}

HEXPORT_SYMBOL(modtest3_func2);

int modtest3_func1(int a, int b)
{
	return a + b;
}

HEXPORT_SYMBOL(modtest3_func1);
