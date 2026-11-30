/* 单元测试：MW_BT_TPMS_ENABLE=1 的产品路径。用假的 bt_tpms 后端，检查代理层的映射与保护。 */
#include <stdio.h>
#include <string.h>
#include "vehicle_tpms.h"
#include "bt_tpms.h"

static BT_TPMS_TIRE_INFO_T g_tire[2];                 /* 下标 REAR_TIRE(0)=后, FRONT_TIRE(1)=前 */
static int g_last_pair_pos = -99;
BT_TPMS_TIRE_INFO_T *bt_tpms_get_data(uint8_t pos) { return pos < 2 ? &g_tire[pos] : NULL; }
int bt_tpms_pair_start(tpms_pos_e p) { g_last_pair_pos = p; return 0; }
int bt_tpms_pair_stop(tpms_pos_e p)  { g_last_pair_pos = p; return 0; }
int bt_tpms_pair_clear(tpms_pos_e p) { g_last_pair_pos = p; return 0; }
bt_tpms_pair_state_e bt_tpms_pair_get_state(tpms_pos_e p) { return (bt_tpms_pair_state_e)(p == TPMS_LEFT_FRONT ? 2 : 1); }

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    memset(g_tire, 0, sizeof g_tire);
    g_tire[FRONT_TIRE] = (BT_TPMS_TIRE_INFO_T){ .tpmsPressure = 250, .tpmsTemp = 28, .pairState = 2 };
    g_tire[REAR_TIRE]  = (BT_TPMS_TIRE_INFO_T){ .tpmsPressure = 280, .tpmsTemp = -5, .pairState = 2 };

    /* 支持情况：现在只有左前、左后 */
    CHECK( vehicle_tpms_slot_supported(VEHICLE_TPMS_LEFT_FRONT));
    CHECK(!vehicle_tpms_slot_supported(VEHICLE_TPMS_RIGHT_FRONT));
    CHECK( vehicle_tpms_slot_supported(VEHICLE_TPMS_LEFT_REAR));
    CHECK(!vehicle_tpms_slot_supported(VEHICLE_TPMS_RIGHT_REAR));
    CHECK(!vehicle_tpms_slot_supported(4)); CHECK(!vehicle_tpms_slot_supported(255));
    CHECK(vehicle_tpms_wheel_count() == 2);

    /* 与旧行为一致：左前 -> 前轮数据，左后 -> 后轮数据 */
    CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_LEFT_FRONT) == 250);
    CHECK(vehicle_tpms_get_temp(VEHICLE_TPMS_LEFT_FRONT) == 28);
    CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_LEFT_REAR) == 280);
    CHECK(vehicle_tpms_get_temp(VEHICLE_TPMS_LEFT_REAR) == -5);          /* 负温度保留 */

    /* 新增轮位：无数据，不会误读到别的轮 */
    CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_RIGHT_FRONT) == -1);
    CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_RIGHT_REAR)  == -1);
    CHECK(vehicle_tpms_get_temp(VEHICLE_TPMS_RIGHT_REAR) == -1);
    CHECK(vehicle_tpms_get_pressure(200) == -1);

    /* 无效数据保护：未学习 / 传感器丢失 / 开机无新数据 -> -1 */
    g_tire[FRONT_TIRE].pairState = 0;  CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_LEFT_FRONT) == -1);
    g_tire[FRONT_TIRE].pairState = 2;  g_tire[FRONT_TIRE].lostSensor = 1;  CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_LEFT_FRONT) == -1);
    g_tire[FRONT_TIRE].lostSensor = 0; g_tire[FRONT_TIRE].bootStale = 1;   CHECK(vehicle_tpms_get_temp(VEHICLE_TPMS_LEFT_FRONT) == -1);
    g_tire[FRONT_TIRE].bootStale = 0;  CHECK(vehicle_tpms_get_pressure(VEHICLE_TPMS_LEFT_FRONT) == 250);

    /* 配对：支持的轮位原样透传 tpms_pos_e；不支持的轮位不会进中间层 */
    g_last_pair_pos = -99; CHECK(vehicle_tpms_pair_start(VEHICLE_TPMS_LEFT_REAR) == 0 && g_last_pair_pos == TPMS_LEFT_REAR);
    g_last_pair_pos = -99; CHECK(vehicle_tpms_pair_start(VEHICLE_TPMS_RIGHT_REAR) == -1 && g_last_pair_pos == -99);
    g_last_pair_pos = -99; CHECK(vehicle_tpms_pair_stop(VEHICLE_TPMS_RIGHT_FRONT) == -1 && g_last_pair_pos == -99);
    g_last_pair_pos = -99; CHECK(vehicle_tpms_pair_clear(9) == -1 && g_last_pair_pos == -99);
    CHECK(vehicle_tpms_pair_get_state(VEHICLE_TPMS_LEFT_FRONT) == VEHICLE_TPMS_PAIR_SUCCESS);
    CHECK(vehicle_tpms_pair_get_state(VEHICLE_TPMS_RIGHT_REAR) == VEHICLE_TPMS_PAIR_IDLE);

    printf(fails ? "TESTS FAILED: %d\n" : "ALL TESTS PASSED (MW path)\n", fails);
    return fails != 0;
}
