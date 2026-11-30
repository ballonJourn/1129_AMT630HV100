/* Stubs for board / middleware symbols that the PC simulator does not implement. */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <time.h>
#include "vehicle_param.h"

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

/* demo values so the dashboard shows something */
void sim_demo_data_init(void)
{
    vehicle_set_data(VEH_SPEED_CURRENT, 60);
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
}
