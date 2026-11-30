#ifndef VEHICLE_STATUS_H
#define VEHICLE_STATUS_H

#include <stdint.h>
#include <stdbool.h>
#include "vehicle_tpms.h"

/* =====================================================================
 * 「车辆状态」页（设计稿 1.4）所需数据的统一接口 —— 只提供数据，不含界面。
 *
 * 约定
 *  - 每个量都带有效标志 valid：无有效数据时 valid=false，界面显示 "--"。
 *    不要用数值本身判断有效性（0 ℃、0 kPa、负温度都可能是真实读数）。
 *  - 取值是调用时刻的快照，不阻塞，可在界面刷新定时器里直接调用。
 *  - 凡带 _x10 后缀的量，是"实际值 × 10"的整数：736 表示 73.6，32.8 km 为 328。
 *  - "本次"指小计 A（与主页 TRIP 同源）。
 *
 * 设计稿 1.4 的 9 个数据项 -> 本接口
 *   电池电压 V        battery_voltage_x10
 *   电量 %            battery_soc
 *   电池温度 ℃        battery_temp
 *   前轮 kPa          tire_pressure[VEHICLE_STATUS_TIRE_FRONT]
 *   右后轮 kPa        tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT]
 *   左后轮 kPa        tire_pressure[VEHICLE_STATUS_TIRE_REAR_LEFT]
 *   本次里程 km       trip_distance_x10
 *   平均速度 km/h     avg_speed_x10
 *   平均能耗 kWh/100km avg_consumption_x10
 * ===================================================================== */

/* 设计稿 1.4 的三个轮位 —— 对应 vehicle_tpms 的轮位（单前轮的车型，前轮用 LEFT_FRONT） */
#define VEHICLE_STATUS_TIRE_FRONT       VEHICLE_TPMS_LEFT_FRONT
#define VEHICLE_STATUS_TIRE_REAR_RIGHT  VEHICLE_TPMS_RIGHT_REAR
#define VEHICLE_STATUS_TIRE_REAR_LEFT   VEHICLE_TPMS_LEFT_REAR

typedef struct {
    bool    valid;     ///< false: 无有效数据，value 无意义
    int32_t value;
} vehicle_val_t;

typedef struct {
    vehicle_val_t battery_voltage_x10;   ///< 0.1 V
    vehicle_val_t battery_soc;           ///< %，0~100
    vehicle_val_t battery_temp;          ///< ℃，可为负
    vehicle_val_t tire_pressure[VEHICLE_TPMS_SLOT_NUM];  ///< kPa，下标为 VEHICLE_TPMS_* 轮位
    vehicle_val_t trip_distance_x10;     ///< 0.1 km
    vehicle_val_t avg_speed_x10;         ///< 0.1 km/h
    vehicle_val_t avg_consumption_x10;   ///< 0.1 kWh/100km
} vehicle_status_t;

/** 一次取齐整页数据 */
void vehicle_status_get(vehicle_status_t *out);

/* ---- 单项接口：返回 true 且写 *out 表示有效；false 表示无有效数据 ---- */

/**
 * @brief 电池电压 (0.1 V)
 * @note  来源与主页 "BAT:" 相同（battery_module 的 ADC 采样）。
 *        无 ADC / 采样无效时为 false。
 */
bool vehicle_status_get_battery_voltage_x10(int32_t *out);

/**
 * @brief 整车电量 (%)
 * @note  取"在线"电池包 SOC 的平均值（四舍五入）。电池包在线 = 其总电压 > 0
 *        （中间层在 BMS 超时时会把该包全部数据清零）。没有在线电池包时为 false。
 *        【聚合规则待确认：多包并联/串联、容量不同时是否该加权，见 pack_soc 聚合函数】
 */
bool vehicle_status_get_battery_soc(int32_t *out);

/**
 * @brief 电池温度 (℃)
 * @note  取"在线"电池包最高温度的最大值。没有在线电池包时为 false。
 *        【聚合规则待确认：是否按放电中的电池包取值】
 */
bool vehicle_status_get_battery_temp(int32_t *out);

/**
 * @brief 某轮胎压 (kPa)，slot 取 VEHICLE_TPMS_* / VEHICLE_STATUS_TIRE_*
 * @note  数据来自 vehicle_tpms：轮位不支持、未学习、传感器丢失时为 false。
 *        当前中间层只支持左前/左后，右后轮暂无数据（见 vehicle_tpms.h）。
 */
bool vehicle_status_get_tire_pressure(uint8_t slot, int32_t *out);

/**
 * @brief 本次里程 (0.1 km)，来自小计 A
 * @note  取不到里程参数时为 false；0.0 km 是有效值。
 */
bool vehicle_status_get_trip_distance_x10(int32_t *out);

/**
 * @brief 本次平均速度 (0.1 km/h)
 * @note  读数据总线 VEH_SPEED_AVG_A（精度 0.1 km/h）。值 <= 0 视为无效。
 *        【当前全工程没有任何代码写这个槽位 —— 缺数据来源，板上恒为 false。
 *         接口已就位：来源补上后（写总线），界面不用改】
 */
bool vehicle_status_get_avg_speed_x10(int32_t *out);

/**
 * @brief 本次平均能耗 (0.1 kWh/100km)
 * @note  读数据总线 VEH_FUEL_CONSUMPTION_A（精度 0.1；本车为电动车，沿用该槽位，
 *        单位按 kWh/100km）。值 <= 0 视为无效。
 *        【中间层 avg_consumption 模块（单位 Wh/km）存在但未被初始化、也没人喂数据 ——
 *         缺数据来源，板上恒为 false。注意单位换算：Wh/km × 0.1 = kWh/100km】
 */
bool vehicle_status_get_avg_consumption_x10(int32_t *out);

#endif
