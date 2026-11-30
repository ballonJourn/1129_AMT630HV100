#include "vehicle_status.h"
#include "vehicle_data.h"      /* ON_PC_CACLE、vehicle_get_battery_voltage() */
#include "vehicle_mile.h"      /* vehicle_get_mile_tripA() */
#include "vehicle_tpms.h"
#include "vehicle_param.h"     /* 中间层：数据总线（仅 proxy 层可引用） */

#define PACK_NUM  (3)          ///< BMS 电池包个数：P1/P2/P3

#if !ON_PC_CACLE
static const veh_data_e k_pack_voltage[PACK_NUM] = { VEH_BAT_VOLTAGE_P1,  VEH_BAT_VOLTAGE_P2,  VEH_BAT_VOLTAGE_P3  };
static const veh_data_e k_pack_soc[PACK_NUM]     = { VEH_BAT_SOC_P1,      VEH_BAT_SOC_P2,      VEH_BAT_SOC_P3      };
static const veh_data_e k_pack_temp[PACK_NUM]    = { VEH_BAT_MAX_TEMP_P1, VEH_BAT_MAX_TEMP_P2, VEH_BAT_MAX_TEMP_P3 };

/* 电池包在线：总电压 > 0。BMS 超时时中间层会把该包的电压/SOC/温度等一并清零（mw_can.c），
 * 所以 0 ℃、0 % 本身不能用来判断有效，要看电压。 */
static bool pack_online(int i)
{
    return vehicle_get_data(k_pack_voltage[i]) > 0;
}
#endif

static bool set_val(int32_t *out, int32_t v)
{
    if (out)
        *out = v;
    return true;
}

bool vehicle_status_get_battery_voltage_x10(int32_t *out)
{
#if !ON_PC_CACLE
    int32_t v = vehicle_get_battery_voltage();
    if (v > 0)
        return set_val(out, v);
#else
    (void)out;
#endif
    return false;
}

/* ---- 聚合规则（一处集中，改规则只改这两个函数） ---- */

/* 整车电量：在线电池包 SOC 的平均，四舍五入，限幅 0~100 */
static bool pack_soc(int32_t *out)
{
#if !ON_PC_CACLE
    int32_t sum = 0, n = 0;
    for (int i = 0; i < PACK_NUM; i++) {
        if (!pack_online(i))
            continue;
        int32_t s = vehicle_get_data(k_pack_soc[i]);
        if (s < 0) s = 0;
        if (s > 100) s = 100;
        sum += s;
        n++;
    }
    if (n > 0)
        return set_val(out, (sum + n / 2) / n);
#else
    (void)out;
#endif
    return false;
}

/* 电池温度：在线电池包最高温度的最大值（温度可为负，所以单独用 found 标志） */
static bool pack_temp(int32_t *out)
{
#if !ON_PC_CACLE
    bool found = false;
    int32_t best = 0;
    for (int i = 0; i < PACK_NUM; i++) {
        if (!pack_online(i))
            continue;
        int32_t t = vehicle_get_data(k_pack_temp[i]);
        if (!found || t > best) {
            best = t;
            found = true;
        }
    }
    if (found)
        return set_val(out, best);
#else
    (void)out;
#endif
    return false;
}

bool vehicle_status_get_battery_soc(int32_t *out)  { return pack_soc(out); }
bool vehicle_status_get_battery_temp(int32_t *out) { return pack_temp(out); }

bool vehicle_status_get_tire_pressure(uint8_t slot, int32_t *out)
{
    int32_t kpa = vehicle_tpms_get_pressure(slot);   /* >=0 有效；-1 无数据（含轮位不支持） */
    if (kpa < 0)
        return false;
    return set_val(out, kpa);
}

bool vehicle_status_get_trip_distance_x10(int32_t *out)
{
#if !ON_PC_CACLE
    /* 小计 A 单位为 m；转 0.1 km，四舍五入 */
    uint32_t m = vehicle_get_mile_tripA();
    return set_val(out, (int32_t)((m + 50) / 100));
#else
    (void)out;
    return false;
#endif
}

bool vehicle_status_get_avg_speed_x10(int32_t *out)
{
#if !ON_PC_CACLE
    int32_t v = vehicle_get_data(VEH_SPEED_AVG_A);
    if (v > 0)
        return set_val(out, v);
#else
    (void)out;
#endif
    return false;
}

bool vehicle_status_get_avg_consumption_x10(int32_t *out)
{
#if !ON_PC_CACLE
    int32_t v = vehicle_get_data(VEH_FUEL_CONSUMPTION_A);
    if (v > 0)
        return set_val(out, v);
#else
    (void)out;
#endif
    return false;
}

typedef bool (*val_getter_t)(int32_t *out);

/* 先取值、再填充。不能写成 fill(dst, get(&v), v)：C 不保证实参求值顺序，v 可能在被写入前就被读走。 */
static void fill_from(vehicle_val_t *dst, val_getter_t get)
{
    int32_t v = 0;
    bool ok = get(&v);

    dst->valid = ok;
    dst->value = ok ? v : 0;
}

void vehicle_status_get(vehicle_status_t *out)
{
    if (!out)
        return;
    fill_from(&out->battery_voltage_x10, vehicle_status_get_battery_voltage_x10);
    fill_from(&out->battery_soc,         vehicle_status_get_battery_soc);
    fill_from(&out->battery_temp,        vehicle_status_get_battery_temp);
    for (uint8_t slot = 0; slot < VEHICLE_TPMS_SLOT_NUM; slot++) {
        int32_t v = 0;
        bool ok = vehicle_status_get_tire_pressure(slot, &v);

        out->tire_pressure[slot].valid = ok;
        out->tire_pressure[slot].value = ok ? v : 0;
    }
    fill_from(&out->trip_distance_x10,   vehicle_status_get_trip_distance_x10);
    fill_from(&out->avg_speed_x10,       vehicle_status_get_avg_speed_x10);
    fill_from(&out->avg_consumption_x10, vehicle_status_get_avg_consumption_x10);
}
