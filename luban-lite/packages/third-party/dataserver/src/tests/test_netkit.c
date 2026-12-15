/* Host test of the layer that stands in for ESP-IDF (ds_compat.c) and of the modules taken over from
 * esp32_nat_router that run on it: the ring buffer of the packet capture, the table of fixed DHCP addresses and the
 * firewall rules (ACL). The packets of the firewall are built by hand and given to acl_check_packet as lwIP buffers.
 * ./test_netkit            all of it
 * ./test_netkit nvs_write  then, in a new process with the same DS_NVS_FILE, ./test_netkit nvs_read */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "acl.h"
#include "dhcp_reservations.h"
#include "ds_compat.h"
#include "lwip/init.h"
#include "lwip/pbuf.h"
#include "pcap_ringbuf.h"
#include "wifi_config.h"

static int g_fail, g_checks;

unsigned sys_now(void)
{
    return (unsigned)(esp_timer_get_time() / 1000);
}

#define CHECK(cond, ...)                          \
    do {                                          \
        g_checks++;                               \
        if (!(cond)) {                            \
            g_fail++;                             \
            printf("FAIL line %d: ", __LINE__);   \
            printf(__VA_ARGS__);                  \
            printf("\n");                         \
        }                                         \
    } while (0)

static unsigned ms_since(int64_t t0_us)
{
    return (unsigned)((esp_timer_get_time() - t0_us) / 1000);
}

/* ================================================================ nvs */
static void nvs_write_phase(void)
{
    nvs_handle_t h;

    CHECK(nvs_flash_erase() == ESP_OK && nvs_flash_init() == ESP_OK, "the store is emptied");
    CHECK(nvs_open("persist", NVS_READWRITE, &h) == ESP_OK, "open");
    CHECK(nvs_set_u8(h, "a8", 200) == ESP_OK && nvs_set_u16(h, "a16", 60000) == ESP_OK &&
              nvs_set_u32(h, "a32", 4000000000u) == ESP_OK && nvs_set_i32(h, "ai", -123456) == ESP_OK &&
              nvs_set_str(h, "name", "ADAS_D211") == ESP_OK && nvs_set_blob(h, "blob", "\x01\x02\x00\x03", 4) == ESP_OK,
          "set of every type");
    CHECK(nvs_commit(h) == ESP_OK, "commit");
    nvs_close(h);
}

static void nvs_read_phase(void)
{
    nvs_handle_t h;
    uint8_t u8 = 0;
    uint16_t u16 = 0;
    uint32_t u32 = 0;
    int32_t i32 = 0;
    char s[32] = {0};
    size_t n = sizeof(s);
    uint8_t blob[8];
    size_t bn = sizeof(blob);

    CHECK(nvs_flash_init() == ESP_OK, "init in a new process");
    CHECK(nvs_open("persist", NVS_READONLY, &h) == ESP_OK, "open for reading");
    CHECK(nvs_get_u8(h, "a8", &u8) == ESP_OK && u8 == 200, "u8 came back (%u)", u8);
    CHECK(nvs_get_u16(h, "a16", &u16) == ESP_OK && u16 == 60000, "u16 came back (%u)", u16);
    CHECK(nvs_get_u32(h, "a32", &u32) == ESP_OK && u32 == 4000000000u, "u32 came back (%u)", u32);
    CHECK(nvs_get_i32(h, "ai", &i32) == ESP_OK && i32 == -123456, "i32 came back (%d)", i32);
    CHECK(nvs_get_str(h, "name", s, &n) == ESP_OK && strcmp(s, "ADAS_D211") == 0 && n == 10, "string came back (%s, %zu)", s, n);
    CHECK(nvs_get_blob(h, "blob", blob, &bn) == ESP_OK && bn == 4 && memcmp(blob, "\x01\x02\x00\x03", 4) == 0, "blob with a zero byte came back");
    nvs_close(h);
}

static void test_nvs(void)
{
    nvs_handle_t h, ro;
    uint8_t u8;
    uint32_t u32;
    char s[8];
    size_t n;

    nvs_flash_erase();
    CHECK(nvs_open("t", NVS_READWRITE, &h) == ESP_OK, "open");
    CHECK(nvs_get_u8(h, "none", &u8) == ESP_ERR_NVS_NOT_FOUND, "a key that is not there");
    nvs_set_u8(h, "k", 7);
    CHECK(nvs_get_u32(h, "k", &u32) == ESP_ERR_NVS_TYPE_MISMATCH, "a u8 is not read as u32");
    nvs_set_str(h, "str", "abcdefghij");
    n = 0;
    CHECK(nvs_get_str(h, "str", NULL, &n) == ESP_OK && n == 11, "asking for the length of a string: %zu", n);
    n = sizeof(s);
    CHECK(nvs_get_str(h, "str", s, &n) == ESP_ERR_NVS_INVALID_LENGTH && n == 11, "a buffer that is too small says how much is needed");
    nvs_set_u8(h, "k", 9);
    CHECK(nvs_get_u8(h, "k", &u8) == ESP_OK && u8 == 9, "a value is replaced");
    CHECK(nvs_set_u8(h, "0123456789abcdef", 1) == ESP_ERR_INVALID_ARG, "a key of 16 characters is refused");
    CHECK(nvs_open("t", NVS_READONLY, &ro) == ESP_OK && nvs_set_u8(ro, "k", 1) == ESP_ERR_NOT_SUPPORTED, "a read-only handle cannot write");
    nvs_close(ro);
    CHECK(nvs_erase_key(h, "k") == ESP_OK && nvs_get_u8(h, "k", &u8) == ESP_ERR_NVS_NOT_FOUND, "a key is erased");
    CHECK(nvs_erase_key(h, "k") == ESP_ERR_NVS_NOT_FOUND, "a key that is gone cannot be erased again");
    {
        nvs_handle_t other;

        nvs_open("other", NVS_READWRITE, &other);
        CHECK(nvs_get_str(other, "str", s, &(size_t){sizeof(s)}) == ESP_ERR_NVS_NOT_FOUND, "name spaces are apart");
        nvs_close(other);
    }
    CHECK(nvs_erase_all(h) == ESP_OK && nvs_get_str(h, "str", NULL, &n) == ESP_ERR_NVS_NOT_FOUND, "everything of a name space is erased");
    nvs_close(h);
    CHECK(nvs_commit(h) == ESP_ERR_INVALID_ARG, "a closed handle is refused");
}

/* ================================================================ semaphores, queues, log, stations, gpio */
static void *sender(void *arg)
{
    QueueHandle_t q = (QueueHandle_t)arg;
    int v = 42;

    usleep(60000);
    xQueueSend(q, &v, 0);
    return NULL;
}

static int g_hook_calls;
static char g_hook_line[400];

static int hook(const char *fmt, va_list ap)
{
    g_hook_calls++;
    return vsnprintf(g_hook_line, sizeof(g_hook_line), fmt, ap);
}

static void test_rtos_and_friends(void)
{
    SemaphoreHandle_t bin = xSemaphoreCreateBinary(), mtx = xSemaphoreCreateMutex();
    QueueHandle_t q = xQueueCreate(2, sizeof(int));
    int64_t t0;
    int v = 0, i;
    pthread_t th;
    vprintf_like_t old;
    wifi_sta_list_t list;
    wifi_sta_info_t st[2] = {{{1, 2, 3, 4, 5, 6}, -40}, {{6, 5, 4, 3, 2, 1}, -70}};

    t0 = esp_timer_get_time();
    CHECK(xSemaphoreTake(bin, pdMS_TO_TICKS(60)) == pdFALSE && ms_since(t0) >= 50 && ms_since(t0) < 400, "an empty semaphore times out after its time (%u ms)", ms_since(t0));
    xSemaphoreGive(bin);
    CHECK(xSemaphoreTake(bin, 0) == pdTRUE, "a given semaphore is taken at once");
    CHECK(xSemaphoreTake(mtx, 0) == pdTRUE && xSemaphoreTake(mtx, 0) == pdFALSE, "a mutex is held by one");
    xSemaphoreGive(mtx);
    CHECK(xSemaphoreTake(mtx, portMAX_DELAY) == pdTRUE, "and free again");

    CHECK(q != NULL && xQueueSend(q, &(int){1}, 0) == pdTRUE && xQueueSend(q, &(int){2}, 0) == pdTRUE, "two items go in");
    CHECK(xQueueSend(q, &(int){3}, 0) != pdTRUE, "a third does not (queue full)");
    CHECK(uxQueueMessagesWaiting(q) == 2, "two are waiting");
    CHECK(xQueueReceive(q, &v, 0) == pdTRUE && v == 1 && xQueueReceive(q, &v, 0) == pdTRUE && v == 2, "they come out in order");
    t0 = esp_timer_get_time();
    CHECK(xQueueReceive(q, &v, pdMS_TO_TICKS(40)) == pdFALSE && ms_since(t0) >= 30, "an empty queue times out");
    pthread_create(&th, NULL, sender, q);
    CHECK(xQueueReceive(q, &v, portMAX_DELAY) == pdTRUE && v == 42, "a blocked receive gets what another thread sends");
    pthread_join(th, NULL);
    vQueueDelete(q);
    vSemaphoreDelete(bin);
    vSemaphoreDelete(mtx);

    old = esp_log_set_vprintf(hook);
    CHECK(old != NULL, "the hook that was there is given back");
    ESP_LOGI("tag", "x=%d", 5);
    CHECK(g_hook_calls == 1 && strncmp(g_hook_line, "I (", 3) == 0 && strstr(g_hook_line, ") tag: x=5\n") != NULL, "a log line like ESP-IDF's: %s", g_hook_line);
    ESP_LOGE("e", "bad");
    CHECK(g_hook_line[0] == 'E', "level E");
    ESP_LOGD("d", "quiet");
    CHECK(g_hook_calls == 2, "debug lines are not written");
    esp_log_set_vprintf(old);

    ds_compat_test_set_stations(st, 2);
    CHECK(esp_wifi_ap_get_sta_list(&list) == ESP_OK && list.num == 2 && list.sta[1].mac[0] == 6 && list.sta[0].rssi == -40, "the stations of the hotspot");
    CHECK(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF") != NULL && esp_netif_get_handle_from_ifkey("ETH_DEF") != NULL &&
              esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == NULL, "w0 and e0 are known, there is no Wi-Fi uplink");
    {
        struct netif *fake = (struct netif *)(void *)&list;

        ds_compat_test_set_netif("WIFI_AP_DEF", fake);
        CHECK(esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) == fake, "the netif behind the handle");
    }
    CHECK(ds_compat_test_gpio_last(3) == -1, "a pin never written");
    gpio_set_level(3, 1);
    CHECK(ds_compat_test_gpio_last(3) == 1 && gpio_set_level(99, 1) == ESP_ERR_INVALID_ARG, "a pin is written, a pin that does not exist is refused");
    for (i = 0; i < 3; i++)
        vTaskDelay(1);
}

/* ================================================================ ring buffer of the packet capture */
static void test_ringbuf(void)
{
    uint8_t a[40], b[40], out[80], peek[8];
    size_t i, n;

    for (i = 0; i < 40; i++) {
        a[i] = (uint8_t)i;
        b[i] = (uint8_t)(100 + i);
    }
    CHECK(ringbuf_init() && ringbuf_alloc(64), "a ring buffer of 64 bytes");
    CHECK(ringbuf_total_size() == 64 && ringbuf_free_space() == 64, "it is empty");
    CHECK(ringbuf_write(a, 40) && ringbuf_available_bytes() == 40 && ringbuf_free_space() == 24, "40 bytes written");
    CHECK(!ringbuf_write(b, 40) && ringbuf_get_dropped_count() == 1, "40 more do not fit: dropped, counted");
    CHECK(ringbuf_peek(peek, 8) == 8 && peek[0] == 0 && peek[7] == 7 && ringbuf_available_bytes() == 40, "peek reads without taking");
    n = ringbuf_read(out, 30, 0);
    CHECK(n == 30 && out[0] == 0 && out[29] == 29, "30 bytes read in order (%zu)", n);
    CHECK(ringbuf_write(b, 40), "40 bytes now fit, across the end of the buffer");
    n = ringbuf_read(out, 80, 0);
    CHECK(n == 50, "the 10 left and the 40 new ones: %zu", n);
    CHECK(out[0] == 30 && out[9] == 39 && out[10] == 100 && out[49] == 139, "in order across the wrap");
    ringbuf_write(a, 10);
    ringbuf_skip(4);
    CHECK(ringbuf_available_bytes() == 6, "skip drops bytes (%zu)", ringbuf_available_bytes());
    ringbuf_reset();
    CHECK(ringbuf_available_bytes() == 0, "reset empties it");
    ringbuf_reset_dropped_count();
    CHECK(ringbuf_get_dropped_count() == 0, "the counter is reset");
    {
        int64_t t0;

        /* ringbuf_reset leaves the "data is ready" signal of the writes before it: the first read gives 0 at once */
        CHECK(ringbuf_read(out, 8, pdMS_TO_TICKS(40)) == 0, "the first read after a reset gives 0");
        t0 = esp_timer_get_time();
        CHECK(ringbuf_read(out, 8, pdMS_TO_TICKS(40)) == 0 && ms_since(t0) >= 30, "reading an empty buffer waits for its time and gives 0 (%u ms)", ms_since(t0));
    }
    ringbuf_free();
    CHECK(!ringbuf_write(a, 4), "after free nothing can be written");
}

/* ================================================================ fixed DHCP addresses */
static void test_reservations(void)
{
    const uint8_t m1[6] = {2, 0, 0, 0, 0, 1}, m2[6] = {2, 0, 0, 0, 0, 2}, m3[6] = {2, 0, 0, 0, 0, 3};
    uint32_t ip1, ip2;
    uint8_t octets1[4] = {192, 168, 169, 50}, octets2[4] = {192, 168, 169, 51};
    int i;
    nvs_handle_t h;
    size_t sz = 0;

    memcpy(&ip1, octets1, 4);
    memcpy(&ip2, octets2, 4);
    nvs_flash_erase();
    clear_all_dhcp_reservations();
    CHECK(lookup_dhcp_reservation(m1) == 0, "nothing reserved yet");
    CHECK(add_dhcp_reservation(m1, ip1, "pc1") == ESP_OK, "an address is reserved for a MAC");
    CHECK(lookup_dhcp_reservation(m1) == ip1, "and found by it");
    CHECK(is_ip_reserved_for_other(ip1, m2) && !is_ip_reserved_for_other(ip1, m1), "it is taken for everybody else, free for its owner");
    CHECK(!is_ip_reserved_for_other(ip2, m2), "an address nobody reserved is free");
    CHECK(add_dhcp_reservation(m2, ip2, "phone") == ESP_OK && lookup_dhcp_reservation(m2) == ip2, "a second one");
    CHECK(strcmp(lookup_device_name_by_mac(m1), "pc1") == 0, "the name by MAC");
    CHECK(del_dhcp_reservation(m1) == ESP_OK && lookup_dhcp_reservation(m1) == 0, "a reservation is deleted");
    CHECK(nvs_open("esp32_nat", NVS_READONLY, &h) == ESP_OK && nvs_get_blob(h, "dhcp_res", NULL, &sz) == ESP_OK && sz > 0, "it is saved in the settings store (%zu bytes)", sz);
    nvs_close(h);
    for (i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        uint8_t m[6] = {2, 0, 0, 0, 1, (uint8_t)i};
        uint32_t ip = ip1 + ((uint32_t)i << 24);

        add_dhcp_reservation(m, ip, "x");
    }
    CHECK(add_dhcp_reservation(m3, ip2, "one too many") != ESP_OK, "the table has MAX_DHCP_RESERVATIONS places and no more");
    CHECK(clear_all_dhcp_reservations() == ESP_OK && lookup_dhcp_reservation(m2) == 0, "all are cleared");
}

/* ================================================================ firewall */
static struct pbuf *packet(const uint8_t src[4], const uint8_t dst[4], int proto, int sport, int dport)
{
    uint8_t f[14 + 20 + 20];
    struct pbuf *p;

    memset(f, 0, sizeof(f));
    f[12] = 0x08;
    f[13] = 0x00;
    f[14] = 0x45;
    f[14 + 9] = (uint8_t)proto;
    memcpy(f + 14 + 12, src, 4);
    memcpy(f + 14 + 16, dst, 4);
    f[34] = (uint8_t)(sport >> 8);
    f[35] = (uint8_t)sport;
    f[36] = (uint8_t)(dport >> 8);
    f[37] = (uint8_t)dport;
    f[14 + 2] = 0;
    f[14 + 3] = 40;
    p = pbuf_alloc(PBUF_RAW, sizeof(f), PBUF_RAM);
    memcpy(p->payload, f, sizeof(f));
    return p;
}

static uint8_t verdict(uint8_t acl, const uint8_t s[4], const uint8_t d[4], int proto, int sp, int dp)
{
    struct pbuf *p = packet(s, d, proto, sp, dp);
    uint8_t r = acl_check_packet(acl, p);

    pbuf_free(p);
    return r;
}

static void test_acl(void)
{
    const uint8_t phone[4] = {192, 168, 169, 2}, other[4] = {192, 168, 169, 77}, module[4] = {192, 168, 1, 2}, outside[4] = {10, 1, 2, 3};
    uint32_t net, mask, ip_module, m32 = 0xffffffffu, any = 0;
    uint32_t s, m;
    char buf[32];
    acl_stats_t *st;
    int i;

    acl_init();
    CHECK(acl_is_empty(ACL_TO_AP) && acl_get_count(ACL_TO_AP) == 0, "no rules at the start");
    CHECK(verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == ACL_NO_MATCH, "no rule: allowed by default");

    CHECK(acl_parse_ip("192.168.169.0/24", &net, &mask) && mask == 0x00ffffffu, "a network is read: mask 0x%x", mask);
    CHECK(acl_parse_ip("192.168.1.2", &ip_module, &m) && m == 0xffffffffu, "a host is read as /32");
    CHECK(!acl_parse_ip("not an address", &s, &m) && !acl_parse_ip("192.168.1.2/33", &s, &m), "rubbish is refused");
    CHECK(strcmp(acl_format_ip(net, mask, buf, sizeof(buf)), "192.168.169.0/24") == 0, "and written back: %s", buf);
    for (i = 0; i < 4; i++)
        CHECK(acl_parse_name(acl_get_name((uint8_t)i)) == i, "the name of list %d is read back", i);

    /* the phones may open web and the telnet port of the module is refused, everything else of them is refused too */
    CHECK(acl_add(ACL_TO_AP, net, mask, ip_module, m32, ACL_PROTO_TCP, 0, 80, ACL_ALLOW), "rule 0: TCP to the module, port 80, allowed");
    CHECK(acl_add(ACL_TO_AP, net, mask, any, any, ACL_PROTO_IP, 0, 0, ACL_DENY | ACL_MONITOR), "rule 1: everything else of the hotspot network is refused, and captured");
    CHECK(acl_get_count(ACL_TO_AP) == 2 && !acl_is_empty(ACL_TO_AP), "two rules");
    CHECK(verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 80) == ACL_ALLOW, "TCP port 80 to the module goes through");
    CHECK(verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == (ACL_DENY | ACL_MONITOR), "port 23 is refused and marked for the capture");
    CHECK(verdict(ACL_TO_AP, phone, module, ACL_PROTO_UDP, 4000, 80) == (ACL_DENY | ACL_MONITOR), "UDP on port 80 does not match the TCP rule");
    CHECK(verdict(ACL_TO_AP, outside, module, ACL_PROTO_TCP, 4000, 23) == ACL_NO_MATCH, "a source outside the network matches nothing");
    CHECK(verdict(ACL_TO_AP, other, module, ACL_PROTO_TCP, 1, 80) == ACL_ALLOW, "any phone of the network");
    CHECK(verdict(ACL_FROM_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == ACL_NO_MATCH, "the other lists are apart");
    st = acl_get_stats(ACL_TO_AP);
    CHECK(st->packets_allowed == 2 && st->packets_denied == 2 && st->packets_nomatch == 2, "the counters: %u allowed, %u denied, %u no match", st->packets_allowed, st->packets_denied, st->packets_nomatch);
    CHECK(acl_get_rules(ACL_TO_AP)[0].hit_count == 2 && acl_get_rules(ACL_TO_AP)[1].hit_count == 2, "hits per rule");

    /* what is not an IPv4 frame is let through */
    {
        uint8_t arp[42] = {0};
        struct pbuf *p = pbuf_alloc(PBUF_RAW, sizeof(arp), PBUF_RAM);

        arp[12] = 0x08;
        arp[13] = 0x06;
        memcpy(p->payload, arp, sizeof(arp));
        CHECK(acl_check_packet(ACL_TO_AP, p) == ACL_NO_MATCH, "ARP is let through");
        pbuf_free(p);
        p = pbuf_alloc(PBUF_RAW, 10, PBUF_RAM);
        memset(p->payload, 0, 10);
        CHECK(acl_check_packet(ACL_TO_AP, p) == ACL_NO_MATCH, "a runt is let through");
        pbuf_free(p);
        CHECK(acl_check_packet(9, NULL) == ACL_NO_MATCH, "a list that does not exist, a packet that is not there");
    }

    /* the rules are kept in the settings store */
    CHECK(save_acl_rules() == ESP_OK, "the rules are saved");
    acl_clear(ACL_TO_AP);
    CHECK(acl_is_empty(ACL_TO_AP) && verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == ACL_NO_MATCH, "cleared");
    CHECK(load_acl_rules() == ESP_OK && acl_get_count(ACL_TO_AP) == 2, "and loaded again: %d rules", acl_get_count(ACL_TO_AP));
    CHECK(verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == (ACL_DENY | ACL_MONITOR), "with the same effect");
    CHECK(acl_delete(ACL_TO_AP, 1) && verdict(ACL_TO_AP, phone, module, ACL_PROTO_TCP, 4000, 23) == ACL_NO_MATCH, "deleting the refusing rule lets it through");
    CHECK(!acl_delete(ACL_TO_AP, 15 + 1), "a rule that cannot exist is not deleted");
    for (i = 0; i < 40; i++) {
        if (!acl_add(ACL_FROM_ESP, net, mask, any, any, 0, 0, 0, ACL_ALLOW))
            break;
    }
    CHECK(i > 0 && i < 40, "a list has a limit (%d rules)", i);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && strcmp(argv[1], "nvs_write") == 0) {
        nvs_write_phase();
    } else if (argc > 1 && strcmp(argv[1], "nvs_read") == 0) {
        nvs_read_phase();
    } else {
        lwip_init();
        test_nvs();
        test_rtos_and_friends();
        test_ringbuf();
        test_reservations();
        test_acl();
    }
    printf("test_netkit: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
