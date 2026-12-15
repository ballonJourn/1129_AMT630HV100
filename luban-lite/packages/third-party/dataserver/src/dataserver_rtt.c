#ifdef DATASERVER_RTTHREAD

#include <rtthread.h>
#include <string.h>
#include "dataserver.h"
#ifdef DATASERVER_NETKIT
#include <pthread.h>
#include "ds_compat.h"
#include "ds_console.h"
#ifdef DATASERVER_NETKIT_UNLICENSED
#include "cmd_router.h"
#include "cmd_system.h"
#endif
#endif
#ifdef DATASERVER_HTTP
#include <lwip/ip_addr.h>
#include <lwip/inet.h>
#include <netdev.h>
#include "msh.h"
#endif
#include "dsstat.h"
#include "netmon.h"
#ifdef DATASERVER_TRNG
#include "trng.h"
/* the SDK's entropy source for mbedtls (ports/src/tls_hardware.c); only for "dataserver rng" to show it */
extern int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen) __attribute__((weak));
#endif

#ifndef DATASERVER_PORT
#define DATASERVER_PORT          9000
#endif
#ifndef DATASERVER_POOL_SIZE
#define DATASERVER_POOL_SIZE     2
#endif
#ifndef DATASERVER_QUEUE_SIZE
#define DATASERVER_QUEUE_SIZE    16
#endif
#ifndef DATASERVER_BLOCK_SIZE
#define DATASERVER_BLOCK_SIZE    4096
#endif
#ifndef DATASERVER_ROOT
#define DATASERVER_ROOT          "/data/adas"
#endif
#ifndef DATASERVER_THREAD_STACK
#define DATASERVER_THREAD_STACK  8192
#endif
#ifndef DATASERVER_STAT_PORT
#define DATASERVER_STAT_PORT     9001
#endif
#ifndef DATASERVER_HTTP_PORT
#define DATASERVER_HTTP_PORT     8080
#endif
#ifndef DATASERVER_RELAY_UPLOAD_MAX_KB
#define DATASERVER_RELAY_UPLOAD_MAX_KB 0
#endif
#ifdef DATASERVER_RELAY_UPLOAD_HASH
#define DATASERVER_RELAY_UPLOAD_HASH_ON 1
#else
#define DATASERVER_RELAY_UPLOAD_HASH_ON 0
#endif
#ifndef DATASERVER_PORTMAP_TCP_MAX
#define DATASERVER_PORTMAP_TCP_MAX 4
#endif
#ifndef DATASERVER_TCP_RELAY_RULES
#define DATASERVER_TCP_RELAY_RULES ""
#endif
#ifndef DATASERVER_TCP_RELAY_MAX
#define DATASERVER_TCP_RELAY_MAX 4
#endif
#ifndef DATASERVER_TCP_RELAY_IDLE_S
#define DATASERVER_TCP_RELAY_IDLE_S 60
#endif
#ifndef DATASERVER_TCP_RELAY_DOOR_S
#define DATASERVER_TCP_RELAY_DOOR_S 120
#endif
#ifndef DATASERVER_UPGRADE_COMMIT_PATH
#define DATASERVER_UPGRADE_COMMIT_PATH "upgrade/commit"
#endif
#ifdef DATASERVER_RELAY_AUTH
#define DATASERVER_RELAY_AUTH_ON 1
#else
#define DATASERVER_RELAY_AUTH_ON 0
#endif
#ifndef DATASERVER_ADAS_ADDR
#define DATASERVER_ADAS_ADDR ""
#endif
#ifndef DATASERVER_ADAS_PORT
#define DATASERVER_ADAS_PORT 8000
#endif
#ifndef DATASERVER_AP_PASSWORD
#define DATASERVER_AP_PASSWORD ""
#endif
#ifndef DATASERVER_HTTP_LOG_LEVEL
#define DATASERVER_HTTP_LOG_LEVEL 1
#endif
#ifndef DATASERVER_HTTP_THREADS
#define DATASERVER_HTTP_THREADS  2
#endif

#ifdef DATASERVER_HTTP
static volatile int s_relay_boot_started;

static void relay_reboot(void)
{
    rt_thread_mdelay(500);
    rt_hw_cpu_reset();
}

static void dataserver_fill_web(dataserver_config_t *c)
{
    c->http_port = DATASERVER_HTTP_PORT;
    c->http_threads = DATASERVER_HTTP_THREADS;
    c->http_acl = DATASERVER_HTTP_ACL;
    c->http_auth_file = DATASERVER_AUTH_FILE;
    c->http_auth_user = DATASERVER_AUTH_USER;
    c->http_auth_realm = DATASERVER_AUTH_REALM;
    c->http_auth_password = DATASERVER_AUTH_PASSWORD;
    c->http_config_file = DATASERVER_CONFIG_FILE;
    c->http_zones = "auto";
    c->adas_addr = DATASERVER_ADAS_ADDR;
    c->adas_port = DATASERVER_ADAS_PORT;
    c->relay_upload_max = (long long)DATASERVER_RELAY_UPLOAD_MAX_KB * 1024;
    c->relay_auth = DATASERVER_RELAY_AUTH_ON;
    c->relay_upload_hash = DATASERVER_RELAY_UPLOAD_HASH_ON;
    c->upgrade_commit_path = DATASERVER_UPGRADE_COMMIT_PATH;
    c->tcp_relay_rules = DATASERVER_TCP_RELAY_RULES;
    c->tcp_relay_max = DATASERVER_TCP_RELAY_MAX;
    c->tcp_relay_idle_s = DATASERVER_TCP_RELAY_IDLE_S;
    c->tcp_relay_door_s = DATASERVER_TCP_RELAY_DOOR_S;
    c->portmap_tcp_max = DATASERVER_PORTMAP_TCP_MAX;
    c->http_log_level = DATASERVER_HTTP_LOG_LEVEL;
    c->http_reboot = relay_reboot;
    c->relay_ap_mask = "255.255.255.0";
#ifdef DHCPD_SERVER_IP
    c->relay_ap_ip = DHCPD_SERVER_IP;
#else
    c->relay_ap_ip = "192.168.169.1";
#endif
    rt_snprintf(c->relay.ssid, sizeof(c->relay.ssid), "%s", DATASERVER_AP_SSID);
    rt_snprintf(c->relay.password, sizeof(c->relay.password), "%s", DATASERVER_AP_PASSWORD);
    c->relay.channel = DATASERVER_AP_CHANNEL;
    c->relay.rate_mbit = DATASERVER_RATE_MBIT;
#ifdef AIC_DEV_GMAC0_IPADDR
    rt_snprintf(c->relay.eth_ip, sizeof(c->relay.eth_ip), "%s", AIC_DEV_GMAC0_IPADDR);
    rt_snprintf(c->relay.eth_mask, sizeof(c->relay.eth_mask), "%s", AIC_DEV_GMAC0_NETMASK);
#else
    rt_snprintf(c->relay.eth_ip, sizeof(c->relay.eth_ip), "192.168.1.1");
    rt_snprintf(c->relay.eth_mask, sizeof(c->relay.eth_mask), "255.255.255.0");
#endif
}

static void relay_apply_eth(const dataserver_relay_config_t *c)
{
    struct netdev *nd = netdev_get_by_name("e0");
    ip_addr_t ip, mask;

    if (nd == RT_NULL)
    {
        rt_kprintf("relay: e0 not found, address %s not applied\n", c->eth_ip);
        return;
    }
    if (!ip4addr_aton(c->eth_ip, ip_2_ip4(&ip)) || !ip4addr_aton(c->eth_mask, ip_2_ip4(&mask)))
        return;
    if (ip_addr_cmp(&nd->ip_addr, &ip) && ip_addr_cmp(&nd->netmask, &mask))
        return;
    netdev_set_ipaddr(nd, &ip);
    netdev_set_netmask(nd, &mask);
    netdev_set_gw(nd, &ip);
    rt_kprintf("relay: e0 %s/%s\n", c->eth_ip, c->eth_mask);
}

#ifdef DATASERVER_E0_DHCP
#include "ds_dhcp.h"

/* the DHCP server of the cable side: the pool and the route to the hotspot network, for a /24 on e0 */
static void relay_e0_dhcp(const dataserver_relay_config_t *c)
{
    struct netdev *nd = netdev_get_by_name("e0");
    ip4_addr_t ip, mask, ap;
    ds_dhcp_cfg_t d;
    char s1[16], s2[16];
    const uint8_t *b;
#ifdef RT_LWIP_IP_FORWARD
    char net[16];
    const uint8_t *a;
#endif
    int r;
#ifdef DHCPD_SERVER_IP
    const char *ap_ip = DHCPD_SERVER_IP;
#else
    const char *ap_ip = "192.168.169.1";
#endif

    if (nd == RT_NULL || nd->user_data == RT_NULL)
    {
        rt_kprintf("relay: e0 not found, no DHCP server there\n");
        return;
    }
    if (!ip4addr_aton(c->eth_ip, &ip) || !ip4addr_aton(c->eth_mask, &mask) || !ip4addr_aton(ap_ip, &ap) ||
        ip4_addr_get_u32(&mask) != PP_HTONL(0xffffff00UL))
    {
        rt_kprintf("relay: the DHCP server of e0 is made for a /24 (e0 is %s/%s)\n", c->eth_ip, c->eth_mask);
        return;
    }
    b = (const uint8_t *)&ip.addr;
    rt_snprintf(s1, sizeof(s1), "%d.%d.%d.%d", b[0], b[1], b[2], DATASERVER_E0_DHCP_POOL_START);
    rt_snprintf(s2, sizeof(s2), "%d.%d.%d.%d", b[0], b[1], b[2], DATASERVER_E0_DHCP_POOL_END);
    d.pool_start = s1;
    d.pool_end = s2;
#ifdef RT_LWIP_IP_FORWARD
    a = (const uint8_t *)&ap.addr;
    rt_snprintf(net, sizeof(net), "%d.%d.%d.0", a[0], a[1], a[2]);
    d.route_net = net;
    d.route_mask = "255.255.255.0";
#else
    /* the board does not forward: there is nothing behind it to tell the PC of, and no gateway and no DNS either */
    d.route_net = RT_NULL;
    d.route_mask = RT_NULL;
#endif
    d.lease_min = DATASERVER_E0_DHCP_LEASE_MIN;
    r = ds_dhcp_start((struct netif *)nd->user_data, &d);
    rt_kprintf("relay: DHCP server on e0 %s - %s (address only, no gateway, no DNS): %s (%d)\n", s1, s2,
               r == 0 ? "started" : "NOT started", r);
}
#endif

static void relay_boot_entry(void *arg)
{
    dataserver_config_t web;
    dataserver_relay_config_t c;
    char cmd[220];

    (void)arg;
#ifdef DATASERVER_NETKIT
    ds_router_boot(); /* the settings of the modules from the store, the capture and the syslog client started */
#endif
    memset(&web, 0, sizeof(web));
    dataserver_fill_web(&web);
    if (dataserver_relay_config_init(&web) != 0 || dataserver_relay_config_get(&c) != 0)
    {
        rt_kprintf("relay: settings unavailable, hotspot not started\n");
        return;
    }
    relay_apply_eth(&c);
#ifdef DATASERVER_NETKIT
    /* e0 has its address: the port maps of the table are carried out (TCP: the gateway listens on the address of e0) */
    if (ds_router_uplink_up() != 0)
        rt_kprintf("relay: e0 has no address, the port maps wait\n");
#endif
#ifdef DATASERVER_E0_DHCP
    relay_e0_dhcp(&c);
#endif
    rt_thread_mdelay(DATASERVER_AP_DELAY_MS);
    if (c.channel > 0)
        rt_snprintf(cmd, sizeof(cmd), "wifi ap \"%s\" \"%s\" %d", c.ssid, c.password, c.channel);
    else
        rt_snprintf(cmd, sizeof(cmd), "wifi ap \"%s\" \"%s\"", c.ssid, c.password);
    msh_exec(cmd, rt_strlen(cmd));
#ifdef DATASERVER_NETKIT
    /* the hotspot gets its address a moment after the command: then the modules next to the gateway are told */
    {
        int tries;

        for (tries = 0; tries < 40; tries++)
        {
            if (ds_router_ap_up() == 0)
            {
                rt_kprintf("relay: hotspot interface is up, modules told\n");
                break;
            }
            rt_thread_mdelay(500);
        }
        if (tries == 40)
            rt_kprintf("relay: hotspot interface has no address after 20 s, modules not told\n");
    }
#endif
}

static void relay_boot(void)
{
    rt_thread_t t;

    if (s_relay_boot_started)
        return;
    s_relay_boot_started = 1;
    t = rt_thread_create("dsrelay", relay_boot_entry, RT_NULL, 8192, 21, 10);
    if (t == RT_NULL || rt_thread_startup(t) != RT_EOK)
        s_relay_boot_started = 0;
}
#endif

static int dataserver_service_running(void)
{
#ifdef DATASERVER_FILE_SERVER
    if (!dataserver_running())
        return 0;
#endif
#if DATASERVER_STAT_PORT > 0
    if (!dsstat_running())
        return 0;
#endif
#ifdef DATASERVER_HTTP
    if (!dataserver_http_running())
        return 0;
#endif
    return 1;
}

#if defined(DATASERVER_HTTP) && !defined(DATASERVER_FILE_SERVER)
static volatile int s_http_boot_active;

static int dataserver_http_start_once(void)
{
    dataserver_config_t web;

    if (dataserver_http_running())
        return 0;
    memset(&web, 0, sizeof(web));
    dataserver_fill_web(&web);
    return dataserver_http_start(&web, 0);
}

static void dataserver_http_boot_entry(void *arg)
{
    int tries;

    (void)arg;
    for (tries = 0; tries < 60; tries++)
    {
        if (dataserver_http_start_once() == 0)
            break;
        rt_thread_mdelay(1000);
    }
    if (!dataserver_http_running())
        rt_kprintf("dataserver: http port %d not started\n", DATASERVER_HTTP_PORT);
    s_http_boot_active = 0;
}

static void dataserver_http_boot(void)
{
    rt_thread_t t;

    if (s_http_boot_active || dataserver_http_running())
        return;
    s_http_boot_active = 1;
    t = rt_thread_create("dsweb", dataserver_http_boot_entry, RT_NULL, 4096, 20, 10);
    if (t == RT_NULL || rt_thread_startup(t) != RT_EOK)
        s_http_boot_active = 0;
}
#endif

static int dataserver_start_services(int background)
{
    (void)background;
#if defined(DATASERVER_HTTP) && defined(DATASERVER_FILE_SERVER)
    if (background)
        relay_boot();
#endif
#ifdef DATASERVER_FILE_SERVER
    if (!dataserver_running())
    {
        dataserver_config_t cfg;

        dataserver_default_config(&cfg);
        cfg.port = DATASERVER_PORT;
        cfg.thread_pool_size = DATASERVER_POOL_SIZE;
        cfg.queue_size = DATASERVER_QUEUE_SIZE;
        cfg.block_size = DATASERVER_BLOCK_SIZE;
        cfg.root = DATASERVER_ROOT;
        cfg.thread_stack = DATASERVER_THREAD_STACK;
#ifdef DATASERVER_HTTP
        dataserver_fill_web(&cfg);
#endif
        if (dataserver_start(&cfg) != 0)
            return -1;
    }
#endif
#if DATASERVER_STAT_PORT > 0
    netmon_hook_all();
    if (dsstat_start(DATASERVER_STAT_PORT, netmon_snapshot, netmon_ip_forwarded, netmon_lwip) != 0)
    {
        rt_kprintf("dataserver: stats port %d not started\n", DATASERVER_STAT_PORT);
        return -1;
    }
#endif
#if defined(DATASERVER_HTTP) && !defined(DATASERVER_FILE_SERVER)
    if (background)
    {
        relay_boot();
        dataserver_http_boot();
    }
    else if (s_http_boot_active)
    {
        rt_kprintf("dataserver: http start in progress\n");
    }
    else if (dataserver_http_start_once() != 0)
    {
        rt_kprintf("dataserver: http port %d not started\n", DATASERVER_HTTP_PORT);
        return -1;
    }
#endif
    return 0;
}

static int dataserver_autostart(void)
{
    return dataserver_start_services(1);
}

#ifdef DATASERVER_AUTOSTART
INIT_APP_EXPORT(dataserver_autostart);
#endif

static int dataserver(int argc, char **argv)
{
#ifdef DATASERVER_FILE_SERVER
    dataserver_stats_t st;
#endif

    if (argc >= 2 && strcmp(argv[1], "start") == 0) {
        if (dataserver_service_running())
            rt_kprintf("dataserver: already running\n");
        else if (dataserver_start_services(0) != 0)
            rt_kprintf("dataserver: start failed\n");
        else
            rt_kprintf("dataserver: started\n");
        return 0;
    }
#ifdef DATASERVER_HTTP
    if (argc >= 3 && strcmp(argv[1], "passwd") == 0) {
        if (dataserver_set_password(argv[2]) != 0)
            rt_kprintf("dataserver: password rejected (8..63 printable characters, no ':', web login must be set up)\n");
        else
            rt_kprintf("dataserver: password changed\n");
        return 0;
    }
#endif
#ifdef DATASERVER_TRNG
    if (argc >= 2 && strcmp(argv[1], "rng") == 0) {
        unsigned char b[32], w[16];
        size_t i, wl = 0;

        if (ds_trng_read(b, sizeof(b)) != 0) {
            rt_kprintf("dataserver: the hardware random number generator gave no usable bytes\n");
        } else {
            rt_kprintf("hardware TRNG : ");
            for (i = 0; i < sizeof(b); i++)
                rt_kprintf("%02x", b[i]);
            rt_kprintf("\n");
        }
        if (mbedtls_hardware_poll != NULL && mbedtls_hardware_poll(NULL, w, sizeof(w), &wl) == 0) {
            rt_kprintf("mbedtls source: ");
            for (i = 0; i < wl && i < sizeof(w); i++)
                rt_kprintf("%02x", w[i]);
            rt_kprintf("  (C library rand(): a predictable generator, not for keys)\n");
        }
        return 0;
    }
#endif
    if (argc >= 3 && strcmp(argv[1], "wifipasswd") == 0) {
        int r = dataserver_set_ap_password(argv[2]);

        if (r == -1)
            rt_kprintf("dataserver: hotspot password rejected (8..63 printable characters, no quote or backslash)\n");
        else if (r != 0)
            rt_kprintf("dataserver: hotspot settings unavailable or not writable\n");
        else
            rt_kprintf("dataserver: hotspot password saved, it applies after a reboot\n");
        return 0;
    }
#ifdef DATASERVER_HTTP
    if (argc >= 3 && strcmp(argv[1], "wifichan") == 0) {
        const char *q = argv[2];
        int ch = 0, r, ok = (*q != '\0');

        for (; *q != '\0' && ok; q++) {
            if (*q < '0' || *q > '9' || ch > 1000)
                ok = 0;
            else
                ch = ch * 10 + (*q - '0');
        }
        r = ok ? dataserver_set_ap_channel(ch) : -1;
        if (r == -1)
            rt_kprintf("dataserver: channel rejected (0 = default 2.4 GHz, 1..13 = 2.4 GHz, 36 40 44 48 149 153 157 161 165 = 5 GHz)\n");
        else if (r != 0)
            rt_kprintf("dataserver: hotspot settings unavailable or not writable\n");
        else
            rt_kprintf("dataserver: hotspot channel %d saved, it applies after a reboot\n", ch);
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "adas") == 0) {
        int port = -1, r;

        if (argc >= 4) {
            const char *q = argv[3];

            port = 0;
            if (*q == '\0')
                port = -2;
            for (; *q != '\0' && port >= 0; q++) {
                if (*q < '0' || *q > '9' || port > 6553)
                    port = -2;
                else
                    port = port * 10 + (*q - '0');
            }
            if (port > 65535)
                port = -2;
        }
        if (port == -2)
            r = -1;
        else
            r = dataserver_set_adas(argv[2], port);
        if (r == -1)
            rt_kprintf("dataserver: module address rejected (an address of the subnet of e0, not e0 itself; PORT 0..65535; \"off\" switches the relay off)\n");
        else if (r != 0)
            rt_kprintf("dataserver: settings unavailable or not writable\n");
        else
            rt_kprintf("dataserver: ADAS module saved, it applies after a reboot\n");
        return 0;
    }
#endif
    if (argc >= 2 && strcmp(argv[1], "status") != 0) {
        rt_kprintf("usage: dataserver [status|start|passwd NEW|wifipasswd NEW|wifichan N|adas ADDR [PORT]|adas off|rng]\n");
        return 0;
    }
#ifdef DATASERVER_HTTP
    rt_kprintf("dataserver: http %s, port %d, %d threads\n",
               dataserver_http_running() ? "running" : "stopped",
               DATASERVER_HTTP_PORT, DATASERVER_HTTP_THREADS);
#endif
#ifdef DATASERVER_FILE_SERVER
    dataserver_get_stats(&st);
    rt_kprintf("dataserver: %s, port %d, root %s, %d workers, block %d\n",
               dataserver_running() ? "running" : "stopped", DATASERVER_PORT,
               DATASERVER_ROOT, DATASERVER_POOL_SIZE, DATASERVER_BLOCK_SIZE);
    rt_kprintf("  connections %u, directories sent %u, files sent %u, rejected %u\n",
               (unsigned)st.connections, (unsigned)st.requests_done,
               (unsigned)st.files_sent, (unsigned)st.rejected);
    rt_kprintf("  queued files %u, %u KB sent\n",
               (unsigned)st.queued, (unsigned)(st.bytes_sent / 1024));
#else
    rt_kprintf("dataserver: file server not built, the board relays /adas/ requests only\n");
#endif
#ifdef DATASERVER_HTTP
    {
        dataserver_relay_config_t rc;

        if (dataserver_relay_config_get(&rc) == 0)
        {
            rt_kprintf("  relay: hotspot \"%s\" channel %d (%s), rate limit %u Mbit/s (routed traffic only), e0 %s/%s\n",
                       rc.ssid, rc.channel, rc.channel == 0 ? "driver default, 2.4 GHz" : (rc.channel >= 36 ? "5 GHz" : "2.4 GHz"),
                       rc.rate_mbit, rc.eth_ip, rc.eth_mask);
            if (rc.adas_addr[0] != '\0' && rc.adas_port > 0)
                rt_kprintf("  ADAS module: %s:%d (set with: dataserver adas ADDR [PORT], applies after a reboot)\n",
                           rc.adas_addr, rc.adas_port);
            else
                rt_kprintf("  ADAS module: not set, /adas/ is off (set it: dataserver adas ADDR [PORT], then reboot)\n");
        }
    }
#endif
    rt_kprintf("  stats endpoint: %s, port %d\n",
               dsstat_running() ? "running" : "off", DATASERVER_STAT_PORT);
    return 0;
}
MSH_CMD_EXPORT(dataserver, dataServer status/start (stats port, file server if built));

#ifdef DATASERVER_NETKIT
/* "router <command> ...": the console commands of esp32_nat_router (acl, syslog, pcap, dhcp_reserve, portmap, show ...).
 * msh of this SDK cannot take a command while the program runs and has only 8 KB of stack, 80 characters a line and 10 words:
 * the commands register in a table (ds_console.c) and are run here, in a thread with a stack of their own. */
typedef struct
{
    int argc;
    char **argv;
    int rc;
} router_job_t;

static void *router_thread(void *arg)
{
    router_job_t *j = (router_job_t *)arg;

    j->rc = ds_console_exec(j->argc, j->argv);
    return NULL;
}

static int router_cmd(int argc, char **argv)
{
    static int ready;
    router_job_t job;
    pthread_t t;
    pthread_attr_t attr;

    if (!ready)
    {
        ready = 1;
#ifdef DATASERVER_NETKIT_UNLICENSED
        register_router();
        register_system();
#endif
    }
    if (argc < 2 || strcmp(argv[1], "help") == 0)
    {
        if (ds_console_count() == 0)
            rt_kprintf("router: no commands in this image (DATASERVER_NETKIT_UNLICENSED is off)\n");
        else
        {
            rt_kprintf("usage: router <command> [arguments]   (router help <command>)\n");
            ds_console_help(argc > 2 ? argv[2] : NULL);
        }
        return 0;
    }
    job.argc = argc - 1;
    job.argv = argv + 1;
    job.rc = -1;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 16384);
    if (pthread_create(&t, &attr, router_thread, &job) == 0)
        pthread_join(t, NULL);
    else
        job.rc = ds_console_exec(job.argc, job.argv); /* no thread: on the stack of msh, as it is */
    pthread_attr_destroy(&attr);
    if (job.rc == -1)
        rt_kprintf("router: no command \"%s\" (router help)\n", argv[1]);
    return job.rc;
}
MSH_CMD_EXPORT_ALIAS(router_cmd, router, console commands of the gateway modules: router help);
#endif

#endif
