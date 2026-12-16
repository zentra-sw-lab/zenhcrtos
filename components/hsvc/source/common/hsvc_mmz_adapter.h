#ifndef HSVC_MMZ_ADAPTER_H
#define HSVC_MMZ_ADAPTER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
#include <stdlib.h>
#include <malloc.h>
#include <string.h>

#define HSVC_MMZ_DEFAULT_ALIGNMENT 32

static inline void mmz_free(int id, void *ptr) { (void)id; _aligned_free(ptr); }
static inline void *mmz_memalign(int id, size_t alignment, size_t size) { (void)id; return _aligned_malloc(size, alignment); }
static inline void *mmz_malloc(int id, size_t size) { (void)id; return _aligned_malloc(size, HSVC_MMZ_DEFAULT_ALIGNMENT); }
static inline void *mmz_zalloc(int id, size_t size)
{
	void *ptr = mmz_malloc(id, size);
	if (ptr) {
		memset(ptr, 0, size);
	}
	return ptr;
}
static inline void *mmz_calloc(int id, size_t nmemb, size_t size)
{
	if (size != 0 && nmemb > ((size_t)-1) / size) {
		return NULL;
	}
	return mmz_zalloc(id, nmemb * size);
}
static inline void *mmz_realloc(int id, void *ptr, size_t size)
{
	(void)id;
	return _aligned_realloc(ptr, size, HSVC_MMZ_DEFAULT_ALIGNMENT);
}

#else
#include <hcuapi/mmz.h>
#endif

#ifdef __cplusplus
}
#endif

#endif /* HSVC_MMZ_ADAPTER_H */
