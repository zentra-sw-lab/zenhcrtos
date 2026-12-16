#ifndef __LINUX_CACHE_H
#define __LINUX_CACHE_H

#ifndef ____cacheline_aligned
#define ____cacheline_aligned __attribute__((__aligned__(32)))
#endif

#define L1_CACHE_SHIFT		5
#define L1_CACHE_BYTES		(1 << L1_CACHE_SHIFT)


#endif /* __LINUX_CACHE_H */
