/**
*
* @file hcn_lin_sig.h
*
* @brief LIN信号层框架 - Intel Standard位序信号提取/填充,
*        Rx信号无效值处理与物理量落地(规范3.4/5.2/6.3),
*        Tx信号初始值(规范5.2.1)
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/
#ifndef __HCN_LIN_SIG_H__
#define __HCN_LIN_SIG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "lin_module/hcn_lin.h"

#ifdef HCN_LIN_ENABLE

#include "vehicle_param/vehicle_param.h"

/**
 * @brief 表项无效哨兵:帧ID为6bit,0xFF表示占位符(矩阵提供前的空表)
 */
#define LIN_SIG_FRAME_INVALID   (0xFF)

/**
 * @brief 信号无效值连续错误置DTC阈值(规范6.3:4次)
 */
#define LIN_SIG_ERR_MAX         (4)

/**
 * @brief Rx信号描述(从发帧内提取,Intel Standard位序)
 * @note  start_bit编号:数据场byte0的bit0为0,byte内LSB优先,跨字节小端递增
 */
typedef struct {
    uint8_t  frame_id;      ///< 所属帧ID(6bit)
    uint16_t start_bit;     ///< 起始位(LSB侧)
    uint8_t  bit_len;       ///< 位宽1-32
    uint32_t invalid_raw;   ///< 无效值原始码,0表示无无效值定义
    veh_data_e veh_id;      ///< 落地vehicle_param的信号ID
    float    res;           ///< 分辨率 phys = raw*res + offset
    float    offset;        ///< 偏移
    int32_t  min;           ///< 物理值下限(钳位)
    int32_t  max;           ///< 物理值上限(钳位)
} lin_sig_desc_t;

/**
 * @brief Tx信号初始值描述(主发帧上电初始过程发送,规范5.2.1)
 */
typedef struct {
    uint8_t  frame_id;      ///< 所属主发帧ID(6bit)
    uint16_t start_bit;     ///< 起始位(同Rx编号)
    uint8_t  bit_len;       ///< 位宽
    uint32_t init_raw;      ///< 初始值原始码
} lin_tx_init_t;

/**
 * @brief 从数据场提取信号原始值(Intel Standard位序)
 * @param data 数据场(至少(start_bit+bit_len+7)/8字节)
 * @param start_bit 起始位
 * @param bit_len 位宽(1-32)
 * @return 原始值
 */
uint32_t lin_sig_get(const uint8_t *data, uint16_t start_bit, uint8_t bit_len);

/**
 * @brief 向数据场填充信号原始值(Intel Standard位序,读改写)
 * @param data 数据场缓冲
 * @param start_bit 起始位
 * @param bit_len 位宽(1-32)
 * @param val 原始值(超出位宽部分截断)
 */
void lin_sig_set(uint8_t *data, uint16_t start_bit, uint8_t bit_len, uint32_t val);

/**
 * @brief Rx帧信号落地(主节点调度任务收到从发帧后调用):
 *        提取原始值->无效值判断(规范5.2.2)->物理量转换钳位->vehicle_set_data;
 *        无效值连续4次经lin_diag_err_notify(LIN_ERR_SIGNAL)上报(规范6.3)
 * @param frame_id 帧ID
 * @param data 数据场
 * @param len 数据场长度
 */
void lin_sig_rx_process(uint8_t frame_id, const uint8_t *data, uint8_t len);

/**
 * @brief 主发帧初始值应用(lin_module_init内调用):
 *        在0xFF填充基础上按g_lin_tx_init_table覆写各信号初始值
 */
void lin_sig_tx_init(void);

#endif ///< HCN_LIN_ENABLE

#ifdef __cplusplus
}
#endif

#endif ///< __HCN_LIN_SIG_H__
