/* ds_router_state.c: the state that the main program of esp32_nat_router (esp32_nat_router.c) keeps in global
 * variables and that its other modules read, with the values of a router that has no uplink, no VPN and no LED
 * strip; and the store of its settings (get/set_config_param_blob) on top of the NVS of ds_compat.c.
 * Every definition is weak: when the main program, the console (cmd_router.c), the VPN or the LED strip are
 * taken over, their own definitions win and nothing here has to be changed. Not from the original repository. */
#include "ds_compat.h"
#include "router_config.h"
#include "wifi_config.h"
#include "vpn_config.h"
#include "led_strip_status.h"
#include "dhcp_reservations.h"
#include "portmap.h"
#include "remote_console.h"

#include <stdlib.h>
#include <string.h>

#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "client_stats.h"
#include "syslog_client.h"

/* netif_hooks.c and the rest of the modules without a licence statement are only there when they are built */
extern void init_ap_netif_hooks(void) __attribute__((weak));
extern esp_err_t get_config_param_int(char *name, int *param) __attribute__((weak));
extern esp_err_t get_config_param_str(char *name, char **param) __attribute__((weak));
extern esp_err_t get_portmap_tab(void) __attribute__((weak));
extern esp_err_t get_dhcp_reservations(void) __attribute__((weak));
extern esp_err_t load_acl_rules(void) __attribute__((weak));
extern void pcap_init(void) __attribute__((weak));
extern void load_log_level(void) __attribute__((weak));
extern esp_err_t apply_portmap_tab(void) __attribute__((weak));
extern bool client_stats_enabled __attribute__((weak));

#define WEAK __attribute__((weak))
#define DS_PARAM_NAMESPACE "esp32_nat"

/* ---- wifi_config.h ---- */
WEAK char *hostname; /* NULL or a string on the heap: set_hostname frees the old one */
WEAK bool ap_connect;          /* the hotspot is up and has clients to serve: set by whoever starts it */
WEAK uint16_t connect_count;  /* clients of the hotspot; netif_hooks.c counts them (resync_connect_count) */
WEAK uint32_t my_ap_ip;        /* the address of the hotspot, as lwIP holds it (network byte order) */
WEAK uint8_t ap_known_only;
WEAK esp_netif_t *wifiAP;
WEAK esp_netif_t *wifiSTA;     /* no Wi-Fi uplink here: stays NULL */

/* ---- dhcp_reservations.h: the table of fixed addresses by MAC (dhcp_manager.c fills and saves it) ---- */
WEAK struct dhcp_reservation_entry dhcp_reservations[MAX_DHCP_RESERVATIONS];

/* ---- router_config.h ---- */
WEAK int led_gpio = -1;        /* -1: no LED */
WEAK uint8_t led_lowactive;
WEAK uint8_t led_toggle;
WEAK int led_strip_gpio = -1;  /* -1: no LED strip */
WEAK uint8_t sta_ttl_override;
WEAK uint16_t ap_mss_clamp;
WEAK uint16_t ap_pmtu;
WEAK uint64_t sta_bytes_sent;
WEAK uint64_t sta_bytes_received;

/* ---- fixed DHCP addresses: none, unless dhcp_manager.c is built (then its definitions win) ---- */
WEAK uint32_t lookup_dhcp_reservation(const uint8_t *mac)
{
    (void)mac;
    return 0;
}

WEAK bool is_ip_reserved_for_other(uint32_t ip, const uint8_t *mac)
{
    (void)ip;
    (void)mac;
    return false;
}

/* the benches of the modules that have no lwIP core do not link the ARP table: there the address of a client is not found */
#pragma weak etharp_get_entry

typedef struct {
    const uint8_t *mac;
    struct netif *netif;
    uint32_t ip;
} arp_query_t;

/* runs with the lock of the lwIP core held (the table is changed by the stack) */
static esp_err_t arp_lookup(void *ctx)
{
    arp_query_t *q = (arp_query_t *)ctx;
    size_t i;

    if (etharp_get_entry == NULL)
        return ESP_OK;
    for (i = 0; i < ARP_TABLE_SIZE; i++) {
        ip4_addr_t *ip;
        struct netif *n;
        struct eth_addr *eth;

        if (etharp_get_entry(i, &ip, &n, &eth) && memcmp(eth->addr, q->mac, 6) == 0 && (q->netif == NULL || n == q->netif)) {
            q->ip = ip->addr;
            return ESP_OK;
        }
    }
    return ESP_OK;
}

uint32_t ds_arp_ip_of_mac(const uint8_t *mac)
{
    arp_query_t q;

    q.mac = mac;
    q.ip = 0;
    q.netif = esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF"));
    if (mac == NULL || esp_netif_tcpip_exec(arp_lookup, &q) != ESP_OK)
        return 0;
    return q.ip;
}

void ds_router_boot(void)
{
    static int done;
    int v = 0;

    if (done)
        return;
    done = 1;
    nvs_flash_init();
    if (load_log_level != NULL)
        load_log_level(); /* the level of the log first, so that what follows is written as it was set */
    if (get_config_param_str != NULL && hostname == NULL)
        (void)get_config_param_str("hostname", &hostname);
    if (get_portmap_tab != NULL)
        (void)get_portmap_tab();
    if (get_dhcp_reservations != NULL)
        (void)get_dhcp_reservations();
    if (load_acl_rules != NULL)
        (void)load_acl_rules(); /* it initialises the firewall first */
    if (get_config_param_int != NULL && &client_stats_enabled != NULL && get_config_param_int("cstats_en", &v) == ESP_OK)
        client_stats_enabled = v != 0;
    if (get_config_param_int != NULL) {
        /* the settings of app_main that the modules here read: the activity LED of the hotspot hooks, the clients that may join */
        if (get_config_param_int("led_gpio", &v) == ESP_OK)
            led_gpio = v;
        if (get_config_param_int("led_low", &v) == ESP_OK)
            led_lowactive = v != 0;
        if (get_config_param_int("ap_known_only", &v) == ESP_OK)
            ap_known_only = v != 0;
    }
    if (pcap_init != NULL)
        pcap_init();
    (void)syslog_init();
}

int ds_router_uplink_up(void)
{
    struct netif *n = esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("ETH_DEF"));

    if (n == NULL || ip4_addr_isany_val(*netif_ip4_addr(n)))
        return -1;
    my_ip = netif_ip4_addr(n)->addr;
    if (apply_portmap_tab != NULL)
        (void)apply_portmap_tab(); /* the maps of the table are carried out now that there is an address to listen on */
    return 0;
}

int ds_router_ap_up(void)
{
    esp_netif_t *h = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    struct netif *n = esp_netif_get_netif_impl(h);

    if (n == NULL || ip4_addr_isany_val(*netif_ip4_addr(n)))
        return -1;
    wifiAP = h;
    my_ap_ip = netif_ip4_addr(n)->addr;
    ap_connect = true;
    if (init_ap_netif_hooks != NULL)
        init_ap_netif_hooks();
    syslog_notify_connected(); /* a syslog server that is set can be looked up now */
    return 0;
}

/* ---- the Wi-Fi settings of the main program that the console shows and sets. There is no Wi-Fi uplink and no antenna switch
 * on this board; the hotspot is started by the SDK's own commands, so what is kept here is only what "show" prints. ---- */
WEAK char wifi_country_code[3];
WEAK char *ap_dns;
WEAK uint8_t ap_authmode;
WEAK int32_t eap_method;
WEAK int32_t ttls_phase2;
WEAK int32_t use_cert_bundle;
WEAK int32_t disable_time_check;
WEAK bool ap_disabled;
WEAK int antenna_gpio = -1;
WEAK int antenna_en_gpio = -1;
WEAK uint8_t antenna_state;
WEAK uint16_t reconnect_watchdog_s;
WEAK bool wifi_scan_active;
WEAK uint8_t ap_ssid_hidden;
WEAK uint8_t ap_nat_enabled;
WEAK uint32_t my_ip;

WEAK void ap_set_enabled(bool enabled)
{
    ESP_LOGE("ap", "the hotspot of this board is not started or stopped from here (wanted: %s)", enabled ? "on" : "off");
}

WEAK esp_err_t antenna_switch_set(int gpio, int state, int en_gpio)
{
    (void)gpio;
    (void)state;
    (void)en_gpio;
    return ESP_ERR_NOT_SUPPORTED;
}

/* ---- the table of port maps (portmap.c fills and saves it; nothing forwards, see ip_portmap_add) ---- */
WEAK struct portmap_table_entry portmap_tab[IP_PORTMAP_MAX];

/* ---- no WireGuard: the rest of the settings of vpn_config.h ---- */
WEAK char *vpn_private_key;
WEAK char *vpn_public_key;
WEAK char *vpn_preshared_key;
WEAK char *vpn_endpoint;
WEAK char *vpn_address;
WEAK char *vpn_netmask;
WEAK int32_t vpn_port = 51820;
WEAK int32_t vpn_mtu = 1280;
WEAK int32_t vpn_keepalive;
WEAK bool vpn_connected;
WEAK uint32_t vpn_tunnel_ip;

/* ---- the web UI of esp32_nat_router is not here: the gateway has its own, behind the zones of dataserver.c ---- */
WEAK uint8_t web_ui_get_bind(void)
{
    return 0;
}

WEAK void web_ui_set_bind(uint8_t bind)
{
    (void)bind;
    ESP_LOGE("web_ui", "the web UI of this board follows the zones of the gateway (DATASERVER_HTTP_ACL), not this setting");
}

/* ---- the SSH console is not taken over yet: every call says so ---- */
WEAK esp_err_t remote_console_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_enable(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_disable(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_set_port(uint16_t port)
{
    (void)port;
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_set_bind(uint8_t bind)
{
    (void)bind;
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_set_timeout(uint32_t timeout_sec)
{
    (void)timeout_sec;
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_kick(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_get_config(remote_console_config_t *config)
{
    if (config != NULL)
        memset(config, 0, sizeof(*config));
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK esp_err_t remote_console_get_status(remote_console_status_t *status)
{
    if (status != NULL)
        memset(status, 0, sizeof(*status));
    return ESP_ERR_NOT_SUPPORTED;
}

WEAK void remote_console_get_hostkey_fingerprint(char *out, size_t out_len)
{
    if (out != NULL && out_len > 0)
        out[0] = '\0';
}

WEAK bool remote_console_is_enabled(void)
{
    return false;
}

WEAK bool remote_console_session_active(void)
{
    return false;
}

WEAK bool remote_console_is_capturing(void)
{
    return false;
}

/* ---- the LED strip is not on this board ---- */
WEAK void led_strip_notify_traffic(void)
{
}

/* ---- vpn_config.h: no WireGuard in this package ---- */
WEAK int32_t vpn_enabled;
WEAK int32_t vpn_killswitch;
WEAK int32_t vpn_route_all;

WEAK bool vpn_is_connected(void)
{
    return false;
}

WEAK bool vpn_in_subnet(uint32_t ip)
{
    (void)ip;
    return false;
}

/* ---- settings: blobs in the NVS name space of the router ---- */
WEAK esp_err_t get_config_param_blob(char *name, uint8_t **blob, size_t blob_len)
{
    nvs_handle_t nvs;
    size_t len = 0;
    esp_err_t err = nvs_open(DS_PARAM_NAMESPACE, NVS_READONLY, &nvs);

    if (err != ESP_OK)
        return err;
    err = nvs_get_blob(nvs, name, NULL, &len);
    if (err == ESP_OK && len != blob_len)
        err = ESP_ERR_NVS_INVALID_LENGTH;
    if (err == ESP_OK) {
        *blob = (uint8_t *)malloc(len > 0 ? len : 1);
        if (*blob == NULL)
            err = ESP_ERR_NO_MEM;
        else
            err = nvs_get_blob(nvs, name, *blob, &len);
    }
    nvs_close(nvs);
    return err;
}

WEAK esp_err_t set_config_param_blob(const char *name, const void *data, size_t len)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(DS_PARAM_NAMESPACE, NVS_READWRITE, &nvs);

    if (err != ESP_OK)
        return err;
    err = nvs_set_blob(nvs, name, data, len);
    if (err == ESP_OK)
        err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}
