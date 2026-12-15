/* ds_dhcp.h: the DHCP server of the cable side (e0) of the gateway. Not from the original repository. */
#ifndef DS_DHCP_H
#define DS_DHCP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct netif;

typedef struct {
    const char *pool_start;  /* "192.168.1.100": the first address that is given out */
    const char *pool_end;    /* "192.168.1.150" */
    const char *route_net;   /* "192.168.169.0": the network behind the board that the clients are told of ... NULL or "" = none */
    const char *route_mask;  /* "255.255.255.0" ... (RFC 3442 option 121, through the address of the board) */
    unsigned lease_min;      /* minutes */
} ds_dhcp_cfg_t;

/* Option 121 (classless static route, RFC 3442) for one route through gw: option code, length, then the width
 * of the mask, the significant octets of the network and the four of the gateway. Addresses as lwIP holds them
 * (network byte order). Returns the number of bytes written, or -1. */
int ds_dhcp_classless_route(uint8_t *out, size_t cap, uint32_t net, int width, uint32_t gw);

/* Starts the server on this interface: gives out the pool, no default gateway and no DNS (the board has no
 * uplink: a default route to it would take all the traffic of the client into a dead end), and tells the clients
 * the route. Returns an lwIP err_t (0 = ok), for instance ERR_USE if another server holds port 67. Call it
 * under the lock of the lwIP core. */
int ds_dhcp_start(struct netif *netif, const ds_dhcp_cfg_t *cfg);

#ifdef __cplusplus
}
#endif

#endif
