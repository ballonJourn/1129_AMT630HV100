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

#include <stdlib.h>
#include <string.h>

#include "lwip/netif.h"

/* netif_hooks.c is only there when the modules without a licence statement are built */
extern void init_ap_netif_hooks(void) __attribute__((weak));

#define WEAK __attribute__((weak))
#define DS_PARAM_NAMESPACE "esp32_nat"

/* ---- wifi_config.h ---- */
static char ds_default_hostname[] = "d211-adas";
WEAK char *hostname = ds_default_hostname; /* the name in the header of a syslog line; the main program sets its own */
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
    return 0;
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
