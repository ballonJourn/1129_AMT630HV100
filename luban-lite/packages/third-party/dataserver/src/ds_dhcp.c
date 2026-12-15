/* ds_dhcp.c: the DHCP server of the cable side (e0): a PC plugged into the cable gets an address and the route to
 * the hotspot network without a line of setting, and no default gateway (the board has no uplink). The server
 * itself is dhcpserver.c, taken over from esp32_nat_router. Not from the original repository. */
#include "ds_dhcp.h"

#include <string.h>

#include "dhcpserver.h"
#include "dhcpserver_options.h"
#include "ds_compat.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"

#if LWIP_TCPIP_CORE_LOCKING && !NO_SYS
#include "lwip/tcpip.h"
#endif

#define OPT_MAX 24

static struct {
    struct netif *netif;
    uint8_t opt[OPT_MAX];
    int len;
} g_dhcp;

int ds_dhcp_classless_route(uint8_t *out, size_t cap, uint32_t net, int width, uint32_t gw)
{
    int octets = (width + 7) / 8;
    int body = 1 + octets + 4;
    const uint8_t *n = (const uint8_t *)&net;
    const uint8_t *g = (const uint8_t *)&gw;

    if (width < 0 || width > 32 || cap < (size_t)(2 + body))
        return -1;
    out[0] = 121;
    out[1] = (uint8_t)body;
    out[2] = (uint8_t)width;
    memcpy(out + 3, n, (size_t)octets);
    memcpy(out + 3 + octets, g, 4);
    return 2 + body;
}

/* called by dhcpserver.c after the options of an offer or an acknowledgement, before the end mark */
void ds_dhcps_post_opts(struct netif *netif, int state, u8_t **pp_opts)
{
    if (netif == NULL || netif != g_dhcp.netif || g_dhcp.len == 0)
        return;
    if (state != DHCP_OFFER && state != DHCP_ACK)
        return;
    memcpy(*pp_opts, g_dhcp.opt, (size_t)g_dhcp.len);
    *pp_opts += g_dhcp.len;
}

static int width_of(uint32_t mask_nbo)
{
    uint32_t m = lwip_ntohl(mask_nbo);
    int w = 0;

    while (m & 0x80000000u) {
        w++;
        m <<= 1;
    }
    return m == 0 ? w : -1; /* -1: not a mask of leading ones */
}

int ds_dhcp_start(struct netif *netif, const ds_dhcp_cfg_t *cfg)
{
    ip4_addr_t start, end, rnet, rmask;
    dhcps_lease_t lease;
    dhcps_offer_t none = OFFER_START;
    dhcps_time_t lease_time;
    ip4_addr_t mask;
    dhcps_t *d;
    err_t err;
    int w;

    if (netif == NULL || cfg == NULL || !ip4addr_aton(cfg->pool_start, &start) || !ip4addr_aton(cfg->pool_end, &end) ||
        cfg->lease_min == 0)
        return ERR_ARG;
    g_dhcp.len = 0;
    /* no route_net: the board does not forward, there is no network behind it to tell the clients of */
    if (cfg->route_net != NULL && cfg->route_net[0] != '\0') {
        if (!ip4addr_aton(cfg->route_net, &rnet) || cfg->route_mask == NULL || !ip4addr_aton(cfg->route_mask, &rmask))
            return ERR_ARG;
        w = width_of(rmask.addr);
        if (w < 0)
            return ERR_ARG;
        g_dhcp.len = ds_dhcp_classless_route(g_dhcp.opt, sizeof(g_dhcp.opt), rnet.addr, w, netif_ip4_addr(netif)->addr);
        if (g_dhcp.len < 0) {
            g_dhcp.len = 0;
            return ERR_ARG;
        }
    }
    d = dhcps_new();
    if (d == NULL)
        return ERR_MEM;
    memset(&lease, 0, sizeof(lease));
    lease.enable = true;
    lease.start_ip = start;
    lease.end_ip = end;
    lease_time = cfg->lease_min;
    mask = *netif_ip4_netmask(netif);
    dhcps_set_option_info(d, REQUESTED_IP_ADDRESS, &lease, sizeof(lease));
    dhcps_set_option_info(d, ROUTER_SOLICITATION_ADDRESS, &none, sizeof(none));
    dhcps_set_option_info(d, DOMAIN_NAME_SERVER, &none, sizeof(none));
    dhcps_set_option_info(d, IP_ADDRESS_LEASE_TIME, &lease_time, sizeof(lease_time));
    dhcps_set_option_info(d, SUBNET_MASK, &mask, sizeof(mask));
    g_dhcp.netif = netif;
#if LWIP_TCPIP_CORE_LOCKING && !NO_SYS
    LOCK_TCPIP_CORE();
#endif
    err = dhcps_start(d, netif, *netif_ip4_addr(netif));
#if LWIP_TCPIP_CORE_LOCKING && !NO_SYS
    UNLOCK_TCPIP_CORE();
#endif
    if (err != ERR_OK) {
        dhcps_delete(d);
        g_dhcp.netif = NULL;
        g_dhcp.len = 0;
    }
    return (int)err;
}
