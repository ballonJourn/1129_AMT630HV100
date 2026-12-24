#ifndef __MW_MD5_H__
#define __MW_MD5_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>

/**
 * @brief  计算一段数据的 MD5 摘要
 * @param  data   数据缓冲区
 * @param  len    数据长度(字节)
 * @param  digest 输出16字节摘要
 */
void mw_md5(const uint8_t *data, size_t len, uint8_t digest[16]);

#ifdef __cplusplus
}
#endif

#endif // __MW_MD5_H__
