#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <linux/string.h>

void *kmemdup(const void *src, size_t len, gfp_t gfp)
{
	void *p;
	p = malloc(len);
	if (p)
		memcpy(p, src, len);
	return p;
}
