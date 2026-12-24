#include <string.h>
#include "mw_md5.h"

typedef struct {
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    uint8_t buffer[64];
} mw_md5_ctx_t;


#define F(x, y, z)  ((x & y) | (~x & z))
#define G(x, y, z)  ((x & z) | (y & ~z))
#define H(x, y, z)  (x ^ y ^ z)
#define I(x, y, z)  (y ^ (x | ~z))
#define ROL(x, s)   (((x) << (s)) | ((x) >> (32 - (s))))
#define STEP(f, a, b, c, d, x, t, s) { \
    (a) += f((b), (c), (d)) + (x) + (t); \
    (a) = ROL((a), (s)); \
    (a) += (b); \
}

static void md5_load_le(uint32_t *x, const uint8_t *block) {
    for (int i = 0, j = 0; i < 16; i++, j += 4) {
        x[i] = (uint32_t)block[j] | ((uint32_t)block[j + 1] << 8) |
               ((uint32_t)block[j + 2] << 16) | ((uint32_t)block[j + 3] << 24);
    }
}

static void md5_process(mw_md5_ctx_t *ctx, const uint8_t *block) {
    uint32_t a = ctx->a, b = ctx->b, c = ctx->c, d = ctx->d;
    uint32_t x[16];

    md5_load_le(x, block);

    STEP(F, a, b, c, d, x[0],  0xd76aa478, 7)
    STEP(F, d, a, b, c, x[1],  0xe8c7b756, 12)
    STEP(F, c, d, a, b, x[2],  0x242070db, 17)
    STEP(F, b, c, d, a, x[3],  0xc1bdceee, 22)
    STEP(F, a, b, c, d, x[4],  0xf57c0faf, 7)
    STEP(F, d, a, b, c, x[5],  0x4787c62a, 12)
    STEP(F, c, d, a, b, x[6],  0xa8304613, 17)
    STEP(F, b, c, d, a, x[7],  0xfd469501, 22)
    STEP(F, a, b, c, d, x[8],  0x698098d8, 7)
    STEP(F, d, a, b, c, x[9],  0x8b44f7af, 12)
    STEP(F, c, d, a, b, x[10], 0xffff5bb1, 17)
    STEP(F, b, c, d, a, x[11], 0x895cd7be, 22)
    STEP(F, a, b, c, d, x[12], 0x6b901122, 7)
    STEP(F, d, a, b, c, x[13], 0xfd987193, 12)
    STEP(F, c, d, a, b, x[14], 0xa679438e, 17)
    STEP(F, b, c, d, a, x[15], 0x49b40821, 22)

    STEP(G, a, b, c, d, x[1],  0xf61e2562, 5)
    STEP(G, d, a, b, c, x[6],  0xc040b340, 9)
    STEP(G, c, d, a, b, x[11], 0x265e5a51, 14)
    STEP(G, b, c, d, a, x[0],  0xe9b6c7aa, 20)
    STEP(G, a, b, c, d, x[5],  0xd62f105d, 5)
    STEP(G, d, a, b, c, x[10], 0x02441453, 9)
    STEP(G, c, d, a, b, x[15], 0xd8a1e681, 14)
    STEP(G, b, c, d, a, x[4],  0xe7d3fbc8, 20)
    STEP(G, a, b, c, d, x[9],  0x21e1cde6, 5)
    STEP(G, d, a, b, c, x[14], 0xc33707d6, 9)
    STEP(G, c, d, a, b, x[3],  0xf4d50d87, 14)
    STEP(G, b, c, d, a, x[8],  0x455a14ed, 20)
    STEP(G, a, b, c, d, x[13], 0xa9e3e905, 5)
    STEP(G, d, a, b, c, x[2],  0xfcefa3f8, 9)
    STEP(G, c, d, a, b, x[7],  0x676f02d9, 14)
    STEP(G, b, c, d, a, x[12], 0x8d2a4c8a, 20)

    STEP(H, a, b, c, d, x[5],  0xfffa3942, 4)
    STEP(H, d, a, b, c, x[8],  0x8771f681, 11)
    STEP(H, c, d, a, b, x[11], 0x6d9d6122, 16)
    STEP(H, b, c, d, a, x[14], 0xfde5380c, 23)
    STEP(H, a, b, c, d, x[1],  0xa4beea44, 4)
    STEP(H, d, a, b, c, x[4],  0x4bdecfa9, 11)
    STEP(H, c, d, a, b, x[7],  0xf6bb4b60, 16)
    STEP(H, b, c, d, a, x[10], 0xbebfbc70, 23)
    STEP(H, a, b, c, d, x[13], 0x289b7ec6, 4)
    STEP(H, d, a, b, c, x[0],  0xeaa127fa, 11)
    STEP(H, c, d, a, b, x[3],  0xd4ef3085, 16)
    STEP(H, b, c, d, a, x[6],  0x04881d05, 23)
    STEP(H, a, b, c, d, x[9],  0xd9d4d039, 4)
    STEP(H, d, a, b, c, x[12], 0xe6db99e5, 11)
    STEP(H, c, d, a, b, x[15], 0x1fa27cf8, 16)
    STEP(H, b, c, d, a, x[2],  0xc4ac5665, 23)

    STEP(I, a, b, c, d, x[0],  0xf4292244, 6)
    STEP(I, d, a, b, c, x[7],  0x432aff97, 10)
    STEP(I, c, d, a, b, x[14], 0xab9423a7, 15)
    STEP(I, b, c, d, a, x[5],  0xfc93a039, 21)
    STEP(I, a, b, c, d, x[12], 0x655b59c3, 6)
    STEP(I, d, a, b, c, x[3],  0x8f0ccc92, 10)
    STEP(I, c, d, a, b, x[10], 0xffeff47d, 15)
    STEP(I, b, c, d, a, x[1],  0x85845dd1, 21)
    STEP(I, a, b, c, d, x[8],  0x6fa87e4f, 6)
    STEP(I, d, a, b, c, x[15], 0xfe2ce6e0, 10)
    STEP(I, c, d, a, b, x[6],  0xa3014314, 15)
    STEP(I, b, c, d, a, x[13], 0x4e0811a1, 21)
    STEP(I, a, b, c, d, x[4],  0xf7537e82, 6)
    STEP(I, d, a, b, c, x[11], 0xbd3af235, 10)
    STEP(I, c, d, a, b, x[2],  0x2ad7d2bb, 15)
    STEP(I, b, c, d, a, x[9],  0xeb86d391, 21)

    ctx->a += a;
    ctx->b += b;
    ctx->c += c;
    ctx->d += d;
}

void mw_md5(const uint8_t *data, size_t len, uint8_t digest[16]) {
    mw_md5_ctx_t ctx;
    size_t total = len;
    size_t remaining = len;

    ctx.a = 0x67452301;
    ctx.b = 0xefcdab89;
    ctx.c = 0x98badcfe;
    ctx.d = 0x10325476;

    /* 1. 处理完整的 64 字节块 */
    while (remaining >= 64) {
        md5_process(&ctx, data);
        data += 64;
        remaining -= 64;
    }

    /* 2. 填充剩余数据(0x80 + 0 + 8字节位长) */
    memset(ctx.buffer, 0, sizeof(ctx.buffer));
    memcpy(ctx.buffer, data, remaining);
    ctx.buffer[remaining] = 0x80;
    if (remaining >= 56) {
        md5_process(&ctx, ctx.buffer);
        memset(ctx.buffer, 0, sizeof(ctx.buffer));
    }

    /* 3. 追加 64 位小端位长度 */
    uint64_t bits = (uint64_t)total * 8;
    for (int i = 0; i < 8; i++) {
        ctx.buffer[56 + i] = (uint8_t)(bits >> (8 * i));
    }
    md5_process(&ctx, ctx.buffer);

    /* 4. 输出小端摘要 */
    uint32_t out[4] = { ctx.a, ctx.b, ctx.c, ctx.d };
    for (int i = 0; i < 4; i++) {
        digest[i * 4 + 0] = (uint8_t)(out[i] >> 0);
        digest[i * 4 + 1] = (uint8_t)(out[i] >> 8);
        digest[i * 4 + 2] = (uint8_t)(out[i] >> 16);
        digest[i * 4 + 3] = (uint8_t)(out[i] >> 24);
    }
}
