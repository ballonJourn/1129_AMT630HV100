/* host stand-in for the parts of the SDK headers that trng.c needs */
#ifndef FAKE_AIC_COMMON_H
#define FAKE_AIC_COMMON_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint64_t u64;
typedef int64_t s64;
#define CACHE_LINE_SIZE 64
#define ALIGN_UP(x, a) (((x) + (a) - 1) & ~((size_t)(a) - 1))
#define cpu_to_le32(v) (v)
void *aicos_malloc_align(int mem, size_t size, size_t align);
void aicos_free_align(int mem, void *p);
void aicos_dcache_clean_range(void *addr, u32 size);
void aicos_dcache_invalid_range(void *addr, u32 size);
void aicos_dma_sync(void);
#endif
