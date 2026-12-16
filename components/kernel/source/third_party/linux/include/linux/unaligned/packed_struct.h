#ifndef _LINUX_UNALIGNED_PACKED_STRUCT_H
#define _LINUX_UNALIGNED_PACKED_STRUCT_H

#include <linux/types.h>
#include <linux/compiler.h>

/* Use byte operations for unaligned access to avoid alignment exceptions
 * on architectures like MIPS that don't handle unaligned access gracefully.
 * This is safer than using __packed structs which may still cause issues
 * on some architectures.
 */
static inline u16 __get_unaligned_cpu16(const void *p)
{
	const u8 *ptr = (const u8 *)p;
	return ptr[0] | (ptr[1] << 8);
}

static inline u32 __get_unaligned_cpu32(const void *p)
{
	const u8 *ptr = (const u8 *)p;
	return ptr[0] | (ptr[1] << 8) | (ptr[2] << 16) | (ptr[3] << 24);
}

static inline u64 __get_unaligned_cpu64(const void *p)
{
	const u8 *ptr = (const u8 *)p;
	return ((u64)__get_unaligned_cpu32(ptr + 4) << 32) |
	       __get_unaligned_cpu32(ptr);
}

static inline void __put_unaligned_cpu16(u16 val, void *p)
{
	u8 *ptr = (u8 *)p;
	ptr[0] = val & 0xff;
	ptr[1] = (val >> 8) & 0xff;
}

static inline void __put_unaligned_cpu32(u32 val, void *p)
{
	u8 *ptr = (u8 *)p;
	ptr[0] = val & 0xff;
	ptr[1] = (val >> 8) & 0xff;
	ptr[2] = (val >> 16) & 0xff;
	ptr[3] = (val >> 24) & 0xff;
}

static inline void __put_unaligned_cpu64(u64 val, void *p)
{
	__put_unaligned_cpu32((u32)(val & 0xffffffff), p);
	__put_unaligned_cpu32((u32)(val >> 32), (u8 *)p + 4);
}

#endif /* _LINUX_UNALIGNED_PACKED_STRUCT_H */
