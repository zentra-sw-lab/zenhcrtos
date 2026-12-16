#ifndef HSVC_AV_PHOTO_MMZ_H
#define HSVC_AV_PHOTO_MMZ_H

#include <stddef.h>

#ifdef __linux__

unsigned long hsvc_mmz_virt_to_phys(const void *ptr);
void hsvc_mmz_cache_clean(const void *ptr, size_t size);

#endif

#endif
