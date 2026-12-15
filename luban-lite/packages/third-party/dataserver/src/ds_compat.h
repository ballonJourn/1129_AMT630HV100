/* ds_compat.h: what the files taken over from esp32_nat_router (an ESP-IDF program) ask of ESP-IDF, on
 * RT-Thread: the log macros, the error type and its codes, and the few sdkconfig options. It stands in for
 * esp_log.h, esp_err.h and sdkconfig.h. Not from the original repository. */
#ifndef DS_COMPAT_H
#define DS_COMPAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ---- esp_log.h ---- */
#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#define DS_COMPAT_PRINT rt_kprintf
#else
#define DS_COMPAT_PRINT printf
#endif

#define ESP_LOGE(tag, fmt, ...) DS_COMPAT_PRINT("E/%s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) DS_COMPAT_PRINT("W/%s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) DS_COMPAT_PRINT("I/%s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void)(tag))
#define ESP_LOGV(tag, fmt, ...) ((void)(tag))

/* ---- esp_err.h: the codes have the values ESP-IDF gives them ---- */
typedef int esp_err_t;

#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_WIFI_STATE (0x3000 + 4) /* asked of the Wi-Fi driver in one place; goes with that code */
#define ESP_ERR_NVS_NOT_FOUND (0x1100 + 2)
#define ESP_ERR_NVS_INVALID_LENGTH (0x1100 + 0xc)

static inline const char *esp_err_to_name(esp_err_t e)
{
    switch (e) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_NO_MEM: return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    default: return "error";
    }
}

/* ---- sdkconfig.h: the options of the DHCP server ---- */
#define ESP_DHCPS 1
#define CONFIG_LWIP_DHCPS_LEASE_UNIT 60      /* seconds: a lease is given in units of a minute */
#define CONFIG_LWIP_DHCPS_MAX_STATION_NUM 8  /* clients at the same time */
#define CONFIG_LWIP_DHCPS_ADD_DNS 1

#endif
