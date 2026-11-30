#include "vehicle_tpms.h"
#include "vehicle_data.h"
#include "dev_config.h"
#include "bt_tpms.h"   /* 中间层：蓝牙胎压配对接口（仅 proxy 层可引用） */

#if !ON_PC_CACLE && MW_BT_TPMS_ENABLE
#define VEHICLE_TPMS_USE_MW  1
#else
#define VEHICLE_TPMS_USE_MW  0
#endif

///< 取值必须与中间层一致（不一致时编译报错，避免两处定义漂移）
typedef char vehicle_tpms_state_check[
    (VEHICLE_TPMS_PAIR_IDLE     == BT_TPMS_PAIR_STATE_IDLE &&
     VEHICLE_TPMS_PAIR_LEARNING == BT_TPMS_PAIR_STATE_LEARNING &&
     VEHICLE_TPMS_PAIR_SUCCESS  == BT_TPMS_PAIR_STATE_SUCCESS &&
     VEHICLE_TPMS_PAIR_TIMEOUT  == BT_TPMS_PAIR_STATE_TIMEOUT) ? 1 : -1];

typedef char vehicle_tpms_slot_check[
    (VEHICLE_TPMS_LEFT_FRONT  == TPMS_LEFT_FRONT  &&
     VEHICLE_TPMS_RIGHT_FRONT == TPMS_RIGHT_FRONT &&
     VEHICLE_TPMS_LEFT_REAR   == TPMS_LEFT_REAR   &&
     VEHICLE_TPMS_RIGHT_REAR  == TPMS_RIGHT_REAR  &&
     VEHICLE_TPMS_SLOT_NUM    == TPMS_MAX_NUM) ? 1 : -1];

/* ------------------------------------------------------------------
 * 轮位表：全工程唯一一处把"界面轮位(slot)"映射到"中间层的数据下标"。
 *
 * 中间层 bt_tpms 有两套轮位约定：
 *   - 配对接口用 tpms_pos_e（与 slot 数值相同，直接强转）
 *   - 读数据 bt_tpms_get_data() 用 FRONT_TIRE(1) / REAR_TIRE(0)
 * 所以 slot -> 数据下标 要查这张表。
 *
 * bt_idx = 0xFF 表示中间层暂不支持该轮位（BT_TIRES_NUMBER 目前为 2）。
 * 中间层扩展轮位后：在这里填 bt_idx 并把 supported 置 1 即可，界面不用改。
 * ------------------------------------------------------------------ */
#define BT_IDX_NONE  (0xFF)

typedef struct {
    uint8_t supported;   ///< 1:有数据来源
    uint8_t bt_idx;      ///< bt_tpms_get_data() 的下标
} wheel_cfg_t;

#if VEHICLE_TPMS_USE_MW
static const wheel_cfg_t s_wheel[VEHICLE_TPMS_SLOT_NUM] = {
    [VEHICLE_TPMS_LEFT_FRONT]  = { 1, FRONT_TIRE   },
    [VEHICLE_TPMS_RIGHT_FRONT] = { 0, BT_IDX_NONE  },
    [VEHICLE_TPMS_LEFT_REAR]   = { 1, REAR_TIRE    },
    [VEHICLE_TPMS_RIGHT_REAR]  = { 0, BT_IDX_NONE  },
};
#endif

#if !VEHICLE_TPMS_USE_MW
/* 没有蓝牙胎压中间层时（PC 模拟器 / 该功能未使能），默认没有任何数据。
 * 模拟器可以提供同名强符号来灌演示数据，便于界面开发；产品构建不受影响。 */
__attribute__((weak)) bool    vehicle_tpms_ext_supported(uint8_t slot)   { (void)slot; return false; }
__attribute__((weak)) int32_t vehicle_tpms_ext_pressure(uint8_t slot)    { (void)slot; return -1; }
__attribute__((weak)) int32_t vehicle_tpms_ext_temp(uint8_t slot)        { (void)slot; return -1; }
__attribute__((weak)) uint8_t vehicle_tpms_ext_pair_state(uint8_t slot)  { (void)slot; return VEHICLE_TPMS_PAIR_IDLE; }
#endif

bool vehicle_tpms_slot_supported(uint8_t slot)
{
    if (slot >= VEHICLE_TPMS_SLOT_NUM)
        return false;
#if VEHICLE_TPMS_USE_MW
    return s_wheel[slot].supported != 0;
#else
    return vehicle_tpms_ext_supported(slot);
#endif
}

uint8_t vehicle_tpms_wheel_count(void)
{
    uint8_t n = 0;
    for (uint8_t s = 0; s < VEHICLE_TPMS_SLOT_NUM; s++)
        if (vehicle_tpms_slot_supported(s))
            n++;
    return n;
}

int32_t vehicle_tpms_pair_start(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    if (!vehicle_tpms_slot_supported(slot))
        return -1;
    return (int32_t)bt_tpms_pair_start((tpms_pos_e)slot);
#else
    (void)slot;
    return -1;
#endif
}

int32_t vehicle_tpms_pair_stop(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    if (!vehicle_tpms_slot_supported(slot))
        return -1;
    return (int32_t)bt_tpms_pair_stop((tpms_pos_e)slot);
#else
    (void)slot;
    return -1;
#endif
}

int32_t vehicle_tpms_pair_clear(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    if (!vehicle_tpms_slot_supported(slot))
        return -1;
    return (int32_t)bt_tpms_pair_clear((tpms_pos_e)slot);
#else
    (void)slot;
    return -1;
#endif
}

uint8_t vehicle_tpms_pair_get_state(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    if (!vehicle_tpms_slot_supported(slot))
        return VEHICLE_TPMS_PAIR_IDLE;
    return (uint8_t)bt_tpms_pair_get_state((tpms_pos_e)slot);
#else
    return vehicle_tpms_slot_supported(slot) ? vehicle_tpms_ext_pair_state(slot) : VEHICLE_TPMS_PAIR_IDLE;
#endif
}

#if VEHICLE_TPMS_USE_MW
/* 取该轮的有效数据；未学习 / 传感器丢失 / 开机后尚无新数据 -> NULL */
static const BT_TPMS_TIRE_INFO_T *valid_tire(uint8_t slot)
{
    const BT_TPMS_TIRE_INFO_T *info;

    if (!vehicle_tpms_slot_supported(slot) || s_wheel[slot].bt_idx == BT_IDX_NONE)
        return NULL;
    info = bt_tpms_get_data(s_wheel[slot].bt_idx);
    if (!info || info->pairState != 2 || info->lostSensor || info->bootStale)
        return NULL;
    return info;
}
#endif

int32_t vehicle_tpms_get_pressure(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    const BT_TPMS_TIRE_INFO_T *info = valid_tire(slot);
    return info ? (int32_t)info->tpmsPressure : -1;
#else
    return vehicle_tpms_slot_supported(slot) ? vehicle_tpms_ext_pressure(slot) : -1;
#endif
}

int32_t vehicle_tpms_get_temp(uint8_t slot)
{
#if VEHICLE_TPMS_USE_MW
    const BT_TPMS_TIRE_INFO_T *info = valid_tire(slot);
    return info ? (int32_t)info->tpmsTemp : -1;
#else
    return vehicle_tpms_slot_supported(slot) ? vehicle_tpms_ext_temp(slot) : -1;
#endif
}
