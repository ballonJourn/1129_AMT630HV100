#ifndef NETMON_H
#define NETMON_H

#include <stdint.h>

#define NETMON_MAX_IF  6

typedef struct {
    char     name[8];
    uint8_t  ip[4];
    uint8_t  up;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    uint32_t rx_pkts;
    uint32_t tx_pkts;
    uint32_t rx_dropped;
    uint32_t tx_errors;
} netmon_if_t;

typedef struct {
    uint8_t  stats;
    uint32_t ip_drop, ip_rterr, ip_chkerr, ip_lenerr, ip_memerr;
    uint32_t link_drop, link_memerr, link_chkerr, link_lenerr;
    uint32_t pbuf_err, pbuf_used, pbuf_max;
    uint32_t inpkt_err, inpkt_used, inpkt_max;
    uint32_t pbuf_pool_size;
    uint32_t inpkt_pool_size;
    uint32_t mbox_size;
} netmon_lwip_t;

typedef int (*netmon_snapshot_fn)(netmon_if_t *out, int max);
typedef int64_t (*netmon_forwarded_fn)(void);
typedef void (*netmon_lwip_fn)(netmon_lwip_t *out);

#ifdef DATASERVER_RTTHREAD
int     netmon_hook_all(void);
int     netmon_snapshot(netmon_if_t *out, int max);
int64_t netmon_ip_forwarded(void);
void    netmon_lwip(netmon_lwip_t *out);
#endif

#endif
