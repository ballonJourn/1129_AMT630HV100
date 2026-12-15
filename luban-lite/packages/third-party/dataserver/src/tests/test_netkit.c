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
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "netif/ethernet.h"
#include "client_stats.h"
#include "lwip/etharp.h"
#include "router_config.h"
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
        ds_compat_test_set_netif("WIFI_AP_DEF", NULL); /* it points at a variable that is gone after this block */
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

/* ================================================================ the hooks on the hotspot interface */
extern esp_netif_t *wifiAP;
static struct netif g_ap;
static int g_in_seen, g_out_seen;
static uint8_t g_seen[128];

static err_t spy_input(struct pbuf *p, struct netif *n)
{
    (void)n;
    g_in_seen++;
    memset(g_seen, 0, sizeof(g_seen));
    pbuf_copy_partial(p, g_seen, p->tot_len < sizeof(g_seen) ? p->tot_len : sizeof(g_seen), 0);
    pbuf_free(p);
    return ERR_OK;
}

static err_t spy_output(struct netif *n, struct pbuf *p)
{
    (void)n;
    (void)p;
    g_out_seen++;
    return ERR_OK;
}

static err_t ap_init(struct netif *n)
{
    n->name[0] = 'w';
    n->name[1] = '0';
    n->linkoutput = spy_output;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

/* a SYN with the option MSS, from a client with this source MAC */
static struct pbuf *syn(const uint8_t mac[6], int mss, uint16_t checksum)
{
    uint8_t f[14 + 20 + 24];
    struct pbuf *p;

    memset(f, 0, sizeof(f));
    memcpy(f + 6, mac, 6);
    f[12] = 0x08;
    f[14] = 0x45;
    f[14 + 3] = 44;
    f[14 + 9] = 6;
    f[14 + 12] = 192; f[14 + 13] = 168; f[14 + 14] = 169; f[14 + 15] = 2;
    f[14 + 16] = 192; f[14 + 17] = 168; f[14 + 18] = 1; f[14 + 19] = 2;
    f[34 + 12] = 6 << 4;
    f[34 + 13] = 0x02;
    f[34 + 16] = (uint8_t)(checksum >> 8);
    f[34 + 17] = (uint8_t)checksum;
    f[34 + 20] = 2;
    f[34 + 21] = 4;
    f[34 + 22] = (uint8_t)(mss >> 8);
    f[34 + 23] = (uint8_t)mss;
    p = pbuf_alloc(PBUF_RAW, sizeof(f), PBUF_RAM);
    memcpy(p->payload, f, sizeof(f));
    return p;
}

static uint16_t rfc1624(uint16_t hc, uint16_t old_m, uint16_t new_m)
{
    uint32_t sum = (uint16_t)~hc;

    sum += (uint16_t)~old_m;
    sum += new_m;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return (uint16_t)~sum;
}

static uint32_t ip_of_text(const char *s)
{
    unsigned a, b, c, d;
    uint8_t v[4];
    uint32_t r;

    sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d);
    v[0] = (uint8_t)a; v[1] = (uint8_t)b; v[2] = (uint8_t)c; v[3] = (uint8_t)d;
    memcpy(&r, v, 4);
    return r;
}

static void test_hooks(void)
{
    ip4_addr_t ip, mask, gw;
    const uint8_t phone[4] = {192, 168, 169, 2}, module[4] = {192, 168, 1, 2};
    const uint8_t mac[6] = {2, 0, 0, 0, 7, 7}, nomac[6] = {2, 0, 0, 0, 8, 8};
    uint32_t net, nm, m32 = 0xffffffffu, any = 0, ipm;
    struct pbuf *p;
    client_stats_entry_t st[CLIENT_STATS_MAX];
    int n, in0;
    err_t (*hooked_in)(struct pbuf *, struct netif *);

    acl_init();
    IP4_ADDR(&ip, 192, 168, 169, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw, 0, 0, 0, 0);
    netif_add(&g_ap, &ip, &mask, &gw, NULL, ap_init, spy_input);
    netif_set_up(&g_ap);

    CHECK(ds_router_ap_up() == -1, "no netif behind the key yet: not up");
    ds_compat_test_set_netif("WIFI_AP_DEF", &g_ap);
    CHECK(ds_router_ap_up() == 0, "the hotspot interface has an address: up");
    CHECK(ap_connect && my_ap_ip == ip.addr && wifiAP != NULL, "ap_connect, my_ap_ip and wifiAP are set");
    CHECK(g_ap.input != spy_input && g_ap.linkoutput != spy_output, "the input and the output of the interface are hooked");
    hooked_in = g_ap.input;

    /* the packets of the clients meet the rules of ACL_TO_AP */
    acl_parse_ip("192.168.169.0/24", &net, &nm);
    acl_parse_ip("192.168.1.2", &ipm, &m32);
    CHECK(acl_add(ACL_TO_AP, net, nm, ipm, m32, ACL_PROTO_TCP, 0, 23, ACL_DENY), "a rule: TCP to port 23 of the module is refused");
    in0 = g_in_seen;
    p = packet(phone, module, ACL_PROTO_TCP, 4000, 23);
    CHECK(hooked_in(p, &g_ap) == ERR_OK && g_in_seen == in0, "a packet the rule refuses never reaches the interface");
    p = packet(phone, module, ACL_PROTO_TCP, 4000, 80);
    CHECK(hooked_in(p, &g_ap) == ERR_OK && g_in_seen == in0 + 1, "one that no rule refuses does");
    CHECK(acl_get_stats(ACL_TO_AP)->packets_denied == 1, "and the refusal is counted");
    acl_clear(ACL_TO_AP);

    /* the TCP option MSS of a SYN is clamped, the checksum follows (RFC 1624) */
    ap_mss_clamp = 1200;
    in0 = g_in_seen;
    p = syn(mac, 1460, 0x1234);
    hooked_in(p, &g_ap);
    CHECK(g_in_seen == in0 + 1 && ((g_seen[56] << 8) | g_seen[57]) == 1200, "MSS 1460 becomes 1200 (%d)", (g_seen[56] << 8) | g_seen[57]);
    CHECK(((g_seen[50] << 8) | g_seen[51]) == rfc1624(0x1234, 1460, 1200), "and the checksum is updated: 0x%02x%02x", g_seen[50], g_seen[51]);
    p = syn(mac, 1000, 0x1234);
    hooked_in(p, &g_ap);
    CHECK(((g_seen[56] << 8) | g_seen[57]) == 1000 && g_seen[50] == 0x12 && g_seen[51] == 0x34, "an MSS under the limit stays as it is");
    ap_mss_clamp = 0;
    p = syn(mac, 1460, 0x1234);
    hooked_in(p, &g_ap);
    CHECK(((g_seen[56] << 8) | g_seen[57]) == 1460, "no limit set: untouched");

    /* the bytes of a client are counted, in and out */
    client_stats_enabled = true;
    client_stats_on_connect(mac);
    p = syn(mac, 1460, 0);
    hooked_in(p, &g_ap);
    p = syn(nomac, 1460, 0);
    hooked_in(p, &g_ap);
    n = client_stats_get_all(st, CLIENT_STATS_MAX);
    CHECK(n == 1 && memcmp(st[0].mac, mac, 6) == 0 && st[0].bytes_received == 58 && st[0].packets_received == 1,
          "the client that connected is counted, a stranger is not (%d entries, %u bytes)", n, n ? (unsigned)st[0].bytes_received : 0);
    {
        uint8_t f[58];

        memset(f, 0, sizeof(f));
        memcpy(f, mac, 6);
        f[12] = 0x08;
        f[14] = 0x45;
        p = pbuf_alloc(PBUF_RAW, sizeof(f), PBUF_RAM);
        memcpy(p->payload, f, sizeof(f));
        g_out_seen = 0;
        CHECK(g_ap.linkoutput(&g_ap, p) == ERR_OK && g_out_seen == 1, "a frame to the client goes out");
        pbuf_free(p);
        n = client_stats_get_all(st, CLIENT_STATS_MAX);
        CHECK(n == 1 && st[0].bytes_sent == 58 && st[0].packets_sent == 1, "and is counted as sent (%u)", n ? (unsigned)st[0].bytes_sent : 0);
    }

    /* the packets to the clients meet ACL_FROM_AP */
    acl_add(ACL_FROM_AP, any, any, net, nm, ACL_PROTO_UDP, 0, 5000, ACL_DENY);
    p = packet(module, phone, ACL_PROTO_UDP, 1, 5000);
    g_out_seen = 0;
    CHECK(g_ap.linkoutput(&g_ap, p) == ERR_OK && g_out_seen == 0, "a frame the rule refuses is not sent");
    pbuf_free(p);
    p = packet(module, phone, ACL_PROTO_UDP, 1, 5001);
    CHECK(g_ap.linkoutput(&g_ap, p) == ERR_OK && g_out_seen == 1, "another one is");
    pbuf_free(p);
    acl_clear(ACL_FROM_AP);
    client_stats_enabled = false;

    /* the address of a client of the hotspot, from the ARP table of lwIP */
    {
        const uint8_t phone_mac[6] = {2, 0, 0, 0, 3, 3}, other_mac[6] = {2, 0, 0, 0, 3, 4};
        struct eth_addr eth;
        ip4_addr_t pip;

        memcpy(eth.addr, phone_mac, 6);
        pip.addr = ip_of_text("192.168.169.77");
        CHECK(ds_arp_ip_of_mac(phone_mac) == 0, "a MAC that lwIP has not met has no address");
        CHECK(etharp_add_static_entry(&pip, &eth) == ERR_OK, "a neighbour on the hotspot interface");
        CHECK(ds_arp_ip_of_mac(phone_mac) == pip.addr, "its address is found by its MAC");
        CHECK(ds_arp_ip_of_mac(other_mac) == 0 && ds_arp_ip_of_mac(NULL) == 0, "another MAC, and no MAC, find nothing");
        etharp_remove_static_entry(&pip);
        CHECK(ds_arp_ip_of_mac(phone_mac) == 0, "and when the entry is gone the address is gone");
    }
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
        test_hooks();
    }
    printf("test_netkit: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
