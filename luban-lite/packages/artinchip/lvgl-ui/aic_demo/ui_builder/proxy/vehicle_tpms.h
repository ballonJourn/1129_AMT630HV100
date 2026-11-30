#ifndef VEHICLE_TPMS_H
#define VEHICLE_TPMS_H

#include <stdint.h>
#include <stdbool.h>

/* 轮位取值（vehicle_tpms_* 的 slot 参数），与中间层 tpms_pos_e 一一对应：
 *   LEFT_FRONT(0) / RIGHT_FRONT(1) / LEFT_REAR(2) / RIGHT_REAR(3)
 * 单前轮的车型，前轮统一用 VEHICLE_TPMS_LEFT_FRONT。
 *
 * 并不是每个轮位都有数据：当前中间层（bt_tpms）只支持两轮（左前、左后），
 * 其余轮位 vehicle_tpms_slot_supported() 为 false，读数据返回 -1（界面显示 "--"），
 * 配对返回 -1。中间层扩展轮位时，只需改 vehicle_tpms.c 里的轮位表。 */
#define VEHICLE_TPMS_LEFT_FRONT   (0)
#define VEHICLE_TPMS_RIGHT_FRONT  (1)
#define VEHICLE_TPMS_LEFT_REAR    (2)
#define VEHICLE_TPMS_RIGHT_REAR   (3)
#define VEHICLE_TPMS_SLOT_NUM     (4)

/* 配对状态取值（vehicle_tpms_pair_get_state）：
 *   IDLE     未配对，且当前没有进行中的配对
 *   LEARNING 学习中，等待传感器上报
 *   SUCCESS  该轮已配对
 *   TIMEOUT  本次配对超时（原有配对记录若存在则保留） */
#define VEHICLE_TPMS_PAIR_IDLE      (0)
#define VEHICLE_TPMS_PAIR_LEARNING  (1)
#define VEHICLE_TPMS_PAIR_SUCCESS   (2)
#define VEHICLE_TPMS_PAIR_TIMEOUT   (3)

/**
 * @brief  该轮位是否有数据来源（中间层是否支持）
 * @param  slot 轮位，取值见 VEHICLE_TPMS_*
 * @return true:支持  false:不支持或 slot 非法
 */
bool vehicle_tpms_slot_supported(uint8_t slot);

/**
 * @brief  支持的轮位个数（当前中间层为 2）
 */
uint8_t vehicle_tpms_wheel_count(void);

/**
 * @brief  发起某轮蓝牙胎压配对学习
 * @param  slot 轮位，取值见 VEHICLE_TPMS_*
 * @return 0:已受理 -1:轮位不支持
 * @note   配对是被动的：本函数只决定"学哪一轮"，实际学习要等传感器侧
 *         充气/放气/手持激活后其广播状态位置位。下发后用
 *         vehicle_tpms_pair_get_state() 轮询结果。
 */
int32_t vehicle_tpms_pair_start(uint8_t slot);

/**
 * @brief  提前结束配对学习
 * @return 0:已受理 -1:轮位不支持
 * @note   原有配对记录保留
 */
int32_t vehicle_tpms_pair_stop(uint8_t slot);

/**
 * @brief  清除该轮配对记录
 * @return 0:已受理 -1:轮位不支持
 */
int32_t vehicle_tpms_pair_clear(uint8_t slot);

/**
 * @brief  取配对状态
 * @return 取值见 VEHICLE_TPMS_PAIR_*；轮位不支持时返回 IDLE
 */
uint8_t vehicle_tpms_pair_get_state(uint8_t slot);

/**
 * @brief  取某轮实时胎压
 * @param  slot 轮位，取值见 VEHICLE_TPMS_*
 * @return 胎压 kPa（>=0）；-1 表示无有效数据 —— 该轮不支持、未学习，
 *         或传感器已丢失（30min 无上报）。UI 侧据此显示 "--"。
 */
int32_t vehicle_tpms_get_pressure(uint8_t slot);

/**
 * @brief  取某轮实时胎温
 * @param  slot 轮位，取值见 VEHICLE_TPMS_*
 * @return 胎温 ℃；-1 表示无有效数据（条件同 get_pressure）。UI 侧据此显示 "--"。
 */
int32_t vehicle_tpms_get_temp(uint8_t slot);

#endif
