#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "dataserver.h"
#include "dsstat.h"

#ifdef DATASERVER_NETKIT
/* the modules of esp32_nat_router behind /api/router: what the board does when it starts (ds_router_boot) and when the hotspot has its
 * address (the address of the hotspot is cfg.relay_ap_ip; DS_TEST_STATIONS="aa:bb:cc:dd:ee:01=-40,..." makes up clients of the hotspot) */
#include "ds_compat.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "netif/ethernet.h"
#include "wifi_config.h"

unsigned sys_now(void)
{
    return (unsigned)(esp_timer_get_time() / 1000);
}

static err_t host_ap_output(struct netif *n, struct pbuf *p)
{
    (void)n;
    (void)p;
    return ERR_OK;
}

static err_t host_ap_init(struct netif *n)
{
    n->name[0] = 'w';
    n->name[1] = '0';
    n->output = etharp_output;
    n->linkoutput = host_ap_output;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    n->hwaddr[0] = 0x02;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

static void netkit_start(const char *ap_ip_default)
{
    static struct netif ap, eth;
    const char *ap_ip = getenv("DS_TEST_AP_IP") != NULL ? getenv("DS_TEST_AP_IP") : ap_ip_default; /* tests: the hotspot lies elsewhere */
    const char *uplink = getenv("DS_TEST_UPLINK_IP");                                              /* tests: e0 has this address */
    ip4_addr_t ip, mask, gw;
    unsigned o[4];

    const char *sta = getenv("DS_TEST_STATIONS");
    wifi_sta_info_t st[ESP_WIFI_MAX_CONN_NUM];
    int n = 0;

    lwip_init();
    ds_router_boot();
    /* the interface of the hotspot, as lwIP has it on the board: ds_router_ap_up takes the address and puts the hooks on it */
    sscanf(ap_ip, "%u.%u.%u.%u", &o[0], &o[1], &o[2], &o[3]);
    IP4_ADDR(&ip, o[0], o[1], o[2], o[3]);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw, 0, 0, 0, 0);
    netif_add(&ap, &ip, &mask, &gw, NULL, host_ap_init, ethernet_input);
    netif_set_up(&ap);
    ds_compat_test_set_netif("WIFI_AP_DEF", &ap);
    ds_router_ap_up();
    if (uplink != NULL) {
        sscanf(uplink, "%u.%u.%u.%u", &o[0], &o[1], &o[2], &o[3]);
        IP4_ADDR(&ip, o[0], o[1], o[2], o[3]);
        netif_add(&eth, &ip, &mask, &gw, NULL, host_ap_init, ethernet_input);
        eth.name[0] = 'e';
        netif_set_up(&eth);
        ds_compat_test_set_netif("ETH_DEF", &eth);
        ds_router_uplink_up(); /* the maps of the table are carried out */
    }
    while (sta != NULL && *sta != '\0' && n < ESP_WIFI_MAX_CONN_NUM) {
        unsigned m[6], a[4];
        int rssi = 0, used = 0, used2 = 0;

        if (sscanf(sta, "%2x:%2x:%2x:%2x:%2x:%2x=%d%n", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &rssi, &used) != 7)
            break;
        for (int i = 0; i < 6; i++)
            st[n].mac[i] = (uint8_t)m[i];
        st[n].rssi = (int8_t)rssi;
        sta += used;
        if (*sta == '@' && sscanf(sta + 1, "%u.%u.%u.%u%n", &a[0], &a[1], &a[2], &a[3], &used2) == 4) { /* "@address": ARP knows it */
            ip4_addr_t nip;
            struct eth_addr eth;

            IP4_ADDR(&nip, a[0], a[1], a[2], a[3]);
            for (int i = 0; i < 6; i++)
                eth.addr[i] = (uint8_t)m[i];
            etharp_add_static_entry(&nip, &eth);
            sta += 1 + used2;
        }
        n++;
        if (*sta == ',')
            sta++;
    }
    ds_compat_test_set_stations(st, n);
}
#endif

static int proc_snapshot(netmon_if_t *out, int max)
{
    FILE *f = fopen("/proc/net/dev", "r");
    char line[512];
    int n = 0;

    if (f == NULL)
        return 0;
    while (n < max && fgets(line, sizeof(line), f)) {
        char *colon = strchr(line, ':'), *name = line;
        unsigned long long v[16];
        if (colon == NULL)
            continue;
        *colon = '\0';
        while (*name == ' ')
            name++;
        if (sscanf(colon + 1, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11]) != 12)
            continue;
        memset(&out[n], 0, sizeof(out[n]));
        {
            size_t k;
            for (k = 0; k + 1 < sizeof(out[n].name) && name[k]; k++)
                out[n].name[k] = name[k];
        }
        if (strcmp(name, "lo") == 0) {
            out[n].ip[0] = 127; out[n].ip[3] = 1;
        }
        out[n].up = 1;
        out[n].rx_bytes = (uint32_t)v[0];
        out[n].rx_pkts  = (uint32_t)v[1];
        out[n].tx_bytes = (uint32_t)v[8];
        out[n].tx_pkts  = (uint32_t)v[9];
        out[n].rx_dropped = (uint32_t)v[3];
        out[n].tx_errors  = (uint32_t)(v[10] + v[11]);
        n++;
    }
    fclose(f);
    return n;
}

static void sim_lwip(netmon_lwip_t *o)
{
    memset(o, 0, sizeof(*o));
    o->stats = 1;
    o->ip_drop = 11; o->ip_rterr = 12; o->ip_chkerr = 13; o->ip_lenerr = 14; o->ip_memerr = 15;
    o->link_drop = 21; o->link_memerr = 22; o->link_chkerr = 23; o->link_lenerr = 24;
    o->pbuf_err = 31; o->pbuf_used = 32; o->pbuf_max = 33;
    o->inpkt_err = 41; o->inpkt_used = 42; o->inpkt_max = 43;
    o->pbuf_pool_size = 64; o->inpkt_pool_size = 128; o->mbox_size = 8;
}

#ifdef HEAP4
void *__real_malloc(size_t n);
void __real_free(void *p);

void *__wrap_malloc(size_t n)
{
    unsigned char *r = (unsigned char *)__real_malloc(n + 16);

    if (r == NULL)
        return NULL;
    *(size_t *)r = n;
    return r + 12;
}

void __wrap_free(void *p)
{
    if (p != NULL)
        __real_free((unsigned char *)p - 12);
}

void *__wrap_calloc(size_t a, size_t b)
{
    void *p = __wrap_malloc(a * b);

    if (p != NULL)
        memset(p, 0, a * b);
    return p;
}

void *__wrap_realloc(void *p, size_t n)
{
    void *q;
    size_t old;

    if (p == NULL)
        return __wrap_malloc(n);
    old = *(size_t *)((unsigned char *)p - 12);
    q = __wrap_malloc(n);
    if (q != NULL) {
        memcpy(q, p, old < n ? old : n);
        __wrap_free(p);
    }
    return q;
}
#endif

static void host_reboot(void)
{
    printf("REBOOT\n");
    fflush(stdout);
}

static void *rate_load(void *arg)
{
    unsigned per_tick = (unsigned)(uintptr_t)arg / 100u;
    unsigned i;

    for (;;) {
        for (i = 0; i < per_tick; i++)
            dataserver_rate_allow(1500);
        usleep(10000);
    }
    return NULL;
}

int main(int argc, char **argv)
{
    int sim = 0, relay = 0;
    unsigned rate_mbit = 0, load_pps = 0;
    dataserver_config_t cfg;
    int i, stat_port = 0;
    const char *ap_pass = NULL;

    dataserver_default_config(&cfg);
    cfg.root = ".";
    snprintf(cfg.relay.ssid, sizeof(cfg.relay.ssid), "ADAS_HOST");
    snprintf(cfg.relay.eth_ip, sizeof(cfg.relay.eth_ip), "192.168.1.1");
    snprintf(cfg.relay.eth_mask, sizeof(cfg.relay.eth_mask), "255.255.255.0");
    cfg.relay_ap_ip = "192.168.169.1";
    cfg.relay_ap_mask = "255.255.255.0";
    cfg.http_reboot = host_reboot;
    for (i = 1; i < argc; i += 2) {
        if (strcmp(argv[i], "-L") == 0) { sim = 1; i--; continue; }
        if (strcmp(argv[i], "-R") == 0) { relay = 1; i--; continue; }
        if (i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", argv[i]); return 2; }
        if (strcmp(argv[i], "-p") == 0)      cfg.port = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-s") == 0) cfg.thread_pool_size = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-q") == 0) cfg.queue_size = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-b") == 0) cfg.block_size = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-r") == 0) cfg.root = argv[i + 1];
        else if (strcmp(argv[i], "-S") == 0) stat_port = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-H") == 0) cfg.http_port = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-A") == 0) cfg.http_acl = argv[i + 1];
        else if (strcmp(argv[i], "-T") == 0) cfg.http_threads = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-C") == 0) cfg.http_config_file = argv[i + 1];
        else if (strcmp(argv[i], "-M") == 0) rate_mbit = (unsigned)atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-F") == 0) load_pps = (unsigned)atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-P") == 0) cfg.http_auth_file = argv[i + 1];
        else if (strcmp(argv[i], "-U") == 0) cfg.http_auth_user = argv[i + 1];
        else if (strcmp(argv[i], "-W") == 0) cfg.http_auth_password = argv[i + 1];
        else if (strcmp(argv[i], "-V") == 0) cfg.http_log_level = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-K") == 0) ap_pass = argv[i + 1];
        else if (strcmp(argv[i], "-Z") == 0) cfg.http_zones = argv[i + 1];
        else if (strcmp(argv[i], "-N") == 0) cfg.relay_upload_max = atoll(argv[i + 1]);
        else if (strcmp(argv[i], "-Y") == 0) cfg.relay_auth = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-G") == 0) cfg.relay_upload_hash = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-J") == 0) cfg.upgrade_commit_path = argv[i + 1];
        else if (strcmp(argv[i], "-X") == 0) cfg.tcp_relay_rules = argv[i + 1];
        else if (strcmp(argv[i], "-B") == 0) cfg.tcp_relay_max = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-E") == 0) cfg.tcp_relay_idle_s = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-D") == 0) cfg.tcp_relay_door_s = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "-O") == 0) {
            char *colon = strchr(argv[i + 1], ':');

            if (colon != NULL) {
                *colon = '\0';
                cfg.adas_addr = argv[i + 1];
                cfg.adas_port = atoi(colon + 1);
            }
        }
        else {
            fprintf(stderr, "usage: %s -p port -s pool -q queue -b block [-r root] [-S stats_port] [-H http_port] [-A acl] [-T http_threads] [-C config_file] [-M rate_mbit] [-F offered_pps] [-P passwd_file] [-U user] [-W password] [-V log_level] [-K ap_password] [-Z lan_cidr,ap_cidr] [-O adas_addr:port] [-N upload_max_bytes] [-Y 1] [-G 1] [-J commit_path] [-X lport>mport,...] [-B max] [-E idle_s] [-D door_s] [-L] [-R]\n", argv[0]);
            return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
#ifdef DATASERVER_NETKIT
    netkit_start(cfg.relay_ap_ip);
#endif
    if (relay) {
        if (cfg.http_port <= 0 || dataserver_http_start(&cfg, 0) != 0)
            return 1;
    } else if (dataserver_start(&cfg) != 0) {
        return 1;
    }
    if (stat_port > 0 && dsstat_start(stat_port, proc_snapshot, NULL, sim ? sim_lwip : NULL) != 0)
        return 1;
    dataserver_rate_set(rate_mbit);
    if (load_pps > 0) {
        pthread_t lt;

        pthread_create(&lt, NULL, rate_load, (void *)(uintptr_t)load_pps);
    }
    if (ap_pass != NULL)
        fprintf(stderr, "[host] hotspot password rc=%d\n", dataserver_set_ap_password(ap_pass));
    printf("READY %d\n", cfg.port);
    fflush(stdout);
    for (;;)
        pause();
    return 0;
}
