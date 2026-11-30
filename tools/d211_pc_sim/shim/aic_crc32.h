#ifndef AIC_CRC32_SHIM_H
#define AIC_CRC32_SHIM_H
#include <stdint.h>
#include <stddef.h>
uint32_t crc32(uint32_t crc, const uint8_t *buf, size_t len);
#endif
