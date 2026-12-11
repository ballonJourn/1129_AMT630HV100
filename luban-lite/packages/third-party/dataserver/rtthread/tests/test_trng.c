/* ds_trng_read() against a stand-in for the crypto engine: the tasks it builds are
 * checked like the hardware would, and every kind of failure must come back as -1. */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <hal_ce.h>
#include "trng.h"

enum { OK, TIMEOUT, HWERR, ZEROS, STUCK, ALTERNATING };
static int g_mode, g_in_engine, g_reentered, g_tasks, g_bad_task, g_alive;
static int g_inited, g_deinited, g_irq_unit = -1;
static int g_urandom;

void *aicos_malloc_align(int mem, size_t size, size_t align)
{
    void *p;

    (void)mem;
    assert(align == 64);
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0); /* the tasks hold 32 bit addresses */
    if (p == MAP_FAILED)
        return NULL;
    __sync_fetch_and_add(&g_alive, 1);
    return p;
}
void aicos_free_align(int mem, void *p) { (void)mem; (void)p; __sync_fetch_and_sub(&g_alive, 1); }
void aicos_dcache_clean_range(void *a, u32 s) { (void)a; (void)s; }
void aicos_dcache_invalid_range(void *a, u32 s) { (void)a; (void)s; }
void aicos_dma_sync(void) {}

s32 hal_crypto_init(void) { g_inited++; return 0; }
s32 hal_crypto_deinit(void) { g_deinited++; return 0; }
void hal_crypto_irq_enable(u32 unit) { g_irq_unit = (int)unit; }
void hal_crypto_pending_clear(u32 unit) { (void)unit; }
u32 hal_crypto_get_err(u32 unit) { (void)unit; return g_mode == HWERR; }
s32 hal_crypto_poll_finish(u32 unit, u32 tmo) { (void)unit; (void)tmo; return g_mode == TIMEOUT ? -1 : 0; }

s32 hal_crypto_start_hash(struct crypto_task *t)
{
    int n = 0;

    if (__sync_fetch_and_add(&g_in_engine, 1) != 0)
        g_reentered = 1; /* two callers inside the engine at once */
    usleep(200);
    while (t != NULL && n < 16) {
        unsigned char *out = (unsigned char *)(uintptr_t)t->data.out_addr;
        size_t i;

        /* each task writes 32 bytes, so only the first output buffer is cache line aligned (as in the vendor code) */
        if (t->alg.trng.alg_tag != ALG_TRNG || t->data.in_len != 4 || t->data.out_len != 32 ||
            ((uintptr_t)out % 32) != 0 || (n == 0 && (((uintptr_t)out % 64) != 0 || ((uintptr_t)t % 64) != 0)))
            g_bad_task = 1;
        switch (g_mode) {
        case ZEROS: memset(out, 0, 32); break;
        case STUCK: memset(out, 0xAA, 32); break;
        case ALTERNATING: for (i = 0; i < 32; i++) out[i] = (i & 1) ? 0x0F : 0xF0; break;
        default: if (read(g_urandom, out, 32) != 32) abort(); break;
        }
        n++;
        t = t->next ? (struct crypto_task *)(uintptr_t)t->next : NULL;
    }
    g_tasks += n;
    __sync_fetch_and_sub(&g_in_engine, 1);
    return 0;
}

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); g_fail = 1; } } while (0)

static void *worker(void *arg)
{
    unsigned char b[64];
    int i, bad = 0;

    (void)arg;
    for (i = 0; i < 20; i++)
        bad |= ds_trng_read(b, sizeof(b));
    return (void *)(intptr_t)bad;
}

int main(void)
{
    static const size_t sizes[] = {1, 15, 16, 31, 32, 33, 64, 100, 255, 256, 257, 513};
    unsigned char a[600], b[600];
    size_t i;
    int k, fails;

    g_urandom = open("/dev/urandom", O_RDONLY);
    CHECK(sizeof(struct crypto_task) == 64);

    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        int before = g_tasks;

        memset(a, 0, sizeof(a));
        memset(b, 0, sizeof(b));
        CHECK(ds_trng_read(a, sizes[i]) == 0);
        CHECK(ds_trng_read(b, sizes[i]) == 0);
        CHECK(g_tasks - before >= 2 * (int)((sizes[i] + 31) / 32));
        if (sizes[i] >= 16)
            CHECK(memcmp(a, b, sizes[i]) != 0);
        CHECK(g_alive == 0);
    }
    CHECK(g_irq_unit == ALG_HASH_ACCELERATOR); /* the vendor code runs the TRNG on the hash accelerator */
    CHECK(g_inited == g_deinited && g_inited > 0);
    CHECK(!g_bad_task);

    memset(a, 0x55, sizeof(a));
    for (g_mode = TIMEOUT; g_mode <= ALTERNATING; g_mode++) {
        CHECK(ds_trng_read(a, 64) == -1);
        { int allzero = 1; for (k = 0; k < 64; k++) if (a[k]) allzero = 0; CHECK(allzero); } /* a failed read leaves no bytes behind */
        CHECK(g_alive == 0);
        CHECK(g_inited == g_deinited); /* the engine is released after a failure too */
    }
    g_mode = OK;
    CHECK(ds_trng_read(NULL, 8) == -1);
    CHECK(ds_trng_read(a, 0) == -1);

    /* health check on its own */
    memset(a, 0, 32);
    CHECK(ds_trng_health(a, 32) == -1);
    CHECK(ds_trng_health(a, 8) == -1);
    for (k = 0; k < 4000; k++) {
        if (read(g_urandom, a, 32) != 32) abort();
        if (ds_trng_health(a, 32) != 0) { fails = 1; CHECK(!fails); break; }
    }
    for (k = 0; k < 32; k++) a[k] = (unsigned char)k;           /* 0..31: every value once, but bits far from a half */
    CHECK(ds_trng_health(a, 32) == -1);
    memset(a, 0xFF, 32);
    CHECK(ds_trng_health(a, 32) == -1);
    if (read(g_urandom, a, 32) != 32) abort();
    memset(a, a[0], 8);                                          /* a run of 8 equal bytes */
    CHECK(ds_trng_health(a, 32) == -1);

    /* two threads: the engine is used by one at a time */
    {
        pthread_t t1, t2;
        void *r1, *r2;

        pthread_create(&t1, NULL, worker, NULL);
        pthread_create(&t2, NULL, worker, NULL);
        pthread_join(t1, &r1);
        pthread_join(t2, &r2);
        CHECK(r1 == NULL && r2 == NULL);
        CHECK(!g_reentered);
        CHECK(g_alive == 0);
    }
    printf(g_fail ? "FAILED\n" : "ALL OK\n");
    return g_fail;
}
