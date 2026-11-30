/* 单元测试：proxy/vehicle_status.c（设计稿 1.4 数据接口）。假的数据总线 + 假的下层，只测聚合与有效性规则。 */
#include <stdio.h>
#include <string.h>
#include "vehicle_status.h"
#include "vehicle_param.h"

/* ---- 假的下层 ---- */
static int32_t g_bus[512];
static uint32_t g_trip_m;
static int32_t g_tire[VEHICLE_TPMS_SLOT_NUM];
int32_t  vehicle_get_data(veh_data_e id)          { return g_bus[id]; }
int32_t  vehicle_get_battery_voltage(void)        { return g_bus[VEH_VOLTAGE_BATTERY]; }
uint32_t vehicle_get_mile_tripA(void)             { return g_trip_m; }
int32_t  vehicle_tpms_get_pressure(uint8_t slot)  { return slot < VEHICLE_TPMS_SLOT_NUM ? g_tire[slot] : -1; }

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static void reset(void) { memset(g_bus, 0, sizeof g_bus); g_trip_m = 0; for (int i = 0; i < VEHICLE_TPMS_SLOT_NUM; i++) g_tire[i] = -1; }
static void pack(int n, int volt, int soc, int temp)
{
    const veh_data_e v[] = { VEH_BAT_VOLTAGE_P1, VEH_BAT_VOLTAGE_P2, VEH_BAT_VOLTAGE_P3 };
    const veh_data_e s[] = { VEH_BAT_SOC_P1, VEH_BAT_SOC_P2, VEH_BAT_SOC_P3 };
    const veh_data_e t[] = { VEH_BAT_MAX_TEMP_P1, VEH_BAT_MAX_TEMP_P2, VEH_BAT_MAX_TEMP_P3 };
    g_bus[v[n - 1]] = volt; g_bus[s[n - 1]] = soc; g_bus[t[n - 1]] = temp;
}

int main(void)
{
    int32_t v = 12345;

    /* 1. 什么都没有：全部无效，且不写 *out */
    reset();
    CHECK(!vehicle_status_get_battery_voltage_x10(&v)); CHECK(v == 12345);
    CHECK(!vehicle_status_get_battery_soc(&v));         CHECK(v == 12345);
    CHECK(!vehicle_status_get_battery_temp(&v));        CHECK(v == 12345);
    CHECK(!vehicle_status_get_avg_speed_x10(&v));
    CHECK(!vehicle_status_get_avg_consumption_x10(&v));
    CHECK(!vehicle_status_get_tire_pressure(VEHICLE_STATUS_TIRE_FRONT, &v));

    /* 2. 电压：736 -> 73.6V */
    reset(); g_bus[VEH_VOLTAGE_BATTERY] = 736;
    CHECK(vehicle_status_get_battery_voltage_x10(&v) && v == 736);
    CHECK(vehicle_status_get_battery_voltage_x10(NULL));                /* out 可为 NULL */

    /* 3. 单包在线；离线的包残留旧值必须被忽略（SOC 99、温度 80 不能混进来） */
    reset(); pack(1, 736, 60, 32); pack(2, 0, 99, 80);
    CHECK(vehicle_status_get_battery_soc(&v)  && v == 60);
    CHECK(vehicle_status_get_battery_temp(&v) && v == 32);

    /* 4. 两包在线：SOC 取平均(四舍五入)，温度取最大 */
    reset(); pack(1, 730, 61, 32); pack(3, 725, 60, 35);
    CHECK(vehicle_status_get_battery_soc(&v)  && v == 61);              /* (61+60+1)/2 = 61 */
    CHECK(vehicle_status_get_battery_temp(&v) && v == 35);
    reset(); pack(1, 730, 60, 20); pack(2, 730, 61, 20); pack(3, 730, 61, 20);
    CHECK(vehicle_status_get_battery_soc(&v)  && v == 61);              /* 182/3=60.67 -> 61 */

    /* 5. 0 ℃ 和负温度都是有效值；全部包为负温度时取"最大"(最接近 0) */
    reset(); pack(1, 730, 50, 0);
    CHECK(vehicle_status_get_battery_temp(&v) && v == 0);
    reset(); pack(1, 730, 50, -5); pack(3, 730, 50, -12);
    CHECK(vehicle_status_get_battery_temp(&v) && v == -5);
    reset(); pack(2, 730, 0, 25);                                       /* SOC 0 % 同样有效 */
    CHECK(vehicle_status_get_battery_soc(&v) && v == 0);

    /* 6. SOC 限幅 */
    reset(); pack(1, 730, 130, 25);
    CHECK(vehicle_status_get_battery_soc(&v) && v == 100);

    /* 7. 胎压：0 kPa 有效（爆胎），-1 无效，非法轮位无效 */
    reset(); g_tire[VEHICLE_TPMS_LEFT_FRONT] = 240; g_tire[VEHICLE_TPMS_LEFT_REAR] = 0;
    CHECK(vehicle_status_get_tire_pressure(VEHICLE_STATUS_TIRE_FRONT, &v) && v == 240);
    CHECK(vehicle_status_get_tire_pressure(VEHICLE_STATUS_TIRE_REAR_LEFT, &v) && v == 0);
    CHECK(!vehicle_status_get_tire_pressure(VEHICLE_STATUS_TIRE_REAR_RIGHT, &v));
    CHECK(!vehicle_status_get_tire_pressure(9, &v));

    /* 8. 里程：m -> 0.1km 四舍五入；0 是有效值 */
    reset();
    g_trip_m = 32800; CHECK(vehicle_status_get_trip_distance_x10(&v) && v == 328);
    g_trip_m = 32849; CHECK(vehicle_status_get_trip_distance_x10(&v) && v == 328);
    g_trip_m = 32850; CHECK(vehicle_status_get_trip_distance_x10(&v) && v == 329);
    g_trip_m = 0;     CHECK(vehicle_status_get_trip_distance_x10(&v) && v == 0);

    /* 9. 平均速度/能耗：>0 有效，0 和负数无效 */
    reset(); g_bus[VEH_SPEED_AVG_A] = 360; g_bus[VEH_FUEL_CONSUMPTION_A] = 42;
    CHECK(vehicle_status_get_avg_speed_x10(&v) && v == 360);
    CHECK(vehicle_status_get_avg_consumption_x10(&v) && v == 42);
    g_bus[VEH_SPEED_AVG_A] = 0;  g_bus[VEH_FUEL_CONSUMPTION_A] = -3;
    CHECK(!vehicle_status_get_avg_speed_x10(&v));
    CHECK(!vehicle_status_get_avg_consumption_x10(&v));

    /* 10. 整页快照：有效项带值，无效项 valid=false 且 value=0 */
    reset();
    g_bus[VEH_VOLTAGE_BATTERY] = 736; pack(1, 736, 60, 32);
    g_tire[VEHICLE_TPMS_LEFT_FRONT] = 240; g_tire[VEHICLE_TPMS_LEFT_REAR] = 240;
    g_trip_m = 32800; g_bus[VEH_SPEED_AVG_A] = 360;                     /* 平均能耗故意不给 */
    vehicle_status_t s; memset(&s, 0xAA, sizeof s);
    vehicle_status_get(&s);
    CHECK(s.battery_voltage_x10.valid && s.battery_voltage_x10.value == 736);
    CHECK(s.battery_soc.valid && s.battery_soc.value == 60);
    CHECK(s.battery_temp.valid && s.battery_temp.value == 32);
    CHECK(s.tire_pressure[VEHICLE_STATUS_TIRE_FRONT].valid && s.tire_pressure[VEHICLE_STATUS_TIRE_FRONT].value == 240);
    CHECK(s.tire_pressure[VEHICLE_STATUS_TIRE_REAR_LEFT].valid);
    CHECK(!s.tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT].valid && s.tire_pressure[VEHICLE_STATUS_TIRE_REAR_RIGHT].value == 0);
    CHECK(s.trip_distance_x10.valid && s.trip_distance_x10.value == 328);
    CHECK(s.avg_speed_x10.valid && s.avg_speed_x10.value == 360);
    CHECK(!s.avg_consumption_x10.valid && s.avg_consumption_x10.value == 0);
    vehicle_status_get(NULL);                                           /* 不崩 */

    printf(fails ? "STATUS TESTS FAILED: %d\n" : "ALL TESTS PASSED (vehicle_status)\n", fails);
    return fails != 0;
}
