/* ds_compat.h: what the files taken over from esp32_nat_router (an ESP-IDF program) ask of ESP-IDF, on
 * RT-Thread. It stands in for esp_log.h, esp_err.h, sdkconfig.h, the freertos headers, nvs.h and nvs_flash.h, esp_timer.h, esp_system.h,
 * esp_netif.h, esp_wifi.h and driver/gpio.h. Not from the original repository.
 *
 * FreeRTOS is done on pthreads (a tick is a millisecond), NVS on a file, the log lines are written the way
 * ESP-IDF writes them and can be taken over with esp_log_set_vprintf (the syslog client does that). The
 * netif of the Wi-Fi AP ("WIFI_AP_DEF") is w0 and the one of the cable ("ETH_DEF") is e0; the stations of the
 * hotspot and the GPIO come from the wlan framework and the pin driver of RT-Thread. Everything of it is in
 * ds_compat.c. */
#ifndef DS_COMPAT_H
#define DS_COMPAT_H

#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h> /* bzero */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- esp_err.h: the codes have the values ESP-IDF gives them ---- */
typedef int esp_err_t;

#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_WIFI_STATE (0x3000 + 4)
#define ESP_ERR_NVS_NOT_FOUND (0x1100 + 2)
#define ESP_ERR_NVS_INVALID_LENGTH (0x1100 + 0xc)
#define ESP_ERR_NVS_TYPE_MISMATCH (0x1100 + 0x9)
#define ESP_ERR_NVS_NO_FREE_PAGES (0x1100 + 0xd)
#define ESP_ERR_NVS_NEW_VERSION_FOUND (0x1100 + 0x10)

const char *esp_err_to_name(esp_err_t e);

/* ---- sdkconfig.h: the options of the DHCP server ---- */
#define ESP_DHCPS 1
#define CONFIG_LWIP_DHCPS_LEASE_UNIT 60      /* seconds: a lease is given in units of a minute */
#define CONFIG_LWIP_DHCPS_MAX_STATION_NUM 8  /* clients at the same time */
/* CONFIG_LWIP_DHCPS_ADD_DNS is left off: with it the server names itself as the DNS server when none is set, and the
 * board has no DNS service */

/* ---- esp_log.h: lines like "I (12345) tag: text", through a hook that can be replaced ---- */
typedef int (*vprintf_like_t)(const char *fmt, va_list ap);
vprintf_like_t esp_log_set_vprintf(vprintf_like_t func);
void ds_log_write(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

#define ESP_LOGE(tag, fmt, ...) ds_log_write('E', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) ds_log_write('W', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) ds_log_write('I', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void)(tag))
#define ESP_LOGV(tag, fmt, ...) ((void)(tag))

/* ---- attributes that put code or data into the RAM of an ESP32: nothing to do on RT-Thread ---- */
#define IRAM_ATTR
#define DRAM_ATTR
#define EXT_RAM_ATTR

/* ---- esp_netif_ip_addr.h: for printf("... " IPSTR, IP2STR(&addr)), with the macros of lwIP ---- */
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(ipaddr) ip4_addr1_16(ipaddr), ip4_addr2_16(ipaddr), ip4_addr3_16(ipaddr), ip4_addr4_16(ipaddr)

/* ---- esp_timer.h, esp_system.h ---- */
int64_t esp_timer_get_time(void); /* microseconds since start */
void esp_restart(void);

/* ---- the freertos headers, on pthreads; a tick is a millisecond ---- */
/* the link names carry a prefix: this layer must not meet another FreeRTOS in the image (kernel/freertos and the
 * FreeRTOS-Wrapper package of the SDK define the same names, for the builds that use them) */
#define xSemaphoreCreateMutex ds_xSemaphoreCreateMutex
#define xSemaphoreCreateBinary ds_xSemaphoreCreateBinary
#define xSemaphoreTake ds_xSemaphoreTake
#define xSemaphoreGive ds_xSemaphoreGive
#define vSemaphoreDelete ds_vSemaphoreDelete
#define xQueueCreate ds_xQueueCreate
#define xQueueSend ds_xQueueSend
#define xQueueReceive ds_xQueueReceive
#define uxQueueMessagesWaiting ds_uxQueueMessagesWaiting
#define vQueueDelete ds_vQueueDelete
#define xTaskCreate ds_xTaskCreate
#define vTaskDelete ds_vTaskDelete
#define vTaskDelay ds_vTaskDelay
#define xTaskGetTickCount ds_xTaskGetTickCount

typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
typedef struct ds_sem *SemaphoreHandle_t;
typedef struct ds_queue *QueueHandle_t;
typedef struct ds_task *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0
#define errQUEUE_FULL 0
#define portMAX_DELAY ((TickType_t)0xffffffffu)
#define portTICK_PERIOD_MS 1
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#define tskIDLE_PRIORITY 0

SemaphoreHandle_t xSemaphoreCreateMutex(void);
SemaphoreHandle_t xSemaphoreCreateBinary(void);
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
void vSemaphoreDelete(SemaphoreHandle_t s);

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size);
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks);
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks);
UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q);
void vQueueDelete(QueueHandle_t q);
#define xQueueSendToBack xQueueSend

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack_bytes, void *arg, UBaseType_t prio,
                       TaskHandle_t *out);
void vTaskDelete(TaskHandle_t t); /* NULL: the calling task */
void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount(void);

/* ---- nvs.h, nvs_flash.h: a key-value store in a file (DS_NVS_FILE; the environment variable of that name
 * on the host), written by nvs_commit ---- */
typedef uint32_t nvs_handle_t;
typedef enum { NVS_READONLY = 0, NVS_READWRITE = 1 } nvs_open_mode_t;

esp_err_t nvs_flash_init(void);
esp_err_t nvs_flash_erase(void);
esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *out);
void nvs_close(nvs_handle_t h);
esp_err_t nvs_commit(nvs_handle_t h);
esp_err_t nvs_erase_key(nvs_handle_t h, const char *key);
esp_err_t nvs_erase_all(nvs_handle_t h);
esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *out, size_t *len);
esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *value);
esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len);
esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len);
esp_err_t nvs_get_u8(nvs_handle_t h, const char *key, uint8_t *out);
esp_err_t nvs_set_u8(nvs_handle_t h, const char *key, uint8_t v);
esp_err_t nvs_get_u16(nvs_handle_t h, const char *key, uint16_t *out);
esp_err_t nvs_set_u16(nvs_handle_t h, const char *key, uint16_t v);
esp_err_t nvs_get_u32(nvs_handle_t h, const char *key, uint32_t *out);
esp_err_t nvs_set_u32(nvs_handle_t h, const char *key, uint32_t v);
esp_err_t nvs_get_i32(nvs_handle_t h, const char *key, int32_t *out);
esp_err_t nvs_set_i32(nvs_handle_t h, const char *key, int32_t v);

/* ---- esp_netif.h, esp_wifi.h, driver/gpio.h ---- */
struct netif;
typedef struct esp_netif_obj esp_netif_t;
esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key); /* "WIFI_AP_DEF" = w0, "ETH_DEF" = e0, else NULL */
struct netif *esp_netif_get_netif_impl(esp_netif_t *h);

typedef struct {
    uint8_t mac[6];
    int8_t rssi;
} wifi_sta_info_t;
#define ESP_WIFI_MAX_CONN_NUM 8
typedef struct {
    wifi_sta_info_t sta[ESP_WIFI_MAX_CONN_NUM];
    int num;
} wifi_sta_list_t;
esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *list);

typedef int gpio_num_t;
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);

/* ---- the hotspot is up: what the main program of esp32_nat_router does when its access point has an address ---- */
/* Takes the netif of the hotspot (w0), sets wifiAP, my_ap_ip and ap_connect, and puts the packet hooks on the netif when
 * they are built in (the ACLs, the capture, the counters). 0 = done, -1 = the interface has no address yet: try again. */
int ds_router_ap_up(void);

/* ---- for the host tests: what the board would give ---- */
void ds_compat_test_set_netif(const char *key, struct netif *n);
void ds_compat_test_set_stations(const wifi_sta_info_t *s, int n);
int ds_compat_test_gpio_last(gpio_num_t pin); /* last level written, -1 = never */

#ifdef __cplusplus
}
#endif

#endif
