#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/console.h>
#include <kernel/lib/backtrace.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <hcuapi/mmz.h>

#define CONFIG_MEM_FIXED_PAGESIZE 1

#define DEFAULT_BLOCKLOG	(12)

#if (CONFIG_MEM_FIXED_PAGESIZE == 1)
#define BLKSZ  (1 << DEFAULT_BLOCKLOG)
#define BLKLOG  (DEFAULT_BLOCKLOG)
#define POOL_BLKLOG  (DEFAULT_BLOCKLOG)
#else
#define BLKSZ  (pool->blksz)
#define BLKLOG  (blklog)
#define POOL_BLKLOG  (pool->blklog)
#endif

#define NODE_MAGIC		(0xA5A5)

#define LEAK_DETECTING		(1 << 0)
/* Forward declaration - BSD internal pool structure */
struct bsd_pool_head;
struct bsd_pool_head *gMM[MMZ_NR_POOL] = { NULL };
#ifdef CONFIG_MEM_DEBUG_MONITOR
static bool gLeakDetect = 0;
#endif

/* ============================================================================
 * Platform-specific Configuration for AVL Tree Index Types
 * ============================================================================ */

#ifdef CONFIG_MEM_RBTREE_ENABLE
/* Platform detection: __HCRTOS__ indicates embedded system (HCRTOS), otherwise PC */
#ifdef __HCRTOS__
/* Embedded system mode (HCRTOS): use smaller types for space efficiency */
#define BSD_AVL_INDEX_TYPE		uint16_t
#define BSD_AVL_SIZE_TYPE		uint16_t
#else
/* PC system mode: use larger types for capacity */
#define BSD_AVL_INDEX_TYPE		uint32_t
#define BSD_AVL_SIZE_TYPE		uint32_t
#endif

/* Type alias for RB tree node indices */
typedef BSD_AVL_INDEX_TYPE avl_index_t;
typedef BSD_AVL_SIZE_TYPE avl_size_t;

#define RB_BLACK 0
#define RB_RED   1
#endif /* CONFIG_MEM_RBTREE_ENABLE */

#define KB			(1024UL)
#define MB			(1024UL * 1024UL)
#define GB			(1024UL * 1024UL * 1024UL)
#ifndef MIN
#define MIN(a, b)		(((a) < (b)) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b)		(((a) < (b)) ? (b) : (a))
#endif

#define MEM_ALIGN_SIZE		sizeof(uint32_t)
#define BLOCKIFY(pool, size)	(((size) + (BLKSZ - 1)) >> POOL_BLKLOG)
#define BASE_2			(2)

/*
 * Fast log2 calculation: returns the smallest log such that 2^log >= size
 * Optimized version using bit operations instead of loop division
 * This replaces the original: log=1; --size; while((size/=2)!=0) ++log;
 */
static inline size_t fast_log2(size_t size)
{
	if (size == 0)
		return 1;

	/* Decrement size as in original logic */
	--size;

	/* Handle edge case: if size becomes 0, return log=1 */
	if (size == 0)
		return 1;

#if defined(__GNUC__) || defined(__clang__)
	/* Use builtin count leading zeros for O(1) operation */
	/* log2 = (bits_in_size_t - clz(size)) */
	/* Optimized: use bit operations instead of loop */
	/* Count how many right-shifts needed: floor(log2(size)) + 1 */
	/* Use __builtin_clzl to find MSB position in O(1) */

	size_t bits = sizeof(size_t) * 8;
	size_t clz = __builtin_clzl(size);
	size_t msb_pos = bits - clz - 1;  /* MSB position (0-indexed) */

	/* Original logic: log starts at 1, then counts divisions until size becomes 0 */
	/* Number of divisions = number of bits needed to represent size */
	/* For size=7 (binary 111): need 3 divisions -> log = 1 + 3 = 4? No, let me check... */
	/* Actually: 7/2=3(log=2), 3/2=1(log=3), 1/2=0 -> log=3 */
	/* So: log = 1 + floor(log2(size)) = 1 + msb_pos */
	/* But wait, msb_pos for 7 is 2 (0-indexed), so 1+2=3 ✓ */

	return 1 + msb_pos;
#else
	/* Fallback: use bit scan for non-GCC compilers */
	/* Find the position of the most significant bit */
	size_t log = 1;
	size_t temp = size;

	/* Bit scan: shift right until zero */
	if (temp & 0xFFFFFFFF00000000UL) { log += 32; temp >>= 32; }
	if (temp & 0x00000000FFFF0000UL) { log += 16; temp >>= 16; }
	if (temp & 0x000000000000FF00UL) { log += 8;  temp >>= 8;  }
	if (temp & 0x00000000000000F0UL) { log += 4;  temp >>= 4;  }
	if (temp & 0x000000000000000CUL) { log += 2;  temp >>= 2;  }
	if (temp & 0x0000000000000002UL) { log += 1;  temp >>= 1;  }
	if (temp & 0x0000000000000001UL) { log += 1; }

	return log;
#endif
}

/* Address to block number and vice versa */
#define BLOCK(pool, A)		((((size_t)((char *)(A) - (char *)(pool->base))) >> POOL_BLKLOG) + 1)
#define ADDRESS(pool, B)	((void *)((char *)(pool->base) + (((B) - 1) << POOL_BLKLOG)))

/*
 * Number of contiguous free blocks allowed to build up at the end of
 * memory before they will be returned to the system
 */
#define FINAL_FREE_BLOCKS	(8)

/* Data structure giving per-block information */
typedef union {
	/* Heap information for a busy block */
	struct {
#ifdef CONFIG_MEM_DEBUG_MONITOR
		/*
		 * Zero for a free block
		 * One for a busy block
		 */
		int status;
#endif
		/*
		 * Zero for a large (multiblock) object, or positive giving the
		 * logarithm to the base two of the fragment size
		 */
		int type;
		union {
			struct {
				size_t nfree; /* Free frags in a fragmented block */
				size_t first; /* First free fragment of the block */
			} frag;

			/*
			 * For a large object, in its first block, this has the number
			 * of blocks in the object.  In the other blocks, this has a
			 * negative number which says how far back the first block is
			 */
			size_t size;
		} info;
	} busy;

	/*
	 * Heap information for a free block
	 * (that may be the first of a free cluster)
	 */
	struct {
#ifdef CONFIG_MEM_DEBUG_MONITOR
		int status;
#endif
#ifdef CONFIG_MEM_RBTREE_ENABLE
		/* Dual RB tree nodes for O(log n) operations */
		avl_size_t size;		/* Size of the free block (in blocks) */
		uint8_t size_rb_color;		/* Color for size RB tree (0=black, 1=red) */
		uint8_t index_rb_color;		/* Color for index RB tree (0=black, 1=red) */
		avl_index_t size_rb_left;	/* Left child index for size tree (0 = NULL) */
		avl_index_t size_rb_right;	/* Right child index for size tree (0 = NULL) */
		avl_index_t index_rb_left;	/* Left child index for index tree (0 = NULL) */
		avl_index_t index_rb_right;	/* Right child index for index tree (0 = NULL) */
#else
		size_t size; /* Size (in blocks) of a free cluster */
		size_t next; /* Index of next free cluster */
		size_t prev; /* Index of previous free cluster */
#endif
	} free;
} heap_info;

/* Doubly linked lists of free fragments */
struct list {
	struct list *next;
	struct list *prev;
};


/* BSD internal pool structure - private to BSD allocator */
struct bsd_pool_head {
	void		*base;
	void		*top;
	void		*ptr;
	size_t		size;
	const char	*name;

	heap_info	*info;
	void		*info_end;
	size_t		info_size;
	size_t		info_index;
	size_t		info_limit;

	size_t		chunks_used;
	size_t		bytes_used;
	size_t		chunks_free;
	size_t		bytes_free;

	size_t		blklog;
	size_t		blksz;
	struct list	frag[0];

#ifdef CONFIG_MEM_RBTREE_ENABLE
	/* Dual Red-Black trees for fast free block lookup */
	/* Size tree: O(log n) best-fit search for malloc */
	/* Index tree: O(log n) neighbor search for free/merge (replaces O(n) linear search) */
	avl_index_t free_tree_size_root;	/* Root index of size tree (0 = empty) */
	avl_index_t free_tree_index_root;	/* Root index of index tree (0 = empty) */
#endif
};

#ifdef CONFIG_MEM_DEBUG_MONITOR
struct node_info {
	unsigned short	magic;
	unsigned short	status;
	size_t		size;
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	unsigned int	taskid;
#endif
	unsigned int	lr[CONFIG_MEM_DEBUG_LR_CNT];
};
static int check_nodes(void *ptr, struct node_info *n, void *usrdata);
#endif

static void __free(struct bsd_pool_head *pool, void * ptr);
static void *__align(struct bsd_pool_head *pool, size_t size);
static void init_blocks(struct bsd_pool_head *pool, void *start, size_t size);

#ifdef CONFIG_MEM_RBTREE_ENABLE
/* ============================================================================
 * 辅助宏与内部工具
 * ============================================================================ */
#define S_LEFT(i)  info[i].free.size_rb_left
#define S_RIGHT(i) info[i].free.size_rb_right
#define S_COL(i)   info[i].free.size_rb_color

#define I_LEFT(i)  info[i].free.index_rb_left
#define I_RIGHT(i) info[i].free.index_rb_right
#define I_COL(i)   info[i].free.index_rb_color

static inline int is_red_s(heap_info *info, avl_index_t i) { return (i != 0 && S_COL(i) == RB_RED); }
static inline int is_red_i(heap_info *info, avl_index_t i) { return (i != 0 && I_COL(i) == RB_RED); }

/* 尺寸树比较：主键为size，次键为index(即数组下标) */
static int cmp_size(heap_info *info, avl_index_t a, avl_index_t b) {
	if (info[a].free.size < info[b].free.size) return -1;
	if (info[a].free.size > info[b].free.size) return 1;
	return (a < b) ? -1 : (a > b ? 1 : 0);
}

/* ============================================================================
 * 尺寸树 (Size Tree) 核心逻辑
 * ============================================================================ */

static avl_index_t rot_l_s(heap_info *info, avl_index_t h) {
	avl_index_t x = S_RIGHT(h); S_RIGHT(h) = S_LEFT(x); S_LEFT(x) = h;
	S_COL(x) = S_COL(h); S_COL(h) = RB_RED; return x;
}

static avl_index_t rot_r_s(heap_info *info, avl_index_t h) {
	avl_index_t x = S_LEFT(h); S_LEFT(h) = S_RIGHT(x); S_RIGHT(x) = h;
	S_COL(x) = S_COL(h); S_COL(h) = RB_RED; return x;
}

static void flip_s(heap_info *info, avl_index_t h) {
	S_COL(h) = !S_COL(h); S_COL(S_LEFT(h)) = !S_COL(S_LEFT(h)); S_COL(S_RIGHT(h)) = !S_COL(S_RIGHT(h));
}

static avl_index_t balance_s(heap_info *info, avl_index_t h) {
	if (is_red_s(info, S_RIGHT(h))) h = rot_l_s(info, h);
	if (is_red_s(info, S_LEFT(h)) && is_red_s(info, S_LEFT(S_LEFT(h)))) h = rot_r_s(info, h);
	if (is_red_s(info, S_LEFT(h)) && is_red_s(info, S_RIGHT(h))) flip_s(info, h);
	return h;
}

static avl_index_t move_red_l_s(heap_info *info, avl_index_t h) {
	flip_s(info, h);
	if (is_red_s(info, S_LEFT(S_RIGHT(h)))) {
		S_RIGHT(h) = rot_r_s(info, S_RIGHT(h)); h = rot_l_s(info, h); flip_s(info, h);
	}
	return h;
}

static avl_index_t move_red_r_s(heap_info *info, avl_index_t h) {
	flip_s(info, h);
	if (is_red_s(info, S_LEFT(S_LEFT(h)))) { h = rot_r_s(info, h); flip_s(info, h); }
	return h;
}

static avl_index_t delete_min_s(heap_info *info, avl_index_t h, avl_index_t *min_idx) {
	if (S_LEFT(h) == 0) { *min_idx = h; return 0; }
	if (!is_red_s(info, S_LEFT(h)) && !is_red_s(info, S_LEFT(S_LEFT(h)))) h = move_red_l_s(info, h);
	S_LEFT(h) = delete_min_s(info, S_LEFT(h), min_idx);
	return balance_s(info, h);
}

static avl_index_t insert_s(heap_info *info, avl_index_t h, avl_index_t n) {
	if (h == 0) { S_COL(n) = RB_RED; S_LEFT(n) = S_RIGHT(n) = 0; return n; }
	if (cmp_size(info, n, h) < 0) S_LEFT(h) = insert_s(info, S_LEFT(h), n);
	else S_RIGHT(h) = insert_s(info, S_RIGHT(h), n);
	return balance_s(info, h);
}

static avl_index_t remove_s(heap_info *info, avl_index_t h, avl_index_t n) {
	if (cmp_size(info, n, h) < 0) {
		if (!is_red_s(info, S_LEFT(h)) && !is_red_s(info, S_LEFT(S_LEFT(h)))) h = move_red_l_s(info, h);
		S_LEFT(h) = remove_s(info, S_LEFT(h), n);
	} else {
		if (is_red_s(info, S_LEFT(h))) h = rot_r_s(info, h);
		if (cmp_size(info, n, h) == 0 && S_RIGHT(h) == 0) return 0;
		if (!is_red_s(info, S_RIGHT(h)) && !is_red_s(info, S_LEFT(S_RIGHT(h)))) h = move_red_r_s(info, h);
		if (cmp_size(info, n, h) == 0) {
			avl_index_t m; S_RIGHT(h) = delete_min_s(info, S_RIGHT(h), &m);
			S_LEFT(m) = S_LEFT(h); S_RIGHT(m) = S_RIGHT(h); S_COL(m) = S_COL(h); h = m;
		} else S_RIGHT(h) = remove_s(info, S_RIGHT(h), n);
	}
	return balance_s(info, h);
}

/* ============================================================================
 * 索引树 (Index Tree) 核心逻辑 (逻辑与尺寸树完全对称)
 * ============================================================================ */

static avl_index_t rot_l_i(heap_info *info, avl_index_t h) {
	avl_index_t x = I_RIGHT(h); I_RIGHT(h) = I_LEFT(x); I_LEFT(x) = h;
	I_COL(x) = I_COL(h); I_COL(h) = RB_RED; return x;
}

static avl_index_t rot_r_i(heap_info *info, avl_index_t h) {
	avl_index_t x = I_LEFT(h); I_LEFT(h) = I_RIGHT(x); I_RIGHT(x) = h;
	I_COL(x) = I_COL(h); I_COL(h) = RB_RED; return x;
}

static void flip_i(heap_info *info, avl_index_t h) {
	I_COL(h) = !I_COL(h); I_COL(I_LEFT(h)) = !I_COL(I_LEFT(h)); I_COL(I_RIGHT(h)) = !I_COL(I_RIGHT(h));
}

static avl_index_t balance_i(heap_info *info, avl_index_t h) {
	if (is_red_i(info, I_RIGHT(h))) h = rot_l_i(info, h);
	if (is_red_i(info, I_LEFT(h)) && is_red_i(info, I_LEFT(I_LEFT(h)))) h = rot_r_i(info, h);
	if (is_red_i(info, I_LEFT(h)) && is_red_i(info, I_RIGHT(h))) flip_i(info, h);
	return h;
}

static avl_index_t move_red_l_i(heap_info *info, avl_index_t h) {
	flip_i(info, h);
	if (is_red_i(info, I_LEFT(I_RIGHT(h)))) {
		I_RIGHT(h) = rot_r_i(info, I_RIGHT(h)); h = rot_l_i(info, h); flip_i(info, h);
	}
	return h;
}

static avl_index_t move_red_r_i(heap_info *info, avl_index_t h) {
	flip_i(info, h);
	if (is_red_i(info, I_LEFT(I_LEFT(h)))) { h = rot_r_i(info, h); flip_i(info, h); }
	return h;
}

static avl_index_t delete_min_i(heap_info *info, avl_index_t h, avl_index_t *m_idx) {
	if (I_LEFT(h) == 0) { *m_idx = h; return 0; }
	if (!is_red_i(info, I_LEFT(h)) && !is_red_i(info, I_LEFT(I_LEFT(h)))) h = move_red_l_i(info, h);
	I_LEFT(h) = delete_min_i(info, I_LEFT(h), m_idx);
	return balance_i(info, h);
}

static avl_index_t insert_i(heap_info *info, avl_index_t h, avl_index_t n) {
	if (h == 0) { I_COL(n) = RB_RED; I_LEFT(n) = I_RIGHT(n) = 0; return n; }
	if (n < h) I_LEFT(h) = insert_i(info, I_LEFT(h), n);
	else I_RIGHT(h) = insert_i(info, I_RIGHT(h), n);
	return balance_i(info, h);
}

static avl_index_t remove_i(heap_info *info, avl_index_t h, avl_index_t n) {
	if (n < h) {
		if (!is_red_i(info, I_LEFT(h)) && !is_red_i(info, I_LEFT(I_LEFT(h)))) h = move_red_l_i(info, h);
		I_LEFT(h) = remove_i(info, I_LEFT(h), n);
	} else {
		if (is_red_i(info, I_LEFT(h))) h = rot_r_i(info, h);
		if (n == h && I_RIGHT(h) == 0) return 0;
		if (!is_red_i(info, I_RIGHT(h)) && !is_red_i(info, I_LEFT(I_RIGHT(h)))) h = move_red_r_i(info, h);
		if (n == h) {
			avl_index_t m; I_RIGHT(h) = delete_min_i(info, I_RIGHT(h), &m);
			I_LEFT(m) = I_LEFT(h); I_RIGHT(m) = I_RIGHT(h); I_COL(m) = I_COL(h); h = m;
		} else I_RIGHT(h) = remove_i(info, I_RIGHT(h), n);
	}
	return balance_i(info, h);
}

/* ============================================================================
 * 公开 API 实现
 * ============================================================================ */

static void drrb_insert(struct bsd_pool_head *pool, avl_index_t block_idx) {
	pool->free_tree_size_root = insert_s(pool->info, pool->free_tree_size_root, block_idx);
	pool->info[pool->free_tree_size_root].free.size_rb_color = RB_BLACK;

	pool->free_tree_index_root = insert_i(pool->info, pool->free_tree_index_root, block_idx);
	pool->info[pool->free_tree_index_root].free.index_rb_color = RB_BLACK;
}

static void drrb_remove(struct bsd_pool_head *pool, avl_index_t block_idx) {
	if (pool->free_tree_size_root) {
		pool->free_tree_size_root = remove_s(pool->info, pool->free_tree_size_root, block_idx);
		if (pool->free_tree_size_root) pool->info[pool->free_tree_size_root].free.size_rb_color = RB_BLACK;
	}
	if (pool->free_tree_index_root) {
		pool->free_tree_index_root = remove_i(pool->info, pool->free_tree_index_root, block_idx);
		if (pool->free_tree_index_root) pool->info[pool->free_tree_index_root].free.index_rb_color = RB_BLACK;
	}
}

static avl_index_t drrb_find_best_fit_size(struct bsd_pool_head *pool, size_t target_size) {
	heap_info *info = pool->info;
	avl_index_t curr = pool->free_tree_size_root, best = 0;
	while (curr) {
		if (info[curr].free.size >= target_size) { best = curr; curr = S_LEFT(curr); }
		else curr = S_RIGHT(curr);
	}
	return best;
}

static avl_index_t drrb_find_first_fit_size(struct bsd_pool_head *pool, size_t target_size) {
	heap_info *info = pool->info;
	avl_index_t curr = pool->free_tree_size_root, best = 0;
	while (curr) {
		if (info[curr].free.size >= target_size) { return curr; }
		else curr = S_RIGHT(curr);
	}
	return best;
}

static avl_index_t drrb_find_prev_index(struct bsd_pool_head *pool, avl_index_t target_idx) {
	heap_info *info = pool->info;
	avl_index_t curr = pool->free_tree_index_root, prev = 0;
	while (curr) {
		if (curr < target_idx) { prev = curr; curr = I_RIGHT(curr); }
		else curr = I_LEFT(curr);
	}
	return prev;
}

static avl_index_t drrb_find_next_index(struct bsd_pool_head *pool, avl_index_t target_idx) {
	heap_info *info = pool->info;
	avl_index_t curr = pool->free_tree_index_root, next = 0;
	while (curr) {
		if (curr > target_idx) { next = curr; curr = I_LEFT(curr); }
		else curr = I_RIGHT(curr);
	}
	return next;
}

static avl_index_t drrb_max_index_tree(struct bsd_pool_head *pool) {
	heap_info *info = pool->info;
	avl_index_t curr = pool->free_tree_index_root;
	if (!curr) return 0;
	while (I_RIGHT(curr)) curr = I_RIGHT(curr);
	return curr;
}

#endif /* CONFIG_MEM_RBTREE_ENABLE */

/*
 * Get nbytes more RAM.
 * We just increment a pointer in what's
 * left of memory in the pool
 */
static void *__sbrk(struct bsd_pool_head *pool, size_t nbytes)
{
	void *base = NULL;

	if (pool->ptr + nbytes < pool->top) {
		base = pool->ptr;
		pool->ptr += nbytes;
		return base;
	} else {
		return NULL;
	}
}


/* aligned allocation */
static void *__align(struct bsd_pool_head *pool, size_t size)
{
	void *result = NULL;
	size_t adj = 0;

	if (UINT_MAX == size) {
		return NULL;
	}

	result = __sbrk(pool, size);
	if (!result)
		return NULL;

	adj = (size_t)result & (BLKSZ - 1);
	if (adj) {
		adj = BLKSZ - adj;
		__sbrk(pool, adj);
		result += adj;
	}

	return result;
}

static void init_blocks(struct bsd_pool_head *pool, void *start, size_t size)
{
	size_t block = 0;
	size_t blocks = 0;

	block = BLOCK(pool, (void *)start);
	blocks = BLOCKIFY(pool, size);
#ifdef CONFIG_MEM_DEBUG_MONITOR
	pool->info[block].busy.status = 1;
#endif
	pool->info[block].busy.type = 0;
	pool->info[block].busy.info.size = blocks;
#ifdef CONFIG_MEM_DEBUG_MONITOR
	while (--blocks > 0) {
		pool->info[block + blocks].busy.status = 1;
		pool->info[block + blocks].busy.info.size = -blocks;
		pool->info[block + blocks].busy.type = 0;
	}
#endif
}

/* Get neatly aligned memory, initializing or
growing the heap info table as necessary. */
static void *morecore(struct bsd_pool_head *pool, size_t size)
{
	void *result = NULL;
	heap_info *newinfo = NULL;
	heap_info *oldinfo = NULL;
	size_t newsize = 0;
	size_t block;
	size_t blocks;

	result = __align(pool, size);
	if (NULL == result) {
		return NULL;
	}

	/* Check if we need to grow the info table.  */
	block = BLOCK(pool, result + size);
	if (block > pool->info_size) {
		newsize = pool->info_size;
		while (block > newsize) {
			newsize *= 2;
		}

		newinfo = (heap_info *)__align(pool, newsize * sizeof(heap_info));
		if (NULL == newinfo) {
			__sbrk(pool, -size);
			return NULL;
		}

		memcpy(newinfo, pool->info, pool->info_size * sizeof(heap_info));
		memset(&newinfo[pool->info_size], 0,
		       (newsize - pool->info_size) * sizeof(heap_info));
		oldinfo = pool->info;
		newinfo[BLOCK(pool, oldinfo)].busy.type = 0;
		newinfo[BLOCK(pool, oldinfo)].busy.info.size =
			BLOCKIFY(pool, pool->info_size * sizeof(heap_info));
		pool->info = newinfo;

		/* Account for the _info block itself in the statistics.  */
		pool->bytes_used += newsize * sizeof(heap_info);
		++pool->chunks_used;
		__free(pool, oldinfo);
		pool->info_size = newsize;
		pool->info_end = (void *)pool->info + pool->info_size * sizeof(heap_info);

		block = BLOCK(pool, (void *)newinfo);
		blocks = BLOCKIFY(pool, newsize * sizeof(heap_info));
#ifdef CONFIG_MEM_DEBUG_MONITOR
		newinfo[block].busy.status = 1;
#endif
		newinfo[block].busy.type = 0;
		newinfo[block].busy.info.size = blocks;
#ifdef CONFIG_MEM_DEBUG_MONITOR
		while (--blocks > 0) {
			newinfo[block + blocks].busy.status = 1;
			newinfo[block + blocks].busy.info.size = -blocks;
			newinfo[block + blocks].busy.type = 0;
		}
#endif
	}

	pool->info_limit = block;

	return result;
}

#ifdef CONFIG_MEM_DEBUG_MONITOR
static void check_free(struct bsd_pool_head *pool, void *ptr)
{
	int type = 0;
	size_t block = 0;
	size_t blocks = 0;
	heap_info *info = pool->info;

	block = BLOCK(pool, ptr);
	type = info[block].busy.type;

	if (type == 0) {
		struct node_info *n;
		blocks = info[block].busy.info.size;
		n = (struct node_info *)(ptr + blocks * BLKSZ - sizeof(struct node_info));
		assert(check_nodes(ptr, n, NULL) == 0);
		return;
	}

	if (type != 0) {
		struct node_info *n;
		n = (struct node_info *)(ptr + (1 << type) - sizeof(struct node_info));
		assert(check_nodes(ptr, n, NULL) == 0);
		return;
	}

	return;
}
#endif

void free(void * ptr)
{
	if ((NULL == ptr) || (ptr >= gMM[MMZ_ID_SYSMEM]->top)) {
		return;
	}

#ifdef CONFIG_MEM_DEBUG_MONITOR
	check_free(gMM[MMZ_ID_SYSMEM], ptr);
#endif

	taskENTER_CRITICAL();
	__free(gMM[MMZ_ID_SYSMEM], ptr);
	taskEXIT_CRITICAL();

	return;
}

#ifdef CONFIG_MEM_RBTREE_ENABLE
/* Allocate memory from the heap.  */
static void *__malloc(struct bsd_pool_head *pool, size_t size)
{
	void *result = NULL;
	size_t block = 0;
	size_t blocks = 0;
	size_t blocksz = 0;
	size_t lastblocks = 0;
	register size_t i = 0;
	struct list *next = NULL;
	heap_info *info = pool->info;

	/*
	 * ANSI C allows `malloc (0)' to either return NULL, or to return a
	 * valid address you can realloc and free (though not dereference).
	 * It turns out that some extant code (sunrpc, at least Ultrix's version)
	 * expects `malloc (0)' to return non-NULL and breaks otherwise. Be compatible
	 */
	if (UINT_MAX == size) {
		return result;
	}

	/* round up */
	size = MAX(size, sizeof(struct list));

	/* Determine the allocation policy based on the request size */

	/* 2 need fragment of a block */
	if (size <= (BLKSZ >> 1)) {
		/*
		 * Small allocation to receive a fragment of a block.
		 * Determine the logarithm to base two of the fragment size
		 * Optimized: use fast_log2 instead of loop division
		 */
		size_t log = fast_log2(size);
		size_t fragsz = 1 << log;

		/* Look in the fragment lists for a free fragment of the desired size */
		next = pool->frag[log].next;
		if (next != NULL) {
			/*
			 * There are free fragments of this size.
			 * Pop a fragment out of the fragment list and return it.
			 * Update the block's nfree and first counters
			 */
			result = (void *)next;
			next->prev->next = next->next;
			if (next->next != NULL) {
				next->next->prev = next->prev;
			}
			block = BLOCK(pool, result);
			if (--info[block].busy.info.frag.nfree != 0) {
				info[block].busy.info.frag.first = (((size_t)next->next) & (BLKSZ - 1)) >> log;
			} else {
				info[block].busy.info.frag.first = -1;
			}

			/* Update the statistics.  */
			++pool->chunks_used;
			pool->bytes_used += fragsz;
			--pool->chunks_free;
			pool->bytes_free -= fragsz;
		} else {
			/*
			 * No free fragments of the desired size, so get a new block
			 * and break it into fragments, returning the first
			 */

			/* 3 only once recursive self-call */
			result = (void *)__malloc(pool, BLKSZ);
			if (NULL == result) {
				return NULL;
			}

			/* Link all fragments but the first into the free list */
			for (i = 1; i < (size_t)(BLKSZ >> log); ++i) {
				next = (struct list *)((char *)result + (i << log));
				next->next = pool->frag[log].next;
				next->prev = &pool->frag[log];
				next->prev->next = next;
				if (next->next != NULL) {
					next->next->prev = next;
				}
			}

			/* Initialize the nfree and first counters for this block */
			block = BLOCK(pool, result);
			info[block].busy.type = log;
			info[block].busy.info.frag.nfree = i - 1;
			info[block].busy.info.frag.first = i - 1;

			pool->chunks_free += (BLKSZ >> log) - 1;
			pool->bytes_free += BLKSZ - fragsz;
			pool->bytes_used -= BLKSZ - fragsz;
		}
	} else {
		/* 2 need one or more blocks */

		/*
		 * Large allocation to receive one or more blocks.
		 * Use dual RB tree for O(log n) search instead of O(n) linear search.
		 * RB tree is required - no fallback to linear search.
		 */
		blocks = BLOCKIFY(pool, size);
		blocksz = blocks << POOL_BLKLOG;

		/* Use dual RB tree search (O(log n)) - this is the primary allocation method */
		/* Dual RB tree is always initialized in pool_init */

		/* Search size tree for suitable block (best-fit) */
#ifdef CONFIG_MEM_RBTREE_FIRST_FIT
		block = drrb_find_first_fit_size(pool, blocks);
#else
		block = drrb_find_best_fit_size(pool, blocks);
#endif

		/* If no suitable block found, get more from system */
		/* Note: If block > 0, it was found via RB tree and already verified info[block].free.size >= blocks */
		if (block == 0) {
			/*
			 * Need to get more from the system.  Check to see if
			 * the new core will be contiguous with the final free
			 * block (largest index free block); if so we don't need to get as much
			 */
			/* Find the free block with maximum index using index tree */
			block = drrb_max_index_tree(pool);
			/* block == 0 means no free blocks, block > 0 means valid block index */
			if (block > 0) {
				lastblocks = info[block].free.size;
				if ((pool->info_limit != 0) &&
				    (block + lastblocks == pool->info_limit) &&
				    (__sbrk(pool, 0) == ADDRESS(pool, block + lastblocks)) &&
				    (morecore(pool, (blocks - lastblocks) << POOL_BLKLOG) != NULL)) {
					/*
					 * The maximum index block is at the end and can be extended.
					 * Remove it from DRRB tree BEFORE morecore, because morecore may
					 * call __free(oldinfo) which can modify the tree.
					 */
					info = pool->info;
					block = drrb_max_index_tree(pool);
					drrb_remove(pool, block);
					info[block].free.size += (blocks - lastblocks);
					drrb_insert(pool, block);
					pool->bytes_free += (blocks - lastblocks) << POOL_BLKLOG;
				} else {
					block = 0; /* Cannot extend - force normal morecore allocation */
				}
			} else {
				block = 0; /* Force morecore */
			}

			/* After extension attempt, check if we have a suitable block */
			/* If extension succeeded, block > 0 and info[block].free.size >= blocks (guaranteed by line 1026) */
			/* If extension failed, block == 0 */
			if (block == 0) {
				result = morecore(pool, blocksz);
				if (NULL == result) {
					return NULL;
				}

				info = pool->info;
				block = BLOCK(pool, result);
#ifdef CONFIG_MEM_DEBUG_MONITOR
				info[block].busy.status = 1;
#endif
				info[block].busy.type = 0;
				info[block].busy.info.size = blocks;
				++pool->chunks_used;
				pool->bytes_used += blocksz;

#ifdef CONFIG_MEM_DEBUG_MONITOR
				while (--blocks > 0) {
					info[block + blocks].busy.status = 1;
					info[block + blocks].busy.info.size = -blocks;
					info[block + blocks].busy.type = 0;
				}
#endif

				return result;
			}
		}

		/*
		 * At this point we have found a suitable free list entry.
		 * Figure out how to remove what we need from the list
		 */
		result = ADDRESS(pool, block);
		if (info[block].free.size > blocks) {
			/*
			 * The block we found has a bit left over,
			 * so relink the tail end back into the free list
			 */
			size_t old_size = info[block].free.size;
			info[block + blocks].free.size = old_size - blocks;

			/* Update dual RB tree: remove old entry, add new smaller entry */
			drrb_remove(pool, block);

			/* new_block = block + blocks, and info[new_block] was already accessed */
			/* If block is valid and info[block].free.size > blocks, new_block should be valid */
			size_t new_block = block + blocks;
			drrb_insert(pool, new_block);
		} else {
			/*
			 * The block exactly matches our requirements,
			 * so just remove it from the list
			 */
			--pool->chunks_free;

			/* Remove from dual RB tree */
			drrb_remove(pool, block);
		}
#ifdef CONFIG_MEM_DEBUG_MONITOR
		info[block].busy.status = 1;
#endif
		info[block].busy.type = 0;
		info[block].busy.info.size = blocks;
		++pool->chunks_used;
		pool->bytes_used += blocksz;
		pool->bytes_free -= blocksz;

		/*
		 * Mark all the blocks of the object just allocated except for the
		 * first with a negative number so you can find the first block by
		 * adding that adjustment
		 */
#ifdef CONFIG_MEM_DEBUG_MONITOR
		while (--blocks > 0) {
			info[block + blocks].busy.status = 1;
			info[block + blocks].busy.type = 0;
			info[block + blocks].busy.info.size = -blocks;
		}
#endif
	}

	return result;
}
#else
static void *__malloc(struct bsd_pool_head *pool, size_t size)
{
	void *result = NULL;
	size_t block = 0;
	size_t blocks = 0;
	size_t blocksz = 0;
	size_t lastblocks = 0;
	size_t start = 0;
	register size_t i = 0;
	struct list *next = NULL;
	heap_info *info = pool->info;

	/*
	 * ANSI C allows `malloc (0)' to either return NULL, or to return a
	 * valid address you can realloc and free (though not dereference).
	 * It turns out that some extant code (sunrpc, at least Ultrix's version)
	 * expects `malloc (0)' to return non-NULL and breaks otherwise. Be compatible
	 */
	if (UINT_MAX == size) {
		return result;
	}

	/* round up */
	size = MAX(size, sizeof(struct list));

	/* Determine the allocation policy based on the request size */

	/* 2 need fragment of a block */
	if (size <= (BLKSZ >> 1)) {
		/*
		 * Small allocation to receive a fragment of a block.
		 * Determine the logarithm to base two of the fragment size
		 * Optimized: use fast_log2 instead of loop division
		 */
		size_t log = fast_log2(size);
		size_t fragsz = 1 << log;

		/* Look in the fragment lists for a free fragment of the desired size */
		next = pool->frag[log].next;
		if (next != NULL) {
			/*
			 * There are free fragments of this size.
			 * Pop a fragment out of the fragment list and return it.
			 * Update the block's nfree and first counters
			 */
			result = (void *)next;
			next->prev->next = next->next;
			if (next->next != NULL) {
				next->next->prev = next->prev;
			}
			block = BLOCK(pool, result);
			if (--info[block].busy.info.frag.nfree != 0) {
				info[block].busy.info.frag.first = (((size_t)next->next) & (BLKSZ - 1)) >> log;
			} else {
				info[block].busy.info.frag.first = -1;
			}

			/* Update the statistics.  */
			++pool->chunks_used;
			pool->bytes_used += fragsz;
			--pool->chunks_free;
			pool->bytes_free -= fragsz;
		} else {
			/*
			 * No free fragments of the desired size, so get a new block
			 * and break it into fragments, returning the first
			 */

			/* 3 only once recursive self-call */
			result = (void *)__malloc(pool, BLKSZ);
			if (NULL == result) {
				return NULL;
			}

			/* Link all fragments but the first into the free list */
			for (i = 1; i < (size_t)(BLKSZ >> log); ++i) {
				next = (struct list *)((char *)result + (i << log));
				next->next = pool->frag[log].next;
				next->prev = &pool->frag[log];
				next->prev->next = next;
				if (next->next != NULL) {
					next->next->prev = next;
				}
			}

			/* Initialize the nfree and first counters for this block */
			block = BLOCK(pool, result);
			info[block].busy.type = log;
			info[block].busy.info.frag.nfree = i - 1;
			info[block].busy.info.frag.first = i - 1;

			pool->chunks_free += (BLKSZ >> log) - 1;
			pool->bytes_free += BLKSZ - fragsz;
			pool->bytes_used -= BLKSZ - fragsz;
		}
	} else {
		/* 2 need one or more blocks */

		/*
		 * Large allocation to receive one or more blocks.
		 * Search the free list in a circle starting at the last place visited.
		 * If we loop completely around without finding a large enough
		 * space we will have to get more memory from the system
		 */
		blocks = BLOCKIFY(pool, size);
		blocksz = blocks << POOL_BLKLOG;
		start = pool->info_index;
		block = pool->info_index;
		while (info[block].free.size < blocks) {
			block = info[block].free.next;
			if (block == start) {
				/*
				 * Need to get more from the system.  Check to see if
				 * the new core will be contiguous with the final free
				 * block; if so we don't need to get as much
				 */
				block = info[0].free.prev;
				lastblocks = info[block].free.size;
				if ((pool->info_limit != 0) &&
				    (block + lastblocks == pool->info_limit) &&
				    (__sbrk(pool, 0) == ADDRESS(pool, block + lastblocks)) &&
				    (morecore(pool, (blocks - lastblocks) << POOL_BLKLOG) != NULL)) {
					/*
					 * Which block we are extending (the `final free
					 * block' referred to above) might have changed, if
					 * it got combined with a freed info table
					 */
					info = pool->info;
					block = info[0].free.prev;
					info[block].free.size += (blocks - lastblocks);
					pool->bytes_free += (blocks - lastblocks) << POOL_BLKLOG;
					continue;
				}

				result = morecore(pool, blocksz);
				if (NULL == result) {
					return NULL;
				}

				info = pool->info;
				block = BLOCK(pool, result);
#ifdef CONFIG_MEM_DEBUG_MONITOR
				info[block].busy.status = 1;
#endif
				info[block].busy.type = 0;
				info[block].busy.info.size = blocks;
				++pool->chunks_used;
				pool->bytes_used += blocksz;

#ifdef CONFIG_MEM_DEBUG_MONITOR
				while (--blocks > 0) {
					info[block + blocks].busy.status = 1;
					info[block + blocks].busy.type = 0;
					info[block + blocks].busy.info.size = -blocks;
				}
#endif

				return result;
			}
		}

		/*
		 * At this point we have found a suitable free list entry.
		 * Figure out how to remove what we need from the list
		 */
		result = ADDRESS(pool, block);
		if (info[block].free.size > blocks) {
			/*
			 * The block we found has a bit left over,
			 * so relink the tail end back into the free list
			 */
			info[block + blocks].free.size = info[block].free.size - blocks;
			info[block + blocks].free.next = info[block].free.next;
			info[block + blocks].free.prev = info[block].free.prev;

			pool->info_index = block + blocks;
			info[info[block].free.next].free.prev = pool->info_index;
			info[info[block].free.prev].free.next = info[info[block].free.next].free.prev;
		} else {
			/*
			 * The block exactly matches our requirements,
			 * so just remove it from the list
			 */
			info[info[block].free.next].free.prev = info[block].free.prev;
			pool->info_index = info[block].free.next;
			info[info[block].free.prev].free.next = pool->info_index;
			--pool->chunks_free;
		}

#ifdef CONFIG_MEM_DEBUG_MONITOR
		info[block].busy.status = 1;
#endif
		info[block].busy.type = 0;
		info[block].busy.info.size = blocks;
		++pool->chunks_used;
		pool->bytes_used += blocksz;
		pool->bytes_free -= blocksz;

		/*
		 * Mark all the blocks of the object just allocated except for the
		 * first with a negative number so you can find the first block by
		 * adding that adjustment
		 */
#ifdef CONFIG_MEM_DEBUG_MONITOR
		while (--blocks > 0) {
			info[block + blocks].busy.status = 1;
			info[block + blocks].busy.type = 0;
			info[block + blocks].busy.info.size = -blocks;
		}
#endif
	}

	return result;
}
#endif

#ifdef CONFIG_MEM_DEBUG_MONITOR
static void fill_magic(void *start, void *end)
{
	while (start < end) {
		*(char *)start = (char)0xa5;
		start++;
	}
}

static int check_magic(void *start, void *end)
{
	while (start < end) {
		if (*(char *)start != (char)0xa5) {
			printf("(check magic %p: 0xa5 -> 0x%02x)\n", start, *(unsigned char *)start);
			return -1;
		}
		start++;
	}

	return 0;
}
#endif

void *malloc(size_t size)
{
	void *ptr;
	struct bsd_pool_head *pool = gMM[MMZ_ID_SYSMEM];

#ifdef CONFIG_MEM_DEBUG_MONITOR
	size += sizeof(struct node_info);
#endif
	taskENTER_CRITICAL();
	ptr = __malloc(pool, size);
	taskEXIT_CRITICAL();

	if (!ptr)
		return NULL;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	struct node_info *n;
	TaskStatus_t tstatus;

	if (size <= (BLKSZ >> 1)) {
		size_t log = fast_log2(size);
		n = (struct node_info *)(ptr + (1 << log) - sizeof(struct node_info));
	} else {
		n = (struct node_info *)(ptr + ALIGN(size, BLKSZ) - sizeof(struct node_info));
	}

	memset(n, 0, sizeof(struct node_info));

	if (xTaskGetCurrentTaskHandle())
		vTaskGetInfo(NULL, &tstatus, pdFALSE, eRunning);
	else
		tstatus.xTaskNumber = 0;
	n->size = size - sizeof(struct node_info);
	fill_magic(ptr + n->size, (void *)n);
	n->status = 0;
	n->magic = NODE_MAGIC;
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	n->taskid = tstatus.xTaskNumber;
#endif
	stacktrace_get_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT, CONFIG_MEM_DEBUG_LR_OMIT_CNT);
	if (gLeakDetect) {
		n->status |= LEAK_DETECTING;
	}
#endif
	return ptr;
}

#ifdef CONFIG_MEM_RBTREE_ENABLE
static void __free(struct bsd_pool_head *pool, void *ptr)
{
	int type = 0;
	size_t block = 0;
	size_t blocks = 0;
	register size_t i = 0;
	struct list *prev = NULL;
	struct list *next = NULL;
	heap_info *info = pool->info;

	block = BLOCK(pool, ptr);
	type = info[block].busy.type;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	if (ptr < pool->base || ptr > pool->ptr) {
		printf("Error trye to free memory out of pool!\n");
		assert(0);
		return;
	}

	if (ptr >= (void *)pool->info && ptr < pool->info_end) {
		printf("Error trye to free memory inside pool info!\n");
		assert(0);
		return;
	}

	if (info[block].busy.status != 1) {
		printf("Error try to free freed memory!\n");
		assert(0);
		return;
	}

	if (type == 0) {
		if (ptr != ADDRESS(pool, block)) {
			printf("Error free block memory, the pointer not aligned!\n");
			assert(0);
			return;
		}

		if ((int)info[block].busy.info.size < 0) {
			printf("Error free block memory, the pointer is not the start of a cluster of blocks!\n");
			assert(0);
			return;
		}
	}

	if (type != 0) {
		if (!IS_ALIGNED((size_t)ptr, (1 << type))) {
			printf("Error free fragment memory, the pointer not aligned!\n");
			assert(0);
			return;
		}

		next = (struct list *)(ADDRESS(pool, block) + (info[block].busy.info.frag.first << type));
		for (i = 0; i < info[block].busy.info.frag.nfree; i++) {
			if (ptr == (void *)next) {
				printf("Error free fragment memory, try to free freed memory!\n");
				assert(0);
				return;
			}
			if (next == NULL || (unsigned int)next < 0x80000000) {
				printf("The freed fragment is modified!\n");
				printf("Block idx: %ld\n", block);
				printf("Block address: 0x%08x\n", (unsigned int)ADDRESS(pool, block));
				printf("First free fragment address: 0x%08x\n",
				       (unsigned int)(ADDRESS(pool, block) +
						      (info[block].busy.info.frag .first << type)));
				printf("Number of free fragments: %ld\n", info[block].busy.info.frag.nfree);
				assert(0);
			}
			next = next->next;
		}
	}
#endif

	switch (type) {
	case 0:
		/* Get as many statistics as early as we can */
		--pool->chunks_used;
		pool->bytes_used -= info[block].busy.info.size << POOL_BLKLOG;
		pool->bytes_free += info[block].busy.info.size << POOL_BLKLOG;

		/*
		 * Mark all the blocks of the object as status free
		 */
#ifdef CONFIG_MEM_DEBUG_MONITOR
		info[block].busy.status = 0;
		blocks = info[block].busy.info.size;
		while (--blocks > 0) {
			info[block + blocks].busy.status = 0;
		}
#endif
		/*
		 * Find the free cluster previous to this one using index tree (O(log n)).
		 * This replaces the O(n) linear search.
		 */
		i = drrb_find_prev_index(pool, block);

		/* Determine how to link this block into the free list */
		if (block == i + info[i].free.size) {
			/* Coalesce this block with its predecessor */
			size_t old_pred_size = info[i].free.size;
			size_t new_size = old_pred_size + info[block].busy.info.size;

			drrb_remove(pool, i);

			info[i].free.size = new_size;
			info[block].free.size = 0;
			block = i;

			drrb_insert(pool, block);
		} else {
			/* Really link this block back into the free list */
			info[block].free.size = info[block].busy.info.size;
			++pool->chunks_free;

			/* Add new free block to dual RB tree */
			drrb_insert(pool, block);
		}

		i = drrb_find_next_index(pool, block);

		/*
		 * Now that the block is linked in, see if we can coalesce it
		 * with its successor (by deleting its successor from the list
		 * and adding in its size)
		 */
		if (block + info[block].free.size == i) {
			size_t succ_size = info[i].free.size;
			size_t new_size = info[block].free.size + succ_size;

			/* Update dual RB tree: remove both blocks, add merged block */
			drrb_remove(pool, block);
			drrb_remove(pool, i);

			info[block].free.size = new_size;
			--pool->chunks_free;

			drrb_insert(pool, block);
		}

		/* Now see if we can return stuff to the system */
		blocks = info[block].free.size;
		if ((blocks >= FINAL_FREE_BLOCKS) &&
		    (block + blocks == pool->info_limit) &&
		    (__sbrk(pool, 0) == ADDRESS(pool, block + blocks))) {
			register size_t bytes = blocks << POOL_BLKLOG;

			/* Remove from dual RB tree before returning to system */
			drrb_remove(pool, block);

			pool->info_limit -= blocks;
			__sbrk(pool, -bytes);
			--pool->chunks_free;
			pool->bytes_free -= bytes;
		}

		break;

	default:
		/* Do some of the statistics */
		--pool->chunks_used;
		pool->bytes_used -= 1 << type;
		++pool->chunks_free;
		pool->bytes_free += 1 << type;

		/* Get the address of the first free fragment in this block */
		prev = (struct list *)(ADDRESS(pool, block) + (info[block].busy.info.frag.first << type));

		if (info[block].busy.info.frag.nfree == (size_t)((BLKSZ >> type) - 1)) {
			/*
			 * If all fragments of this block are free, remove them
			 * from the fragment list and free the whole block
			 */
			next = prev;
			for (i = 1; i < (size_t)(BLKSZ >> type); ++i) {
				next = next->next;
			}

			prev->prev->next = next;
			if (next != NULL) {
				next->prev = prev->prev;
			}
			info[block].busy.type = 0;
			info[block].busy.info.size = 1;

			/* Keep the statistics accurate */
			++pool->chunks_used;
			pool->bytes_used += BLKSZ;
			pool->chunks_free -= BLKSZ >> type;
			pool->bytes_free -= BLKSZ;

			__free(pool, ADDRESS(pool, block));

		} else if (info[block].busy.info.frag.nfree != 0) {
			/*
			 * If some fragments of this block are free, link this
			 * fragment into the fragment list after the first free
			 * fragment of this block
			 */
			next = (struct list *)ptr;
			next->next = prev->next;
			next->prev = prev;
			prev->next = next;
			if (next->next != NULL) {
				next->next->prev = next;
			}

			++info[block].busy.info.frag.nfree;

		} else {
			/*
			 * No fragments of this block are free, so link this
			 * fragment into the fragment list and announce that
			 * it is the first free fragment of this block
			 */
			prev = (struct list *)ptr;
			info[block].busy.info.frag.nfree = 1;
			info[block].busy.info.frag.first = (((size_t)ptr) & (BLKSZ - 1)) >> type;

			prev->next = pool->frag[type].next;
			prev->prev = &pool->frag[type];
			prev->prev->next = prev;
			if (prev->next != NULL) {
				prev->next->prev = prev;
			}
		}
		break;
	}
}
#else
static void __free(struct bsd_pool_head *pool, void *ptr)
{
	int type = 0;
	size_t block = 0;
	size_t blocks = 0;
	register size_t i = 0;
	struct list *prev = NULL;
	struct list *next = NULL;
	heap_info *info = pool->info;

	block = BLOCK(pool, ptr);
	type = info[block].busy.type;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	if (ptr < pool->base || ptr > pool->ptr) {
		printf("Error trye to free memory out of pool!\n");
		assert(0);
		return;
	}

	if (ptr >= (void *)pool->info && ptr < pool->info_end) {
		printf("Error trye to free memory inside pool info!\n");
		assert(0);
		return;
	}

	if (info[block].busy.status != 1) {
		printf("Error try to free freed memory!\n");
		assert(0);
		return;
	}

	if (type == 0) {
		if (ptr != ADDRESS(pool, block)) {
			printf("Error free block memory, the pointer not aligned!\n");
			assert(0);
			return;
		}

		if ((int)info[block].busy.info.size < 0) {
			printf("Error free block memory, the pointer is not the start of a cluster of blocks!\n");
			assert(0);
			return;
		}
	}

	if (type != 0) {
		if (!IS_ALIGNED((size_t)ptr, (1 << type))) {
			printf("Error free fragment memory, the pointer not aligned!\n");
			assert(0);
			return;
		}

		next = (struct list *)(ADDRESS(pool, block) + (info[block].busy.info.frag.first << type));
		for (i = 0; i < info[block].busy.info.frag.nfree; i++) {
			if (ptr == (void *)next) {
				printf("Error free fragment memory, try to free freed memory!\n");
				assert(0);
				return;
			}
			if (next == NULL || (unsigned int)next < 0x80000000) {
				printf("The freed fragment is modified!\n");
				printf("Block idx: %ld\n", block);
				printf("Block address: 0x%08x\n", (unsigned int)ADDRESS(pool, block));
				printf("First free fragment address: 0x%08x\n",
				       (unsigned int)(ADDRESS(pool, block) +
						      (info[block].busy.info.frag .first << type)));
				printf("Number of free fragments: %ld\n", info[block].busy.info.frag.nfree);
				assert(0);
			}
			next = next->next;
		}
	}
#endif

	switch (type) {
	case 0:
		/* Get as many statistics as early as we can */
		--pool->chunks_used;
		pool->bytes_used -= info[block].busy.info.size << POOL_BLKLOG;
		pool->bytes_free += info[block].busy.info.size << POOL_BLKLOG;

		/*
		 * Mark all the blocks of the object as status free
		 */
#ifdef CONFIG_MEM_DEBUG_MONITOR
		info[block].busy.status = 0;
		blocks = info[block].busy.info.size;
		while (--blocks > 0) {
			info[block + blocks].busy.status = 0;
		}
#endif
		/*
		 * Find the free cluster previous to this one in the free list.
		 * Start searching at the last block referenced; this may benefit
		 * programs with locality of allocation
		 */
		i = pool->info_index;
		if (i > block) {
			while (i > block) {
				i = info[i].free.prev;
			}
		} else {
			do {
				i = info[i].free.next;
			} while ((i > 0) && (i < block));

			i = info[i].free.prev;
		}

		/* Determine how to link this block into the free list */
		if (block == i + info[i].free.size) {
			/* Coalesce this block with its predecessor */
			info[i].free.size += info[block].busy.info.size;
			info[block].free.size = 0;
			block = i;
		} else {
			/* Really link this block back into the free list */
			info[block].free.size = info[block].busy.info.size;
			info[block].free.next = info[i].free.next;
			info[block].free.prev = i;
			info[i].free.next = block;
			info[info[block].free.next].free.prev = block;
			++pool->chunks_free;
		}

		/*
		 * Now that the block is linked in, see if we can coalesce it
		 * with its successor (by deleting its successor from the list
		 * and adding in its size)
		 */
		if (block + info[block].free.size == info[block].free.next) {
			info[block].free.size += info[info[block].free.next].free.size;
			info[block].free.next = info[info[block].free.next].free.next;
			info[info[block].free.next].free.prev = block;
			--pool->chunks_free;
		}

		/* Now see if we can return stuff to the system */
		blocks = info[block].free.size;
		if ((blocks >= FINAL_FREE_BLOCKS) &&
		    (block + blocks == pool->info_limit) &&
		    (__sbrk(pool, 0) == ADDRESS(pool, block + blocks))) {
			register size_t bytes = blocks << POOL_BLKLOG;

			pool->info_limit -= blocks;
			__sbrk(pool, -bytes);
			info[info[block].free.prev].free.next = info[block].free.next;
			info[info[block].free.next].free.prev = info[block].free.prev;
			block = info[block].free.prev;
			--pool->chunks_free;
			pool->bytes_free -= bytes;
		}

		/* Set the next search to begin at this block */
		pool->info_index = block;

		break;

	default:
		/* Do some of the statistics */
		--pool->chunks_used;
		pool->bytes_used -= 1 << type;
		++pool->chunks_free;
		pool->bytes_free += 1 << type;

		/* Get the address of the first free fragment in this block */
		prev = (struct list *)(ADDRESS(pool, block) + (info[block].busy.info.frag.first << type));

		if (info[block].busy.info.frag.nfree == (size_t)((BLKSZ >> type) - 1)) {
			/*
			 * If all fragments of this block are free, remove them
			 * from the fragment list and free the whole block
			 */
			next = prev;
			for (i = 1; i < (size_t)(BLKSZ >> type); ++i) {
				next = next->next;
			}

			prev->prev->next = next;
			if (next != NULL) {
				next->prev = prev->prev;
			}
			info[block].busy.type = 0;
			info[block].busy.info.size = 1;

			/* Keep the statistics accurate */
			++pool->chunks_used;
			pool->bytes_used += BLKSZ;
			pool->chunks_free -= BLKSZ >> type;
			pool->bytes_free -= BLKSZ;

			__free(pool, ADDRESS(pool, block));

		} else if (info[block].busy.info.frag.nfree != 0) {
			/*
			 * If some fragments of this block are free, link this
			 * fragment into the fragment list after the first free
			 * fragment of this block
			 */
			next = (struct list *)ptr;
			next->next = prev->next;
			next->prev = prev;
			prev->next = next;
			if (next->next != NULL) {
				next->next->prev = next;
			}

			++info[block].busy.info.frag.nfree;

		} else {
			/*
			 * No fragments of this block are free, so link this
			 * fragment into the fragment list and announce that
			 * it is the first free fragment of this block
			 */
			prev = (struct list *)ptr;
			info[block].busy.info.frag.nfree = 1;
			info[block].busy.info.frag.first = (((size_t)ptr) & (BLKSZ - 1)) >> type;

			prev->next = pool->frag[type].next;
			prev->prev = &pool->frag[type];
			prev->prev->next = prev;
			if (prev->next != NULL) {
				prev->next->prev = prev;
			}
		}
		break;
	}
}
#endif

#ifdef CONFIG_MEM_RBTREE_ENABLE
static void * __realloc(struct bsd_pool_head *pool, void * ptr, size_t size)
{
	void * result = NULL;
	int type = 0;
	size_t block = 0;
	size_t blocks = 0;
	heap_info *info = pool->info;

	block = BLOCK(pool, ptr);
	type = pool->info[block].busy.type;

	switch (type) {
	case 0:
		/* Maybe reallocate a large block to a small fragment */
		if (size <= (BLKSZ >> 1)) {
			result = (void *)__malloc(pool, size);
			if (result != NULL) {
				memcpy(result, ptr, size);
				__free(pool, ptr);
				return result;
			}
		}

		/*
		 * The new size is a large allocation as well;
		 * see if we can hold it in place
		 */
		blocks = BLOCKIFY(pool, size);
		if (blocks < info[block].busy.info.size) {
			/*
			 * The new size is smaller; return
			 *  excess memory to the free list
			 */
			info[block + blocks].busy.type = 0;
			info[block + blocks].busy.info.size = info[block].busy.info.size - blocks;
			info[block].busy.info.size = blocks;
			/*
			 * We have just created a new chunk by splitting a chunk in two.
			 *  Now we will free this chunk; increment the statistics counter
			 *  so it doesn't become wrong when __free decrements it
			 */
			++pool->chunks_used;
			__free(pool, ADDRESS(pool, block + blocks));
			result = ptr;
		} else if (blocks == info[block].busy.info.size) {
			/* No size change necessary */
			result = ptr;
		} else {
			/*
			 * Won't fit, so allocate a new region that will.
			 * Free the old region first in case there is sufficient
			 * adjacent free space to grow without moving
			 */
			avl_index_t curr_size = info[block].busy.info.size;
			avl_index_t i = drrb_find_next_index(pool, block);
			avl_index_t succ_size = info[i].free.size;
			if (((block + curr_size) == i) && ((curr_size + succ_size) >= blocks)) {
				avl_index_t need = blocks - curr_size;
				if (curr_size + succ_size > blocks) {
					avl_index_t remain = succ_size - need;
					avl_index_t new_block = i + need;
					info[new_block].free.size = remain;
					drrb_remove(pool, i);
					drrb_insert(pool, new_block);
				} else if (curr_size + succ_size == blocks) {
					drrb_remove(pool, i);
					++pool->chunks_used;
				}
				info[block].busy.info.size = blocks;
				pool->bytes_used += need << POOL_BLKLOG;
				pool->bytes_free -= need << POOL_BLKLOG;
#ifdef CONFIG_MEM_DEBUG_MONITOR
				while (--need > 0) {
					info[i + need].busy.status = 1;
					info[i + need].busy.type = 0;
					info[i + need].busy.info.size = -(need + curr_size);
				}
#endif
				result = ptr;
			} else {
				result = (void *)__malloc(pool, size);
				if (NULL == result)
					return NULL;
				__free(pool, ptr);
			}

			if (ptr != result) {
				memmove(result, ptr, blocks << POOL_BLKLOG);
			}
		}
		break;

	default:
		/*
		 * Old size is a fragment; type is logarithm
		 * to base two of the fragment size
		 */
		if ((size > (size_t)(1 << (type - 1))) &&
		    (size <= (size_t)(1 << type))) {
			/* The new size is the same kind of fragment */
			result = ptr;
		} else {
			/*
			 * The new size is different; allocate a new space,
			 * and copy the lesser of the new size and the old
			 */
			result = (void *)__malloc(pool, size);
			if (NULL == result) {
				return NULL;
			}

			memcpy(result, ptr, MIN(size, (size_t)1 << type));
			__free(pool, ptr);
			return result;
		}
		break;
	}

	return result;
}
#else
/*
 * Resize the given region to the new size, returning a pointer
 * to the (possibly moved) region.  This is optimized for speed;
 * some benchmarks seem to indicate that greater compactness is
 * achieved by unconditionally allocating and copying to a
 * new region.  This module has incestuous knowledge of the
 * internals of both free and malloc
 */
static void * __realloc(struct bsd_pool_head *pool, void * ptr, size_t size)
{
	void * result = NULL;
	int type = 0;
	size_t block = 0;
	size_t blocks = 0;
	size_t oldlimit = 0;
	void * previous = NULL;
	heap_info *info = pool->info;

	block = BLOCK(pool, ptr);
	type = pool->info[block].busy.type;

	switch (type) {
	case 0:
		/* Maybe reallocate a large block to a small fragment */
		if (size <= (BLKSZ >> 1)) {
			result = (void *)__malloc(pool, size);
			if (result != NULL) {
				memcpy(result, ptr, size);
				__free(pool, ptr);
				return result;
			}
		}

		/*
		 * The new size is a large allocation as well;
		 * see if we can hold it in place
		 */
		blocks = BLOCKIFY(pool, size);
		if (blocks < info[block].busy.info.size) {
			/*
			 * The new size is smaller; return
			 *  excess memory to the free list
			 */
			info[block + blocks].busy.type = 0;
			info[block + blocks].busy.info.size = info[block].busy.info.size - blocks;
			info[block].busy.info.size = blocks;
			/*
			 * We have just created a new chunk by splitting a chunk in two.
			 *  Now we will free this chunk; increment the statistics counter
			 *  so it doesn't become wrong when __free decrements it
			 */
			++pool->chunks_used;
			__free(pool, ADDRESS(pool, block + blocks));
			result = ptr;
		} else if (blocks == info[block].busy.info.size) {
			/* No size change necessary */
			result = ptr;
		} else {
			/*
			 * Won't fit, so allocate a new region that will.
			 * Free the old region first in case there is sufficient
			 * adjacent free space to grow without moving
			 */
			blocks = info[block].busy.info.size;

			/* Prevent free from actually returning memory to the system */
			oldlimit = pool->info_limit;
			pool->info_limit = 0;
			__free(pool, ptr);
			pool->info_limit = oldlimit;
			result = (void *)__malloc(pool, size);
			if (NULL == result) {
				/*
				 * Now we're really in trouble.  We have to unfree
				 * the thing we just freed.  Unfortunately it might
				 * have been coalesced with its neighbors
				 */
				if (pool->info_index == block) {
					__malloc(pool, blocks << POOL_BLKLOG);
				} else {
					previous = __malloc(pool, (block - pool->info_index) << POOL_BLKLOG);
					__malloc(pool, blocks << POOL_BLKLOG);
					__free(pool, previous);
				}

				return NULL;
			}

			if (ptr != result) {
				memmove(result, ptr, blocks << POOL_BLKLOG);
			}
		}
		break;

	default:
		/*
		 * Old size is a fragment; type is logarithm
		 * to base two of the fragment size
		 */
		if ((size > (size_t)(1 << (type - 1))) &&
		    (size <= (size_t)(1 << type))) {
			/* The new size is the same kind of fragment */
			result = ptr;
		} else {
			/*
			 * The new size is different; allocate a new space,
			 * and copy the lesser of the new size and the old
			 */
			result = (void *)__malloc(pool, size);
			if (NULL == result) {
				return NULL;
			}

			memcpy(result, ptr, MIN(size, (size_t)1 << type));
			__free(pool, ptr);
			return result;
		}
		break;
	}

	return result;
}
#endif

void *realloc(void *ptr, size_t size)
{
	struct bsd_pool_head *pool = gMM[MMZ_ID_SYSMEM];

	if (0 == size) {
		free(ptr);
		return malloc(0);
	} else if (NULL == ptr) {
		return malloc(size);
	}

#ifdef CONFIG_MEM_DEBUG_MONITOR
	size += sizeof(struct node_info);
#endif

	taskENTER_CRITICAL();
	ptr = __realloc(pool, ptr, size);
	taskEXIT_CRITICAL();

	if (!ptr)
		return NULL;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	struct node_info *n;
	TaskStatus_t tstatus;
	if (size <= (BLKSZ >> 1)) {
		size_t log = fast_log2(size);
		n = (struct node_info *)(ptr + (1 << log) - sizeof(struct node_info));
	} else {
		n = (struct node_info *)(ptr + ALIGN(size, BLKSZ) - sizeof(struct node_info));
	}

	memset(n, 0, sizeof(struct node_info));

	if (xTaskGetCurrentTaskHandle())
		vTaskGetInfo(NULL, &tstatus, pdFALSE, eRunning);
	else
		tstatus.xTaskNumber = 0;
	n->size = size - sizeof(struct node_info);
	fill_magic(ptr + n->size, (void *)n);
	n->status = 0;
	n->magic = NODE_MAGIC;
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	n->taskid = tstatus.xTaskNumber;
#endif
	stacktrace_get_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT, CONFIG_MEM_DEBUG_LR_OMIT_CNT);
	if (gLeakDetect) {
		n->status |= LEAK_DETECTING;
	}
#endif

	return ptr;
}

void * calloc(size_t nelem, size_t elsize)
{
	unsigned char *ptr = NULL;

	ptr = malloc(nelem * elsize);
	if (ptr) {
		memset(ptr, 0, nelem * elsize);
	}

	return ptr;
}

void *zalloc(size_t size)
{
	void *t = malloc(size);

	if (t != NULL)
		memset(t, 0, size);

	return t;
}

void *memalign(size_t alignment, size_t size)
{
	void *p;
	size_t mask = alignment - 1;

	if (alignment <= 8)
		return malloc(size);

	if ((alignment & mask) || alignment > 4096) {
		printf("Not support non-2-based alignment!\n");
		assert(0);
		return NULL;
	}

	size = MAX(8, size);
	p = malloc(ALIGN(size, alignment));

	assert((((uint32_t)p) & mask) == 0);

	return p;
}

#ifdef CONFIG_DRV_AMPRPC_MASTER
static int __mmz_total_rpc(int id)
{
	struct mmz_blk arg = { 0 };
	int fd;

	if (id < 0) {
		return 0;
	}

	fd = open("/dev/mmz", O_RDWR);
	if (fd < 0) {
		return 0;
	}

	ioctl(fd, MMZ_TOTAL, &arg);

	close(fd);
	return arg.size;
}
#endif

static size_t __mmz_total(int id)
{
	if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
		return 0;

	return gMM[id]->size;
}

size_t mmz_total(int id)
{
#ifdef CONFIG_DRV_AMPRPC_MASTER
	int ret = __mmz_total(id);
	if (ret > 0)
		return ret;
	return __mmz_total_rpc(id);
#else
	return __mmz_total(id);
#endif
}

int mmz_name2id(const char *name)
{
	int i;
	for (i = 0; i < MMZ_NR_POOL_MMZ; i++) {
		if (gMM[i] != NULL && gMM[i]->name != NULL && !strcmp(gMM[i]->name, name))
			return i;
	}

	return -1;
}

static void *__mmz_malloc(int id, size_t size)
{
	struct bsd_pool_head *pool;
	void *ptr;

	if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
		return NULL;

	pool = gMM[id];

#ifdef CONFIG_MEM_DEBUG_MONITOR
	size += sizeof(struct node_info);
#endif

	taskENTER_CRITICAL();
	ptr = __malloc(gMM[id], size);
	taskEXIT_CRITICAL();

	if (!ptr)
		return NULL;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	struct node_info *n;
	TaskStatus_t tstatus;
	if (size <= (BLKSZ >> 1)) {
		size_t log = fast_log2(size);
		n = (struct node_info *)(ptr + (1 << log) - sizeof(struct node_info));
	} else {
		n = (struct node_info *)(ptr + ALIGN(size, BLKSZ) - sizeof(struct node_info));
	}

	memset(n, 0, sizeof(struct node_info));

	if (xTaskGetCurrentTaskHandle())
		vTaskGetInfo(NULL, &tstatus, pdFALSE, eRunning);
	else
		tstatus.xTaskNumber = 0;
	n->size = size - sizeof(struct node_info);
	fill_magic(ptr + n->size, (void *)n);
	n->status = 0;
	n->magic = NODE_MAGIC;
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	n->taskid = tstatus.xTaskNumber;
#endif
	stacktrace_get_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT, CONFIG_MEM_DEBUG_LR_OMIT_CNT);
	if (gLeakDetect) {
		n->status |= LEAK_DETECTING;
	}
#endif

	return ptr;
}

#ifdef CONFIG_DRV_AMPRPC_MASTER
static void *__mmz_malloc_rpc(int id, size_t size)
{
	struct mmz_blk arg = { 0 };
	int rc;
	void *ptr = NULL;
	int fd;

	if (id < 0) {
		return NULL;
	}

	fd = open("/dev/mmz", O_RDWR);
	if (fd < 0) {
		return NULL;
	}

	arg.id = id;
	arg.alignment = 32;
	arg.size = size;

	rc = ioctl(fd, MMZ_MEMALIGN, &arg);
	if (rc == 0) {
		ptr = (void *)arg.addr;
	}

	close(fd);
	return ptr;
}
#endif

void *mmz_malloc(int id, size_t size)
{
#ifdef CONFIG_DRV_AMPRPC_MASTER
	void *ptr = __mmz_malloc(id, size);
	if (ptr)
		return ptr;
	return __mmz_malloc_rpc(id, size);
#else
	return __mmz_malloc(id, size);
#endif
}

void *mmz_zalloc(int id, size_t size)
{
	void *t;

	//if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
	//	return NULL;

	t = mmz_malloc(id, size);

	if (t != NULL)
		memset(t, 0, size);

	return t;
}

static int __mmz_free(int id, void *ptr)
{
	if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
		return -1;

	if ((NULL == ptr) || (ptr >= gMM[id]->top)) {
		return -1;
	}

#ifdef CONFIG_MEM_DEBUG_MONITOR
	check_free(gMM[id], ptr);
#endif

	taskENTER_CRITICAL();
	__free(gMM[id], ptr);
	taskEXIT_CRITICAL();

	return 0;
}

#ifdef CONFIG_DRV_AMPRPC_MASTER
static void __mmz_free_rpc(int id, void *ptr)
{
	struct mmz_blk arg = { 0 };
	int fd;

	if (!ptr || id < 0)
		return;

	fd = open("/dev/mmz", O_RDWR);
	if (fd < 0) {
		return;
	}

	arg.id = id;
	arg.addr = (uint32_t)ptr;
	ioctl(fd, MMZ_FREE, &arg);

	close(fd);
	return;
}
#endif

void mmz_free(int id, void *ptr)
{
#ifdef CONFIG_DRV_AMPRPC_MASTER
	int ret = __mmz_free(id, ptr);
	if (ret < 0)
		__mmz_free_rpc(id, ptr);
#else
	__mmz_free(id, ptr);
#endif
}

void *mmz_calloc(int id, size_t nmemb, size_t size)
{
	void *ptr = NULL;

	//if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
	//	return NULL;

	ptr = mmz_malloc(id, nmemb * size);
	if (ptr) {
		memset(ptr, 0, nmemb * size);
	}

	return ptr;
}

void *mmz_realloc(int id, void *ptr, size_t size)
{
	if (0 == size) {
		mmz_free(id, ptr);
		return mmz_malloc(id, 0);
	} else if (NULL == ptr) {
		return mmz_malloc(id, size);
	}

#ifdef CONFIG_MEM_DEBUG_MONITOR
	size += sizeof(struct node_info);
#endif

	taskENTER_CRITICAL();
	ptr = __realloc(gMM[id], ptr, size);
	taskEXIT_CRITICAL();

	if (!ptr)
		return NULL;

#ifdef CONFIG_MEM_DEBUG_MONITOR
	struct bsd_pool_head *pool = gMM[id];
	struct node_info *n;
	TaskStatus_t tstatus;
	(void)pool;
	if (size <= (BLKSZ >> 1)) {
		size_t log = fast_log2(size);
		n = (struct node_info *)(ptr + (1 << log) - sizeof(struct node_info));
	} else {
		n = (struct node_info *)(ptr + ALIGN(size, BLKSZ) - sizeof(struct node_info));
	}

	memset(n, 0, sizeof(struct node_info));

	if (xTaskGetCurrentTaskHandle())
		vTaskGetInfo(NULL, &tstatus, pdFALSE, eRunning);
	else
		tstatus.xTaskNumber = 0;
	n->size = size - sizeof(struct node_info);
	fill_magic(ptr + n->size, (void *)n);
	n->status = 0;
	n->magic = NODE_MAGIC;
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	n->taskid = tstatus.xTaskNumber;
#endif
	stacktrace_get_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT, CONFIG_MEM_DEBUG_LR_OMIT_CNT);
	if (gLeakDetect) {
		n->status |= LEAK_DETECTING;
	}
#endif

	return ptr;
}

void *mmz_memalign(int id, size_t alignment, size_t size)
{
	void *p;
	size_t mask = alignment - 1;

	if (alignment <= 8)
		return mmz_malloc(id, size);

	assert(alignment <= 4096 && !(alignment & mask));

	size = MAX(8, size);
	p = mmz_malloc(id, ALIGN(size, alignment));

	assert((((uint32_t)p) & mask) == 0);

	return p;
}

static struct bsd_pool_head *pool_init(void *start, size_t size, size_t blklog)
{
	struct bsd_pool_head *pool;
	size_t pool_head_sz;
	size_t blksz = (1 << BLKLOG);
	size_t hsize = size >> BLKLOG;

	pool_head_sz = sizeof(struct bsd_pool_head) + BLKLOG * sizeof(struct list);
	size -= (unsigned long)start % MEM_ALIGN_SIZE;
	start = PTR_ALIGN(start, MEM_ALIGN_SIZE);
	size = ALIGN_DOWN(size, blksz);

	pool = (struct bsd_pool_head *)start;
	memset(pool, 0, pool_head_sz);
	pool->blklog = BLKLOG;
	pool->blksz = blksz;
	pool->top = start + size;
	pool->ptr = (void *)pool + pool_head_sz;
	pool->info_size = hsize;
	hsize *= sizeof(heap_info);
	pool->info = (heap_info *)__align(pool, hsize);
	pool->info_end = (void *)pool->info + pool->info_size * sizeof(heap_info);
	pool->base = pool->info;
	pool->size = pool->top - pool->base;
	pool->bytes_used = hsize;
	pool->chunks_used = 1;
#ifdef CONFIG_MEM_RBTREE_ENABLE
	pool->free_tree_size_root = 0; /* Initialize size tree root (0 = empty) */
	pool->free_tree_index_root = 0; /* Initialize index tree root (0 = empty) */
#endif
	memset(pool->info, 0, hsize);
	init_blocks(pool, pool->info, hsize);

	/* Dual RB tree nodes are embedded in heap_info.free, no separate node pool needed */

	return pool;
}

const char * __attribute__((weak)) fdt_get_sysmem_path(void)
{
	return "/hcrtos/memory-mapping/sysmem";
}

static uint32_t get_sysmem_end(void)
{
	u32 start = 0, size = 0;
	int np = fdt_get_node_offset_by_path(fdt_get_sysmem_path());

	fdt_get_property_u_32_index(np, "reg", 0, &start);
	fdt_get_property_u_32_index(np, "reg", 1, &size);

	return MIPS_CACHED_ADDR(start + size);
}

static size_t get_sysmem_blklog(void)
{
	u32 blklog = DEFAULT_BLOCKLOG;
	int np = fdt_get_node_offset_by_path(fdt_get_sysmem_path());

	fdt_get_property_u_32_index(np, "blocklog", 0, &blklog);

	return (size_t)blklog;
}

int OsKHeapInit(void)
{
	void *start = (void *)&_ebss;
	size_t size = (void *)get_sysmem_end() - start;
	size_t blklog = get_sysmem_blklog();

	gMM[MMZ_ID_SYSMEM] = pool_init(start, size, blklog);

	return 0;
}

int OsKMmzInit(void)
{
	char name[128];
	int i, np;
	u32 start = 0, size = 0, blklog;
	const char *mmz_name = NULL;

	for (i = 0; i < MMZ_NR_POOL_MMZ; i++) {
		blklog = DEFAULT_BLOCKLOG;
		start = 0;
		size = 0;
		memset(name, 0, sizeof(name));
		snprintf(name, sizeof(name), "/hcrtos/memory-mapping/mmz%d", i);
		np = fdt_get_node_offset_by_path(name);
		if (np < 0)
			continue;
		fdt_get_property_u_32_index(np, "reg", 0, &start);
		fdt_get_property_u_32_index(np, "reg", 1, &size);
		fdt_get_property_u_32_index(np, "blocklog", 0, &blklog);
		//asm volatile ("nop;.word 0x1000ffff;nop;");
		if (size > 0) {
			gMM[i] = pool_init(MIPS_CACHED_ADDR((void *)start), size, blklog);
			if (fdt_get_property_string_index(np, "mmzname", 0, &mmz_name) == 0)
				gMM[i]->name = strdup(mmz_name);
		}
	}

	return 0;
}

int mmz_create(void *start, size_t size)
{
	int i;

	for (i = 0; i < 10; i++) {
		if (gMM[i] != NULL)
			continue;

		gMM[i] = pool_init(MIPS_CACHED_ADDR((void *)start), size,
				   DEFAULT_BLOCKLOG);

		return i;
	}

	return -1;
}

int mmz_delete(int id)
{
	if (id < 0 || id >= MMZ_NR_POOL_MMZ || gMM[id] == NULL)
		return -1;

	gMM[id] = NULL;

	return 0;
}

static void print_sizeinfo(const char *tag, size_t start, size_t end)
{
	size_t size = end - start;

	printf("%s%10ld (%8.02f KB, %6.02f MB)\n", tag, size,
	       (float)size / KB, (float)size / MB);
}

static void show_pool(struct bsd_pool_head *pool)
{
	printf        (" Range           %p  -  %p\n", pool->base, pool->top);
	print_sizeinfo(" Total available ", 0, pool->size);
	print_sizeinfo(" WaterLine       ", (size_t)pool->base, (size_t)pool->ptr);
	print_sizeinfo(" Unexploited     ", (size_t)pool->ptr, (size_t)pool->top);
	print_sizeinfo(" Used            ", 0, (size_t)pool->bytes_used);
	print_sizeinfo(" Free            ", 0, pool->bytes_free + (size_t)(pool->top - pool->ptr));
}

size_t mmz_available(int id)
{
	if (id < 0 || id > MMZ_NR_POOL_MMZ || gMM[id] == NULL)
		return 0;

	struct bsd_pool_head *pool = gMM[id];
	return pool->bytes_free + (size_t)(pool->top - pool->ptr);
}

static int mem_free(int argc, char *argv[])
{
	int i;
	size_t size;

	size = (size_t)&_ebss - (size_t)&__RAM_BASE;
	printf("system_mem_total: %lu\n", system_mem_total());
	printf("system_mem_free: %lu\n", system_mem_free());
	printf("mem_total: %lu\n\n", mem_total());
	printf        ("Code size info:\n");
	printf        (" Range           %p  -  %p\n", (void *)&__RAM_BASE, (void *)&_ebss);
	print_sizeinfo(" Code size       ", 0, size);
	print_sizeinfo("   overlay size  ", (size_t)&__RAM_BASE, (size_t)&__text_start);
	print_sizeinfo("   text size     ", (size_t)&__text_start, (size_t)&__text_end);
	print_sizeinfo("   rodata size   ", (size_t)&__rodata_start, (size_t)&__rodata_end);
	print_sizeinfo("   all-data size ", (size_t)&__rodata_end, (size_t)&__bss_end);
	print_sizeinfo("     data size   ", (size_t)&__data_start, (size_t)&__data_end);
	print_sizeinfo("     sdata size  ", (size_t)&__sdata_start, (size_t)&__sdata_end);
	print_sizeinfo("     init size   ", (size_t)&_init_start, (size_t)&_init_end);
	print_sizeinfo("     sbss size   ", (size_t)&__sbss_start, (size_t)&__sbss_end);
	print_sizeinfo("     bss size    ", (size_t)&__bss_start, (size_t)&__bss_end);

	printf("System Heap info:\n");
	show_pool(gMM[MMZ_ID_SYSMEM]);

	for (i = 0; i < MMZ_NR_POOL_MMZ; i++) {
		if (gMM[i] == NULL)
			continue;

		printf("MMZ(%d) Heap info:\n", i);
		show_pool(gMM[i]);
	}

	return 0;
}

static void out_sizeinfo(const char *tag, size_t start, size_t end, char *str)
{
	size_t size = end - start;
	sprintf(str, "%s   %5.02f MB\n", tag, (float)size / MB);
}

static void out_mem_pool(struct bsd_pool_head *pool, char *str)
{
	out_sizeinfo(" Used      ", 0, (size_t)pool->bytes_used, str);
	out_sizeinfo(" Free      ", 0, pool->bytes_free + (size_t)(pool->top - pool->ptr),str + strlen(str));
}

#define OUTPUT_LENGTH	1024
//output a string of the simple memory free status
char *mem_stats(void)
{
	int i;
	static char  *m_memstr = NULL;
	if (NULL == m_memstr) {
		m_memstr = (char*)malloc(OUTPUT_LENGTH);
	}
	memset(m_memstr, 0, OUTPUT_LENGTH);

	strcpy(m_memstr, "System Heap info:\n");
	out_mem_pool(gMM[MMZ_ID_SYSMEM], m_memstr + strlen(m_memstr));
	for (i = 0; i < MMZ_NR_POOL_MMZ; i++) {
		if (gMM[i] == NULL)
			continue;

		sprintf(m_memstr, "%sMMZ(%d) Heap info:\n", m_memstr, i);
		out_mem_pool(gMM[i], m_memstr + strlen(m_memstr));
	}

	return m_memstr;
}

size_t system_mem_total(void)
{
	return gMM[MMZ_ID_SYSMEM]->size;
}

size_t system_mem_free(void)
{
	return gMM[MMZ_ID_SYSMEM]->bytes_free + (size_t)(gMM[MMZ_ID_SYSMEM]->top - gMM[MMZ_ID_SYSMEM]->ptr);
}

size_t mem_total(void)
{
	size_t total_size = 0;
	u32 start = 0, size = 0;
	int np = -1;
	int ret = 0;

	np = fdt_get_node_offset_by_path("/hcrtos/memory-mapping/totalmem");
	if (np < 0)
		return 0;

	ret = fdt_get_property_u_32_index(np, "reg", 0, &start);
	if (ret != 0) {
		return 0;
	}

	ret = fdt_get_property_u_32_index(np, "reg", 1, &size);
	if (ret != 0) {
		return 0;
	}

	total_size = (size_t)(start + size);;

	return total_size;
}

#ifdef CONFIG_MEM_DEBUG_MONITOR
typedef int (*node_func_t)(void *ptr, struct node_info *n, void *usrdata);

static void scan_pool(struct bsd_pool_head *pool, node_func_t func, void *usrdata)
{
	size_t block;
	size_t blocks;
	void *ptr;
	heap_info *info = pool->info;
	struct node_info *n;

	if (func == NULL)
		return;

	for (block = 1; block < pool->info_limit;) {
		if (info[block].busy.status == 0) {
			block += info[block].free.size;
			continue;
		}

		if (block == BLOCK(pool, pool->info)) {
			block += info[block].busy.info.size;
			continue;
		}

		if (info[block].busy.type == 0) {
			blocks = info[block].busy.info.size;
			ptr = ADDRESS(pool, block);
			n = (struct node_info *)(ptr + blocks * BLKSZ -
						 sizeof(struct node_info));
			func(ptr, n, usrdata);

			block += blocks;
		} else {
			uint32_t bitmap[16] = { 0 };
			int type = info[block].busy.type;
			size_t nfragments = (size_t)BLKSZ >> type;
			struct list *next = NULL;
			size_t i, j;
			void *frag;

			ptr = ADDRESS(pool, block);
			next = (struct list *)(ptr + (info[block].busy.info.frag.first << type));
			for (i = 0; i < info[block].busy.info.frag.nfree; i++) {
				j = (size_t)((void *)next - ptr) >> type;
				bitmap[j / 32] |= (1 << (j % 32));
				next = next->next;
			}

			for (i = 0; i < nfragments; i++) {
				if (bitmap[i / 32] & (1 << (i %32)))
					continue;

				frag = ptr + (i << type);
				n = (struct node_info *)(frag + (1 << type) - sizeof(struct node_info));
				func(frag, n, usrdata);
			}

			block++;
		}
	}
}

static void print_ra(unsigned int *lr, int cnt)
{
	int i;

	for (i = 0; i < cnt; i++)
		printf("0x%08x ", lr[i]);

	printf("\n");
}

static int check_nodes(void *ptr, struct node_info *n, void *usrdata)
{
	if (n->magic != NODE_MAGIC || check_magic(ptr + n->size, (void *)n)) {
		printf("%p\tMemory integrity check fail\n", ptr);
		printf("%p\tMemory node_info\n", n);
		if (n->magic == NODE_MAGIC) {
			printf("%p\tBut node magic is correct, node %p\n", ptr, (void *)n);
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
			printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
			printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
			print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
		}else{
			printf("0x%x\tMemory magic number\n", n->magic);
		}

		return -1;
	}

	return 0;
}

static int print_nodes(void *ptr, struct node_info *n, void *usrdata)
{
	if (n->magic != NODE_MAGIC || check_magic(ptr + n->size, (void *)n)) {
		printf("%p\tMemory integrity check fail\n", ptr);
		if (n->magic == NODE_MAGIC) {
			printf("%p\tBut node magic is correct, node %p\n", ptr, (void *)n);
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
			printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
			printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
			print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
		}
		return -1;
	} else {
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
		if (usrdata != NULL && n->taskid != *(unsigned int *)usrdata)
			return 0;
		printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
		printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
		print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
	}

	return 0;
}

static int reset_nodes(void *ptr, struct node_info *n, void *usrdata)
{
	if (n->magic != NODE_MAGIC || check_magic(ptr + n->size, (void *)n)) {
		printf("%p\tMemory integrity check fail\n", ptr);
		if (n->magic == NODE_MAGIC) {
			printf("%p\tBut node magic is correct, node %p\n", ptr, (void *)n);
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
			printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
			printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
			print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
		}
		return -1;
	} else {
		n->status &= ~(LEAK_DETECTING);
	}

	return 0;
}

static int print_leaks(void *ptr, struct node_info *n, void *usrdata)
{
	if (n->magic != NODE_MAGIC || check_magic(ptr + n->size, (void *)n)) {
		printf("%p\tMemory integrity check fail\n", ptr);
		if (n->magic == NODE_MAGIC) {
			printf("%p\tBut node magic is correct, node %p\n", ptr, (void *)n);
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
			printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
			printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
			print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
		}
		return -1;
	} else if (n->status & LEAK_DETECTING) {
#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
		printf("%p\t%ld\t%d\tra: ", (void *)ptr, n->size, n->taskid);
#else
		printf("%p\t%ld\tra: ", (void *)ptr, n->size);
#endif
		print_ra(n->lr, CONFIG_MEM_DEBUG_LR_CNT);
		return -1;
	}

	return 0;
}

static int scan_pools(node_func_t func, void *usrdata)
{
	int i;

	taskENTER_CRITICAL();

	printf("System memory list:\n");
	scan_pool(gMM[MMZ_ID_SYSMEM], func, usrdata);
	printf("System memory list finished!\n");

	for (i = 0; i < MMZ_NR_POOL_MMZ; i++) {
		if (gMM[i] == NULL)
			continue;

		printf("MMZ(%d) memory check:\n", i);
		scan_pool(gMM[i], func, usrdata);
		printf("MMZ(%d) memory check finished!\n", i);
	}
	taskEXIT_CRITICAL();
	return 0;
}

static int mem_check(int argc, char **argv)
{
	scan_pools(check_nodes, NULL);
	return 0;
}

static int mem_list(int argc, char **argv)
{
	void *usrdata = NULL;
	unsigned int taskid = 0;

#ifdef CONFIG_MEM_DEBUG_RECORD_TASKID
	if (argc == 2) {
		long long val;
		val = strtoll(argv[1], NULL, 0);
		taskid = (unsigned int)val;
		usrdata = (void *)&taskid;
	}
#endif
	scan_pools(print_nodes, usrdata);
	return 0;
}

static int mem_leak_start(int argc, char **argv)
{
	gLeakDetect = 1;
	return 0;
}

static int mem_leak_stop(int argc, char **argv)
{
	gLeakDetect = 0;
	return 0;
}

static int mem_leak_reset(int argc, char **argv)
{
	gLeakDetect = 0;
	scan_pools(reset_nodes, NULL);
	return 0;
}

static int mem_leak_show(int argc, char **argv)
{
	gLeakDetect = 0;
	scan_pools(print_leaks, NULL);
	return 0;
}
#endif

CONSOLE_CMD(mem, NULL, NULL, CONSOLE_CMD_MODE_SELF, "memory status entry")
CONSOLE_CMD(free, "mem", mem_free, CONSOLE_CMD_MODE_SELF, "show dynamic memory status")

#ifdef CONFIG_MEM_DEBUG_MONITOR
CONSOLE_CMD(check, "mem", mem_check, CONSOLE_CMD_MODE_SELF, "check memory integrity")
CONSOLE_CMD(list, "mem", mem_list, CONSOLE_CMD_MODE_SELF, "list memory nodes")
CONSOLE_CMD(leakdetect, "mem", NULL, CONSOLE_CMD_MODE_SELF, "memory leak detect entry")
CONSOLE_CMD(reset, "leakdetect", mem_leak_reset, CONSOLE_CMD_MODE_SELF, "reset memory leak initial status")
CONSOLE_CMD(start, "leakdetect", mem_leak_start, CONSOLE_CMD_MODE_SELF, "start memory leak detect")
CONSOLE_CMD(stop, "leakdetect", mem_leak_stop, CONSOLE_CMD_MODE_SELF, "stop memory leak detect")
CONSOLE_CMD(show, "leakdetect", mem_leak_show, CONSOLE_CMD_MODE_SELF, "show leaked memory")
#endif
