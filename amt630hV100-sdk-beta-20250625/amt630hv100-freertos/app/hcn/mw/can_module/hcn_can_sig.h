/**
*
* @file hcn_can_sig.h
*
* @brief CAN 信号位序提取/填充,兼容三种字节序约定:
*        Intel(小端)、Motorola LSB(大端,起始位=LSB)、Motorola MSB(大端,起始位=MSB,DBC 锯齿)
*
* @ingroup PackageName
*
* @date	2026/08/21
* @author och
*
*/
#ifndef __HCN_CAN_SIG_H__
#define __HCN_CAN_SIG_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

///< CAN 信号字节序约定
typedef enum {
    CAN_BYTE_ORDER_INTEL = 0,        ///< 小端:起始位=LSB;线性编号 bit0=字节0 LSB;向高地址延伸
    CAN_BYTE_ORDER_MOTOROLA_LSB,    ///< 大端:起始位=LSB;线性编号 bit0=字节0 LSB;向低地址延伸
    CAN_BYTE_ORDER_MOTOROLA_MSB,    ///< 大端:起始位=MSB;DBC 锯齿编号 bit0=字节0 MSB;向高地址延伸
} can_byte_order_t;

///< 按 order 约定从 8 字节帧取 bit_len 位(返回值 bit0=LSB)
static inline uint32_t can_sig_get_ex(const uint8_t *buf, uint16_t start_bit,
                                      uint16_t bit_len, can_byte_order_t order) {
    uint32_t raw = 0;
    uint16_t k;
    for (k = 0; k < bit_len; k++) {
        int byte_idx;
        int hw_bit;
        if (order == CAN_BYTE_ORDER_INTEL) {
            uint32_t lin = (uint32_t)start_bit + k;
            byte_idx = (int)(lin / 8);
            hw_bit = (int)(lin % 8);
        } else if (order == CAN_BYTE_ORDER_MOTOROLA_LSB) {
            uint16_t byte0 = start_bit / 8;
            uint16_t bit0 = start_bit % 8;
            uint16_t carry = bit0 + k;
            byte_idx = (int)byte0 - (int)(carry / 8);
            hw_bit = (int)(carry % 8);
        } else { /* CAN_BYTE_ORDER_MOTOROLA_MSB */
            uint32_t dbc = (uint32_t)start_bit + (bit_len - 1 - k);
            byte_idx = (int)(dbc / 8);
            hw_bit = 7 - (int)(dbc % 8);
        }
        if (byte_idx >= 0 && byte_idx < 8) {
            raw |= (uint32_t)((buf[byte_idx] >> hw_bit) & 0x01u) << k;
        }
    }
    return raw;
}

///< 按 order 约定把 val(低 bit_len 位)填入 8 字节帧
static inline void can_sig_set_ex(uint8_t *buf, uint16_t start_bit,
                                  uint16_t bit_len, uint32_t val,
                                  can_byte_order_t order) {
    uint16_t k;
    for (k = 0; k < bit_len; k++) {
        int byte_idx;
        int hw_bit;
        if (order == CAN_BYTE_ORDER_INTEL) {
            uint32_t lin = (uint32_t)start_bit + k;
            byte_idx = (int)(lin / 8);
            hw_bit = (int)(lin % 8);
        } else if (order == CAN_BYTE_ORDER_MOTOROLA_LSB) {
            uint16_t byte0 = start_bit / 8;
            uint16_t bit0 = start_bit % 8;
            uint16_t carry = bit0 + k;
            byte_idx = (int)byte0 - (int)(carry / 8);
            hw_bit = (int)(carry % 8);
        } else { /* CAN_BYTE_ORDER_MOTOROLA_MSB */
            uint32_t dbc = (uint32_t)start_bit + (bit_len - 1 - k);
            byte_idx = (int)(dbc / 8);
            hw_bit = 7 - (int)(dbc % 8);
        }
        if (byte_idx >= 0 && byte_idx < 8) {
            if ((val >> k) & 0x01u) {
                buf[byte_idx] |= (uint8_t)(1u << hw_bit);
            } else {
                buf[byte_idx] &= (uint8_t)~(1u << hw_bit);
            }
        }
    }
}

///< 本矩阵默认约定(Motorola LSB)的便捷包装,保持既有调用形式不变
static inline uint32_t can_sig_get(const uint8_t *buf, uint16_t start_bit, uint16_t bit_len) {
    return can_sig_get_ex(buf, start_bit, bit_len, CAN_BYTE_ORDER_MOTOROLA_LSB);
}

static inline void can_sig_set(uint8_t *buf, uint16_t start_bit, uint16_t bit_len, uint32_t val) {
    can_sig_set_ex(buf, start_bit, bit_len, val, CAN_BYTE_ORDER_MOTOROLA_LSB);
}

#ifdef __cplusplus
}
#endif

#endif // __HCN_CAN_SIG_H__
