#include <stdint.h>
#include <string.h>
#include <aic_core.h>
#include <aic_utils.h>
#include <aic_hal.h>
#include <aic_log.h>
#include <hal_ce.h>
#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#else
#include <unistd.h>
#endif
#include "trng.h"

#define TRNG_BLOCK 32      /* the engine hands out 32 bytes per task */
#define TRNG_MAX_CHUNK 256 /* tasks per call stay few, so the DMA memory stays small */

static volatile int g_trng_busy;

static void trng_lock(void)
{
    while (__sync_lock_test_and_set(&g_trng_busy, 1)) {
#ifdef DATASERVER_RTTHREAD
        rt_thread_mdelay(1);
#else
        usleep(1000);
#endif
    }
}

static void trng_unlock(void)
{
    __sync_lock_release(&g_trng_busy);
}

static unsigned long isqrt_ul(unsigned long v)
{
    unsigned long r = 0;

    while ((r + 1) * (r + 1) <= v)
        r++;
    return r;
}

int ds_trng_health(const unsigned char *b, size_t n)
{
    unsigned seen[8] = {0};
    unsigned distinct = 0;
    unsigned long ones = 0, bits, dev, limit;
    int run = 1;
    size_t i;

    if (b == NULL || n < 16)
        return -1;
    for (i = 0; i < n; i++) {
        unsigned v = b[i];
        int k;

        if (!(seen[v >> 5] & (1u << (v & 31)))) {
            seen[v >> 5] |= 1u << (v & 31);
            distinct++;
        }
        for (k = 0; k < 8; k++)
            ones += (v >> k) & 1u;
        if (i > 0) {
            if (b[i] == b[i - 1]) {
                if (++run >= 8)
                    return -1;
            } else {
                run = 1;
            }
        }
    }
    if (distinct < (n >= 32 ? 16u : 8u))
        return -1;
    bits = (unsigned long)n * 8;
    dev = ones > bits / 2 ? ones - bits / 2 : bits / 2 - ones;
    limit = (5 * isqrt_ul(bits) + 1) / 2; /* 5 sigma = 2.5 * sqrt(bits) */
    return dev > limit ? -1 : 0;
}

/* one run of the engine for at most TRNG_MAX_CHUNK bytes */
static int trng_chunk(unsigned char *out, size_t len)
{
    size_t blocks = (len + TRNG_BLOCK - 1) / TRNG_BLOCK;
    size_t dlen = blocks * TRNG_BLOCK;
    size_t dalloc = ALIGN_UP(dlen, CACHE_LINE_SIZE);
    size_t tlen = blocks * sizeof(struct crypto_task);
    size_t talloc = ALIGN_UP(tlen, CACHE_LINE_SIZE);
    struct crypto_task *task;
    unsigned char *buf;
    size_t i;
    int ret = -1, ok = 0;

    task = (struct crypto_task *)aicos_malloc_align(0, talloc, CACHE_LINE_SIZE);
    buf = (unsigned char *)aicos_malloc_align(0, dalloc, CACHE_LINE_SIZE);
    if (task == NULL || buf == NULL)
        goto out;
    memset(task, 0, talloc);
    memset(buf, 0, dalloc);
    for (i = 0; i < blocks; i++) {
        task[i].alg.trng.alg_tag = ALG_TRNG;
        task[i].data.in_len = 4; /* as the vendor code: 4 double words */
        task[i].data.out_addr = cpu_to_le32((u32)(uintptr_t)(buf + i * TRNG_BLOCK));
        task[i].data.out_len = cpu_to_le32(TRNG_BLOCK);
        task[i].next = (i + 1 < blocks) ? cpu_to_le32((u32)(uintptr_t)&task[i + 1]) : 0;
    }
    /* nothing of ours may be written back over the answer, and the engine must see the tasks */
    aicos_dcache_clean_range((void *)task, talloc);
    aicos_dcache_clean_range((void *)buf, dalloc);
    aicos_dcache_invalid_range((void *)buf, dalloc);

    trng_lock();
    (void)hal_crypto_init();
    hal_crypto_irq_enable(ALG_HASH_ACCELERATOR);
    (void)hal_crypto_start_hash(task);
    if (hal_crypto_poll_finish(ALG_HASH_ACCELERATOR, 300 * 1000) == 0) {
        hal_crypto_pending_clear(ALG_HASH_ACCELERATOR);
        ok = hal_crypto_get_err(ALG_HASH_ACCELERATOR) == 0;
    } else {
        hal_crypto_pending_clear(ALG_HASH_ACCELERATOR);
    }
    hal_crypto_deinit();
    trng_unlock();
    if (!ok)
        goto out;

    aicos_dma_sync();
    aicos_dcache_invalid_range((void *)buf, dalloc);
    if (ds_trng_health(buf, dlen) != 0)
        goto out;
    memcpy(out, buf, len);
    ret = 0;
out:
    if (buf != NULL) {
        volatile unsigned char *p = buf;

        for (i = 0; i < dalloc; i++)
            p[i] = 0;
        aicos_free_align(0, buf);
    }
    if (task != NULL)
        aicos_free_align(0, task);
    return ret;
}

int ds_trng_read(unsigned char *out, size_t len)
{
    size_t done = 0;

    if (out == NULL || len == 0)
        return -1;
    while (done < len) {
        size_t n = len - done > TRNG_MAX_CHUNK ? TRNG_MAX_CHUNK : len - done;

        if (trng_chunk(out + done, n) != 0) {
            memset(out, 0, len);
            return -1;
        }
        done += n;
    }
    return 0;
}
