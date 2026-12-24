/* 占位接口的契约测试：全部"不可用"，不写脏输出，失败时输出清零。
 * 哪天某个占位被真正实现，这里对应的检查会失败 —— 那时请把它从本测试移到它自己的测试里。 */
#include <stdio.h>
#include <string.h>
#include "vehicle_volume.h"
#include "vehicle_ota.h"
#include "vehicle_dvr.h"
#include "vehicle_reverse.h"
#include "vehicle_carlink.h"
#include "vehicle_adas.h"
#include "vehicle_param.h"

const char *get_mcu_version(void) { return ""; }

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* vehicle_carlink_is_connected() 读数据总线：测试里用桩（总线上没有亿联连接 = 0） */
static int g_carlink_bus = 0;
int32_t vehicle_get_data(veh_data_e id) { return id == VEH_CARLINK_CONNECTED ? g_carlink_bus : 0; }

static int32_t g_vol[VEHICLE_VOLUME_CH_NUM] = { 8, 8, 10 };
static int g_vol_set_calls, g_ota_started = -1;
static bool be_vol_get(vehicle_volume_ch_e c, int32_t *l) { *l = g_vol[c]; return true; }
static int  be_vol_set(vehicle_volume_ch_e c, int32_t l)  { g_vol[c] = l; g_vol_set_calls++; return 0; }
static const vehicle_volume_backend_t VOL_BE = { be_vol_get, be_vol_set };
static bool be_ota_get(vehicle_ota_target_e t, vehicle_ota_info_t *o) { o->has_package = (t == VEHICLE_OTA_TARGET_HMI); o->state = VEHICLE_OTA_UPGRADING; o->progress_pct = 42; return true; }
static int  be_ota_start(vehicle_ota_target_e t) { g_ota_started = (int)t; return t == VEHICLE_OTA_TARGET_HMI ? 0 : -1; }
static bool be_ota_ver(char *b, size_t n) { snprintf(b, n, "MCU_X"); return true; }
static const vehicle_ota_backend_t OTA_BE = { be_ota_get, be_ota_start, be_ota_ver };

static bool be_cl_name(char *b, size_t n) { snprintf(b, n, "DEV-1"); return true; }
static bool be_cl_qr(char *b, size_t n)   { snprintf(b, n, "https://x/y"); return true; }
static const vehicle_carlink_backend_t CL_BE = { be_cl_name, be_cl_qr };

int main(void)
{
    g_carlink_bus = 0; CHECK(!vehicle_carlink_is_connected());
    g_carlink_bus = 1; CHECK(vehicle_carlink_is_connected());
    g_carlink_bus = 0;
    /* 音量：取值 false 且不写，设置 -1（含非法参数） */
    int32_t lv = 1234;
    for (int ch = 0; ch < VEHICLE_VOLUME_CH_NUM; ch++) { CHECK(!vehicle_volume_get((vehicle_volume_ch_e)ch, &lv)); CHECK(vehicle_volume_set((vehicle_volume_ch_e)ch, 5) == -1); }
    CHECK(lv == 1234);
    CHECK(!vehicle_volume_get(VEHICLE_VOLUME_NAV, NULL) && vehicle_volume_set((vehicle_volume_ch_e)99, 1) == -1);

    /* OTA / 系统信息：失败时 out 清零，不会留下垃圾 */
    vehicle_ota_info_t oi; char buf[16];
    for (int t = 0; t < VEHICLE_OTA_TARGET_NUM; t++) {
        memset(&oi, 0xAA, sizeof oi);
        CHECK(!vehicle_ota_get((vehicle_ota_target_e)t, &oi) && !oi.has_package && oi.state == VEHICLE_OTA_IDLE && oi.progress_pct == 0);
        CHECK(vehicle_ota_start((vehicle_ota_target_e)t) == -1);
    }
    CHECK(!vehicle_ota_get(VEHICLE_OTA_TARGET_HMI, NULL));
    memset(buf, 'x', sizeof buf); CHECK(!vehicle_sys_get_mcu_version(buf, sizeof buf) && buf[0] == '\0');
    CHECK(!vehicle_sys_get_mcu_version(NULL, 0) && !vehicle_sys_get_mcu_version(buf, 0));

    /* 行车记录仪 */
    vehicle_dvr_state_t ds; memset(&ds, 0xAA, sizeof ds);
    CHECK(!vehicle_dvr_get_state(&ds) && !ds.online && !ds.recording && !ds.locked && !ds.mic_on && ds.camera == VEHICLE_DVR_CAM_FRONT && ds.loop_minutes == 0);
    CHECK(!vehicle_dvr_get_state(NULL));
    CHECK(vehicle_dvr_take_photo() == -1 && vehicle_dvr_record_toggle() == -1 && vehicle_dvr_lock_toggle() == -1);
    CHECK(vehicle_dvr_mic_toggle() == -1 && vehicle_dvr_switch_camera() == -1 && vehicle_dvr_enter_playback() == -1);
    CHECK(vehicle_dvr_set_loop_minutes(3) == -1);

    /* 倒车 */
    bool on = true; CHECK(!vehicle_reverse_get(&on) && on == true);
    CHECK(!vehicle_reverse_get(NULL) && vehicle_reverse_preview_start() == -1 && vehicle_reverse_preview_stop() == -1);

    /* 手机互联 */
    memset(buf, 'x', sizeof buf); CHECK(!vehicle_carlink_get_device_name(buf, sizeof buf) && buf[0] == '\0');
    memset(buf, 'x', sizeof buf); CHECK(!vehicle_carlink_get_qr_payload(buf, sizeof buf) && buf[0] == '\0');
    CHECK(!vehicle_carlink_get_device_name(NULL, 0) && !vehicle_carlink_get_qr_payload(buf, 0));

    /* 车距 / 角度（含义待确认） */
    int32_t v = 77; CHECK(!vehicle_adas_get_follow_distance(&v) && !vehicle_adas_get_angle(&v) && v == 77);

    /* 注册后端后：音量 / OTA 走后端；越界参数被 proxy 挡住，不进后端 */
    vehicle_volume_register_backend(&VOL_BE);
    int32_t vlv = -1;
    CHECK(vehicle_volume_get(VEHICLE_VOLUME_MEDIA, &vlv) && vlv == 10);
    CHECK(vehicle_volume_set(VEHICLE_VOLUME_NAV, 3) == 0 && g_vol[VEHICLE_VOLUME_NAV] == 3 && g_vol_set_calls == 1);
    CHECK(vehicle_volume_set(VEHICLE_VOLUME_NAV, VEHICLE_VOLUME_MAX + 1) == -1 && vehicle_volume_set(VEHICLE_VOLUME_NAV, -1) == -1 && g_vol_set_calls == 1);
    CHECK(vehicle_volume_set((vehicle_volume_ch_e)99, 1) == -1 && !vehicle_volume_get((vehicle_volume_ch_e)99, &vlv));
    vehicle_ota_register_backend(&OTA_BE);
    vehicle_ota_info_t oinfo;
    CHECK(vehicle_ota_get(VEHICLE_OTA_TARGET_HMI, &oinfo) && oinfo.has_package && oinfo.state == VEHICLE_OTA_UPGRADING && oinfo.progress_pct == 42);
    CHECK(vehicle_ota_start(VEHICLE_OTA_TARGET_HMI) == 0 && g_ota_started == VEHICLE_OTA_TARGET_HMI);
    CHECK(vehicle_ota_start(VEHICLE_OTA_TARGET_ADAS) == -1);
    CHECK(vehicle_ota_start((vehicle_ota_target_e)99) == -1 && g_ota_started == VEHICLE_OTA_TARGET_ADAS);
    memset(buf, 'x', sizeof buf); CHECK(vehicle_sys_get_mcu_version(buf, sizeof buf) && !strcmp(buf, "MCU_X"));

    vehicle_carlink_register_backend(&CL_BE);
    memset(buf, 'x', sizeof buf); CHECK(vehicle_carlink_get_device_name(buf, sizeof buf) && !strcmp(buf, "DEV-1"));
    memset(buf, 'x', sizeof buf); CHECK(vehicle_carlink_get_qr_payload(buf, sizeof buf) && !strcmp(buf, "https://x/y"));
    CHECK(!vehicle_carlink_get_device_name(NULL, 0) && !vehicle_carlink_get_qr_payload(buf, 0));

    printf(fails ? "PLACEHOLDER TESTS FAILED: %d\n" : "ALL TESTS PASSED (placeholders)\n", fails);
    return fails != 0;
}
