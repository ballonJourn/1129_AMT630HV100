/* Stubs for board / middleware symbols that the PC simulator does not implement. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <time.h>
#include "vehicle_param.h"
#include "vehicle_mile.h"

uint32_t crc32(uint32_t crc, const uint8_t *buf, size_t len)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (-(int32_t)(crc & 1)));
    }
    return ~crc;
}

unsigned int rt_tick_get_millisecond(void)
{
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned int)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

#include <stdlib.h>
#include <string.h>
/* Only run cp/mv/rm whose every path argument lives under /data or /temp; ignore everything else. */
int msh_exec(char *cmd, unsigned long len)
{
    (void)len;
    char buf[512]; snprintf(buf, sizeof buf, "%s", cmd);
    for (char *q = buf + strlen(buf); q > buf && (q[-1] == '\r' || q[-1] == '\n' || q[-1] == ' '); ) *--q = 0;
    int ok = (!strncmp(buf, "cp ", 3) || !strncmp(buf, "mv ", 3) || !strncmp(buf, "rm ", 3));
    for (char *t = strtok(buf, " "); ok && t; t = strtok(NULL, " ")) {
        if (t[0] == '-' || !strcmp(t, "cp") || !strcmp(t, "mv") || !strcmp(t, "rm")) continue;
        if (strncmp(t, "/data/", 6) && strncmp(t, "/temp/", 6) && strncmp(t, "/temp", 6) && strncmp(t, "/data", 5)) ok = 0;
        if (strstr(t, "..")) ok = 0;
    }
    if (!ok) { printf("[sim] msh_exec(\"%s\") ignored\n", cmd); return 0; }
    return system(cmd) == 0 ? 0 : -1;
}
void power_off_request(void) { printf("[sim] power_off_request()\n"); }
bool power_is_off_pending(void) { return false; }
void mw_wdt_feed(int id) { (void)id; }
const char *get_soc_version(void) { return "SIM-D211"; }

/* key events: keep the callback so the simulator can inject keys later */
void *g_sim_key_event_cb = NULL;
int set_key_event_cb(void *cb) { g_sim_key_event_cb = cb; return 0; }

void can_tx_set_tcs_command(uint8_t c) { printf("[sim] can_tx tcs_command=%u\n", c); }
void can_tx_set_bat_seat(uint8_t c)    { printf("[sim] can_tx bat_seat=%u\n", c); }
void can_tx_set_power_down(uint8_t c)  { printf("[sim] can_tx power_down=%u\n", c); }

void aic_set_reboot_reason(int r) { printf("[sim] aic_set_reboot_reason(%d)\n", r); }
void aic_clr_reboot_reason(void)  { }

/* ---- TPMS demo backend ------------------------------------------------------
 * proxy/vehicle_tpms.c 在没有蓝牙胎压中间层时(MW_BT_TPMS_ENABLE=0)会找这些同名弱符号取数据，
 * 这里提供强符号：四个轮位都给演示值，方便界面开发。产品构建不会用到本文件。
 * 轮位: 0=左前 1=右前 2=左后 3=右后。想模拟 "两轮 / 三轮 / 四轮"，改 g_tpms_enabled 即可。 */
static const int g_tpms_enabled[4]  = { 1, 0, 1, 1 };       /* 前轮 / 右前 / 左后 / 右后：设计稿 1.4 是前轮+右后+左后 三轮 */
static int g_tpms_pressure[4]       = { 240, 240, 240, 240 };   /* 环境变量 SIM_TPMS=前,右前,左后,右后 可改(验证左右轮别配反) */
static const int g_tpms_temp[4]     = { 28, 27, 35, 34 };
bool    vehicle_tpms_ext_supported(uint8_t slot)  { return slot < 4 && g_tpms_enabled[slot]; }
int32_t vehicle_tpms_ext_pressure(uint8_t slot)   { return slot < 4 ? g_tpms_pressure[slot] : -1; }
int32_t vehicle_tpms_ext_temp(uint8_t slot)       { return slot < 4 ? g_tpms_temp[slot] : -1; }
uint8_t vehicle_tpms_ext_pair_state(uint8_t slot) { (void)slot; return 2; /* VEHICLE_TPMS_PAIR_SUCCESS */ }

/* demo values so the dashboard shows something */
void sim_demo_data_init(void)
{
    if (getenv("SIM_TPMS"))
        sscanf(getenv("SIM_TPMS"), "%d,%d,%d,%d", &g_tpms_pressure[0], &g_tpms_pressure[1], &g_tpms_pressure[2], &g_tpms_pressure[3]);
    vehicle_set_data(VEH_SPEED_CURRENT, 0);       /* 默认 0：设置页沿用的规则（行驶中不能停留）才进得去；网页滑块 / SPEED=<n> 调 */
    vehicle_set_data(VEH_TRAM_REMAIN_BATTARY, 60);
    vehicle_set_data(VEH_VOLTAGE_BATTERY, 736);
    vehicle_set_data(VEH_MILEAGE_TOTAL, 830000);
    vehicle_set_data(VEH_MILEAGE_SUB_A, 328);
    vehicle_set_data(VEH_MILEAGE_ENDURANCE_A, 86);
    vehicle_set_data(VEH_LIGHT_READY, 1);
    vehicle_set_data(VEH_LIGHT_ABS, 1);
    vehicle_set_data(VEH_GEAR_POSITION, 2);
    vehicle_set_data(VEH_DRIVE_MODE, 0);
    vehicle_set_data(VEH_IGNITION_SIGNAL, 1);
    vehicle_set_data(VEH_IGNITION_STATUS, 1);
    vehicle_set_data(VEH_LIGHT_LOW_BEAM, 1);

    /* 设计稿 1.4「车辆状态」：电池包 P1 在线（73.6V / 60% / 32℃），P2、P3 离线；平均速度 36.0 km/h；平均能耗 4.2 kWh/100km */
    vehicle_set_data(VEH_BAT_VOLTAGE_P1, 736);
    vehicle_set_data(VEH_BAT_SOC_P1, 60);
    vehicle_set_data(VEH_BAT_MAX_TEMP_P1, 32);
    vehicle_set_data(VEH_SPEED_AVG_A, 360);
    vehicle_set_data(VEH_FUEL_CONSUMPTION_A, 42);
    vehicle_set_mile_tripA(32800.0);                 /* 本次里程 32.8 km */
}

/* 屏幕虚拟按键（custom.c 的 TOUCH_SCREEN）：模拟器里默认显示，SIM_NO_VKEYS=1 关掉（script.sh / shot.sh 默认关，截图不带按键）。 */
int virtual_button_enabled(void)
{
    return getenv("SIM_NO_VKEYS") == NULL;
}

#include "mw_uart_common.h"
SystemTime_t get_mcu_time(void)
{
    time_t now = time(NULL);
    struct tm *l = localtime(&now);
    SystemTime_t t = {0};
    if (l) {
        t.tm_year = l->tm_year + 1900; t.tm_mon = l->tm_mon + 1; t.tm_mday = l->tm_mday;
        t.tm_hour = l->tm_hour; t.tm_min = l->tm_min; t.tm_sec = l->tm_sec;
    }
    return t;
}
const char *get_mcu_version(void) { return "sim"; }
