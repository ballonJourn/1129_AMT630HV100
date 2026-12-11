#ifndef DS_TRNG_H
#define DS_TRNG_H

#include <stddef.h>

/* len bytes from the chip's true random number generator (crypto engine, TRNG
 * task, the way packages/artinchip/aic-authorization/authorization/rng.c runs it).
 * Returns 0, or -1 if the engine did not answer, reported an error, or the bytes
 * fail ds_trng_health(). It never falls back to anything weaker: a caller that
 * needs unpredictable bytes (keys, TLS) must stop when this fails. */
int ds_trng_read(unsigned char *out, size_t len);

/* 0 if the bytes look random, -1 if not: all the same, a run of 8 equal bytes,
 * too few different values, or a share of 1 bits more than 5 sigma away from
 * a half. Needs at least 16 bytes. */
int ds_trng_health(const unsigned char *buf, size_t len);

#endif
