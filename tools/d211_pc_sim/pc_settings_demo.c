/* PC 模拟器的设置演示后端：音量（内存里存三路值）和 OTA（HMI 升级按时间模拟进度）。
 * 通过 vehicle_volume_register_backend() / vehicle_ota_register_backend() 注册，验证 proxy 接口；
 * 板上由中间层注册真正的后端。 */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "vehicle_volume.h"
#include "vehicle_ota.h"
#include "vehicle_carlink.h"

static int32_t vol[VEHICLE_VOLUME_CH_NUM] = { 8, 8, 10 };      /* 设计稿示例值 */

static bool vol_get(vehicle_volume_ch_e ch, int32_t *level) { *level = vol[ch]; return true; }
static int  vol_set(vehicle_volume_ch_e ch, int32_t level)  { vol[ch] = level; fprintf(stderr, "[sim] volume ch%d = %d\n", (int)ch, (int)level); return 0; }
static const vehicle_volume_backend_t VOL_BE = { vol_get, vol_set };

/* OTA：只有 HMI 有升级包；开始后 8 秒走完 0~100%，然后 SUCCESS */
static struct timespec t0;
static int started;

static double secs_since_start(void)
{
    struct timespec n;
    clock_gettime(CLOCK_MONOTONIC, &n);
    return (n.tv_sec - t0.tv_sec) + (n.tv_nsec - t0.tv_nsec) / 1e9;
}

static bool ota_get(vehicle_ota_target_e t, vehicle_ota_info_t *o)
{
    memset(o, 0, sizeof *o);
    o->has_package = (t == VEHICLE_OTA_TARGET_HMI);
    if (t == VEHICLE_OTA_TARGET_HMI && started) {
        double s = secs_since_start();
        if (s >= 8.0) { o->state = VEHICLE_OTA_SUCCESS; o->progress_pct = 100; }
        else          { o->state = VEHICLE_OTA_UPGRADING; o->progress_pct = (int32_t)(s / 8.0 * 100); }
    }
    return true;
}

static int ota_start(vehicle_ota_target_e t)
{
    if (t != VEHICLE_OTA_TARGET_HMI)
        return -1;                                   /* 其他目标没有升级包 */
    clock_gettime(CLOCK_MONOTONIC, &t0);
    started = 1;
    fprintf(stderr, "[sim] OTA HMI start\n");
    return 0;
}

static bool mcu_ver(char *buf, size_t len) { snprintf(buf, len, "SS522MCU_EES_28"); return true; }
static const vehicle_ota_backend_t OTA_BE = { ota_get, ota_start, mcu_ver };

/* 亿联：设备名 + 二维码内容（演示） */
static bool cl_name(char *b, size_t n) { snprintf(b, n, "ABCD-1234"); return true; }
static bool cl_qr(char *b, size_t n)   { snprintf(b, n, "https://example.com/connect?dev=ABCD-1234"); return true; }
static const vehicle_carlink_backend_t CL_BE = { cl_name, cl_qr };

void sim_settings_demo_init(void)
{
    vehicle_volume_register_backend(&VOL_BE);
    vehicle_ota_register_backend(&OTA_BE);
    vehicle_carlink_register_backend(&CL_BE);
}
