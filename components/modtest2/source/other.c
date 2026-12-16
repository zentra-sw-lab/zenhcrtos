#include <kernel/hexport.h>

int modtest2_funcc(void)
{
	int a = __LINE__;
	return a;
}

HEXPORT_SYMBOL(modtest2_funcc);
