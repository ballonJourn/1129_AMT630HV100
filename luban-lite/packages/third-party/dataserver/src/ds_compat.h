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
#include <pthread.h>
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
#define ESP_LOGD(tag, fmt, ...) ds_log_write('D', tag, fmt, ##__VA_ARGS__)
#define ESP_LOGV(tag, fmt, ...) ds_log_write('V', tag, fmt, ##__VA_ARGS__)

/* the level of the log, for all tags ("*") and for single tags; the start is INFO, as in ESP-IDF */
typedef enum {
    ESP_LOG_NONE = 0,
    ESP_LOG_ERROR,
    ESP_LOG_WARN,
    ESP_LOG_INFO,
    ESP_LOG_DEBUG,
    ESP_LOG_VERBOSE
} esp_log_level_t;
void esp_log_level_set(const char *tag, esp_log_level_t level);
esp_log_level_t esp_log_level_get(const char *tag);

/* ---- attributes that put code or data into the RAM of an ESP32: nothing to do on RT-Thread ---- */
#define IRAM_ATTR
#define DRAM_ATTR
#define EXT_RAM_ATTR

/* ---- esp_netif_ip_addr.h: for printf("... " IPSTR, IP2STR(&addr)), with the macros of lwIP ---- */
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(ipaddr) ip4_addr1_16(ipaddr), ip4_addr2_16(ipaddr), ip4_addr3_16(ipaddr), ip4_addr4_16(ipaddr)

/* ---- esp_timer.h, esp_system.h ---- */
int64_t esp_timer_get_time(void); /* microseconds since start */
void esp_restart(void) __attribute__((noreturn));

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

/* ---- esp_random.h: true random numbers or none. On the board they come from the chip's TRNG (trng.c, with its health
 * check); without one the program stops, it does not make do with something weaker: the bytes are salts and keys. ---- */
void esp_fill_random(void *buf, size_t len);
uint32_t esp_random(void);

/* ---- soc/soc_caps.h: what the chip of an ESP32 has and this one does not ---- */
#define SOC_TEMP_SENSOR_SUPPORTED 0

/* ---- esp_ota_ops.h, esp_app_desc.h: what "show ota" asks. There are no OTA partitions of ESP-IDF here (the upgrade goes
 * through /adas/_upgrade/... of the gateway), so no partition is ever given; the description of the program is. ---- */
typedef struct {
    const char *label;
    uint32_t address;
    uint32_t size;
} esp_partition_t;
typedef struct {
    char version[32];
    char date[16];
    char time[16];
    char idf_ver[32];
} esp_app_desc_t;
typedef enum {
    ESP_OTA_IMG_NEW = 0,
    ESP_OTA_IMG_PENDING_VERIFY = 1,
    ESP_OTA_IMG_VALID = 2,
    ESP_OTA_IMG_INVALID = 3,
    ESP_OTA_IMG_ABORTED = 4,
    ESP_OTA_IMG_UNDEFINED = -1
} esp_ota_img_states_t;
const esp_partition_t *esp_ota_get_running_partition(void);
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *start);
const esp_partition_t *esp_ota_get_last_invalid_partition(void);
esp_err_t esp_ota_get_state_partition(const esp_partition_t *p, esp_ota_img_states_t *state);
const esp_app_desc_t *esp_app_get_description(void);

/* ---- FreeRTOS critical sections of the ESP32: a mutex here ---- */
typedef struct {
    pthread_mutex_t m;
} portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {PTHREAD_MUTEX_INITIALIZER}
#define portENTER_CRITICAL(mux) pthread_mutex_lock(&(mux)->m)
#define portEXIT_CRITICAL(mux) pthread_mutex_unlock(&(mux)->m)

#define GPIO_NUM_MAX 64

/* ---- lwip/lwip_napt.h: the NAT and the port maps of ESP's lwIP. The lwIP of this SDK has no NAT engine. A TCP map is carried out by the
 * gateway itself, as a forward of the web server (dataserver.c: ds_tcpfwd_add: it listens on the address of e0 and connects to the client of the
 * hotspot); UDP has nothing like it, a UDP map is only kept in the table, and says so in the log. ---- */
#define IP_PORTMAP_MAX 32
uint8_t ip_portmap_add(uint8_t proto, uint32_t maddr, uint16_t mport, uint32_t daddr, uint16_t dport); /* 1: forwarding, 0: not */
uint8_t ip_portmap_remove(uint8_t proto, uint16_t mport);
void ip_napt_enable(uint32_t addr, int enable);
int ds_portmap_capable(uint8_t proto);               /* 1 when this image can forward this protocol (TCP: yes, with the web server of the gateway) */
int ds_portmap_forwarded(uint8_t proto, uint16_t mport, unsigned *accepted, unsigned *refused); /* 1 while the map is being forwarded */

/* ---- esp_wifi.h, the part for a station: this product has a hotspot and no uplink ---- */
typedef enum { WIFI_MODE_NULL = 0, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA } wifi_mode_t;
typedef enum {
    WIFI_AUTH_OPEN = 0,
    WIFI_AUTH_WEP,
    WIFI_AUTH_WPA_PSK,
    WIFI_AUTH_WPA2_PSK,
    WIFI_AUTH_WPA_WPA2_PSK,
    WIFI_AUTH_WPA2_ENTERPRISE,
    WIFI_AUTH_WPA3_PSK,
    WIFI_AUTH_WPA2_WPA3_PSK
} wifi_auth_mode_t;
typedef enum { WIFI_SCAN_TYPE_ACTIVE = 0, WIFI_SCAN_TYPE_PASSIVE } wifi_scan_type_t;
typedef struct {
    uint8_t bssid[6];
    uint8_t ssid[33];
    uint8_t primary;
    int8_t rssi;
    wifi_auth_mode_t authmode;
} wifi_ap_record_t;
typedef struct {
    uint8_t *ssid;
    uint8_t *bssid;
    uint8_t channel;
    bool show_hidden;
    wifi_scan_type_t scan_type;
} wifi_scan_config_t;
esp_err_t esp_wifi_get_mode(wifi_mode_t *mode);                 /* WIFI_MODE_AP once the hotspot interface exists */
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info);  /* not supported */
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block); /* not supported */
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number);           /* not supported */
esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records); /* not supported */
esp_err_t esp_wifi_connect(void);                               /* not supported */
esp_err_t esp_wifi_disconnect(void);                            /* not supported */
esp_err_t esp_wifi_get_max_tx_power(int8_t *power);             /* not supported */
esp_err_t esp_wifi_set_max_tx_power(int8_t power);              /* not supported */
esp_err_t esp_wifi_set_country_code(const char *country, bool ieee80211d_enabled); /* not supported */

/* ---- esp_chip_info.h, esp_flash.h, esp_system.h, esp_heap_caps.h: what "version" and "heap" ask ---- */
typedef enum {
    CHIP_ESP32 = 1, CHIP_ESP32S2 = 2, CHIP_ESP32C3 = 5, CHIP_ESP32S3 = 9, CHIP_ESP32C2 = 12, CHIP_ESP32C6 = 13,
    CHIP_ESP32H2 = 16, CHIP_ESP32C5 = 23, CHIP_D211 = 0x211
} esp_chip_model_t;
#define CHIP_FEATURE_EMB_FLASH (1U << 0)
#define CHIP_FEATURE_WIFI_BGN (1U << 1)
#define CHIP_FEATURE_BLE (1U << 4)
#define CHIP_FEATURE_BT (1U << 5)
typedef struct {
    esp_chip_model_t model;
    uint32_t features;
    uint16_t revision;
    uint8_t cores;
} esp_chip_info_t;
void esp_chip_info(esp_chip_info_t *info);
esp_err_t esp_flash_get_size(void *chip, uint32_t *size); /* not known: ESP_ERR_NOT_SUPPORTED and 0 */
const char *esp_get_idf_version(void);                    /* "RT-Thread" */
#define MALLOC_CAP_DEFAULT 0
uint32_t heap_caps_get_minimum_free_size(uint32_t caps);  /* the least that was free since the start */
esp_err_t esp_wifi_restore(void);                          /* nothing of the Wi-Fi driver to put back: not supported */
#define DS_HAS_SLEEP 0    /* deep and light sleep of an ESP32 */
#define DS_HAS_ESP_PING 0 /* the ping sessions of ESP-IDF; msh has its own ping */

/* ---- esp_system.h, esp_netif.h: the free heap, a function run inside the lwIP core, and the address parser ---- */
uint32_t esp_get_free_heap_size(void); /* the heap of RT-Thread: total - used; 0 on the host */
typedef esp_err_t (*esp_netif_callback_fn)(void *ctx);
esp_err_t esp_netif_tcpip_exec(esp_netif_callback_fn fn, void *ctx); /* with the lock of the lwIP core held */
uint32_t esp_ip4addr_aton(const char *addr); /* "a.b.c.d" as lwIP holds it (network byte order); 0xffffffff if it is none */

/* what newlib keeps back under _POSIX_C_SOURCE=1 (the flags of the SDK) although its library has them: without these
 * declarations a call is taken for a function that returns int, and on a 64-bit chip a pointer is cut in half */
char *strdup(const char *s);
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
size_t ds_strlcpy(char *dst, const char *src, size_t size);
#define strlcpy ds_strlcpy

/* ---- the uplink (e0) has its address: what the main program of esp32_nat_router did on GOT_IP. Sets my_ip to the address of e0 and carries out
 * the port maps of the table (apply_portmap_tab). 0 = done, -1 = e0 has no address yet. ---- */
int ds_router_uplink_up(void);

/* ---- the hotspot is up: what the main program of esp32_nat_router does when its access point has an address ---- */
/* Takes the netif of the hotspot (w0), sets wifiAP, my_ap_ip and ap_connect, and puts the packet hooks on the netif when
 * they are built in (the ACLs, the capture, the counters). 0 = done, -1 = the interface has no address yet: try again. */
int ds_router_ap_up(void);

/* What app_main of esp32_nat_router did for the modules of this package before anything ran: the settings are read from the store
 * (log level, host name, port maps, fixed DHCP addresses, firewall rules, per-client counters) and the capture and the syslog client are
 * initialised. Calls only what is built in; once. Call it before ds_router_ap_up and before the commands are used. */
void ds_router_boot(void);

/* The address that lwIP has for this MAC on the interface of the hotspot, from its ARP table (a phone that has joined has talked to the board by then), or 0.
 * The DHCP server of the hotspot is the one of the SDK and the gateway does not see its leases; this is how the address of a client is found. Network byte order. */
uint32_t ds_arp_ip_of_mac(const uint8_t *mac);

/* ---- for the host tests: what the board would give ---- */
void ds_compat_test_set_netif(const char *key, struct netif *n);
void ds_compat_test_set_stations(const wifi_sta_info_t *s, int n);
int ds_compat_test_gpio_last(gpio_num_t pin); /* last level written, -1 = never */

#ifdef __cplusplus
}
#endif

#endif
