/* Host test of the DHCP server of the cable side (dhcpserver.c, ds_dhcp.c) on the core of lwIP 2.1.2:
 * the frames of a client are built by hand and given to the interface, what the server sends out is read from the
 * frame it hands to the driver. The clock of lwIP is the variable g_now. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "dhcp_reservations.h"
#include "ds_dhcp.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "netif/ethernet.h"

static unsigned g_now;
static int g_fail, g_checks;

u32_t sys_now(void)
{
    return g_now;
}

#define CHECK(cond, ...)                                  \
    do {                                                  \
        g_checks++;                                       \
        if (!(cond)) {                                    \
            g_fail++;                                     \
            printf("FAIL line %d: ", __LINE__);           \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

/* ---- what the driver gets ---- */
static uint8_t g_out[8][1600];
static int g_outlen[8], g_nout;

static err_t link_out(struct netif *n, struct pbuf *p)
{
    (void)n;
    if (g_nout < 8) {
        pbuf_copy_partial(p, g_out[g_nout], p->tot_len, 0);
        g_outlen[g_nout++] = p->tot_len;
    }
    return ERR_OK;
}

static err_t nif_init(struct netif *n)
{
    n->name[0] = 'e';
    n->name[1] = '0';
    n->output = etharp_output;
    n->linkoutput = link_out;
    n->mtu = 1500;
    n->hwaddr_len = 6;
    n->hwaddr[0] = 0x02;
    n->hwaddr[5] = (u8_t)(unsigned long)n->state;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

/* ---- a DHCP frame from a client ---- */
static int build(uint8_t *f, const uint8_t mac[6], int type, uint32_t xid, const uint8_t *req_ip, const uint8_t *server)
{
    uint8_t *p = f, *udp, *bootp, *o;
    int len;

    memset(f, 0, 600);
    memset(p, 0xff, 6);
    memcpy(p + 6, mac, 6);
    p[12] = 0x08;
    p[13] = 0x00;
    p = f + 14;
    p[0] = 0x45;
    p[8] = 64;
    p[9] = 17;
    memset(p + 16, 0xff, 4); /* 255.255.255.255 */
    udp = p + 20;
    udp[0] = 0;
    udp[1] = 68;
    udp[2] = 0;
    udp[3] = 67;
    bootp = udp + 8;
    bootp[0] = 1;
    bootp[1] = 1;
    bootp[2] = 6;
    bootp[4] = (uint8_t)(xid >> 24);
    bootp[5] = (uint8_t)(xid >> 16);
    bootp[6] = (uint8_t)(xid >> 8);
    bootp[7] = (uint8_t)xid;
    bootp[10] = 0x80; /* broadcast flag */
    memcpy(bootp + 28, mac, 6);
    o = bootp + 236;
    o[0] = 0x63; o[1] = 0x82; o[2] = 0x53; o[3] = 0x63;
    o += 4;
    *o++ = 53; *o++ = 1; *o++ = (uint8_t)type;
    if (req_ip != NULL) { *o++ = 50; *o++ = 4; memcpy(o, req_ip, 4); o += 4; }
    if (server != NULL) { *o++ = 54; *o++ = 4; memcpy(o, server, 4); o += 4; }
    *o++ = 55; *o++ = 4; *o++ = 1; *o++ = 3; *o++ = 6; *o++ = 121;
    *o++ = 255;
    len = (int)(o - f);
    {
        int ip_len = len - 14, udp_len = ip_len - 20;

        p[2] = (uint8_t)(ip_len >> 8);
        p[3] = (uint8_t)ip_len;
        udp[4] = (uint8_t)(udp_len >> 8);
        udp[5] = (uint8_t)udp_len;
    }
    return len;
}

static void send_to(struct netif *n, const uint8_t *f, int len)
{
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);

    pbuf_take(p, f, (u16_t)len);
    g_nout = 0;
    if (n->input(p, n) != ERR_OK)
        pbuf_free(p);
}

/* ---- what the server answers ---- */
static const uint8_t *opt(int frame, int code, int *olen)
{
    const uint8_t *f = g_out[frame], *o = f + 14 + 20 + 8 + 240, *end = f + g_outlen[frame];

    while (o < end && *o != 255) {
        if (*o == 0) { o++; continue; }
        if (o + 2 > end || o + 2 + o[1] > end)
            break;
        if (*o == code) {
            if (olen != NULL)
                *olen = o[1];
            return o + 2;
        }
        o += 2 + o[1];
    }
    return NULL;
}

static uint32_t yiaddr_host(int frame)
{
    const uint8_t *b = g_out[frame] + 14 + 20 + 8 + 16;

    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

static int msg_type(int frame)
{
    const uint8_t *t = opt(frame, 53, NULL);

    return t != NULL ? t[0] : -1;
}

static int exchange(struct netif *n, const uint8_t mac[6], int type, const uint8_t *req, const uint8_t *srv, uint32_t xid)
{
    uint8_t f[600];
    int len = build(f, mac, type, xid, req, srv);

    send_to(n, f, len);
    return g_nout;
}

/* the pool is empty: the server says NAK (or nothing), but it never offers */
static int no_offer(void)
{
    return g_nout == 0 || (g_nout == 1 && msg_type(0) == 6);
}

/* a stand-in for the DHCP server of the hotspot, as it would be with its port bound to the address of its own
 * interface instead of to all addresses */
static int g_hotspot_heard;

static void hotspot_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg;
    (void)pcb;
    (void)addr;
    (void)port;
    g_hotspot_heard++;
    pbuf_free(p);
}

static void test_encoder(void)
{
    uint8_t b[16];
    uint32_t net = 0, gw = 0;
    int n;

    /* the examples of RFC 3442 */
    net = 0x0000000au; gw = 0x0100000au; /* 10.0.0.0 and 10.0.0.1 in network byte order on a little-endian host */
    {
        uint8_t n10[4] = {10, 0, 0, 0}, g10[4] = {10, 0, 0, 1};

        memcpy(&net, n10, 4);
        memcpy(&gw, g10, 4);
    }
    n = ds_dhcp_classless_route(b, sizeof(b), net, 8, gw);
    CHECK(n == 8 && b[0] == 121 && b[1] == 6 && b[2] == 8 && b[3] == 10 && b[4] == 10 && b[5] == 0 && b[6] == 0 && b[7] == 1,
          "10.0.0.0/8 via 10.0.0.1: %d bytes", n);
    n = ds_dhcp_classless_route(b, sizeof(b), 0, 0, gw);
    CHECK(n == 7 && b[1] == 5 && b[2] == 0 && b[3] == 10 && b[6] == 1, "default route has no network octets: %d", n);
    {
        uint8_t n25[4] = {192, 168, 1, 128};

        memcpy(&net, n25, 4);
    }
    n = ds_dhcp_classless_route(b, sizeof(b), net, 25, gw);
    CHECK(n == 2 + 1 + 4 + 4 && b[2] == 25 && b[3] == 192 && b[6] == 128, "a /25 needs four octets: %d", n);
    n = ds_dhcp_classless_route(b, sizeof(b), net, 32, gw);
    CHECK(n == 11 && b[1] == 9, "a /32 route: %d", n);
    CHECK(ds_dhcp_classless_route(b, 7, net, 24, gw) == -1, "a buffer that is too small is refused");
    CHECK(ds_dhcp_classless_route(b, sizeof(b), net, 33, gw) == -1, "a width over 32 is refused");
    CHECK(ds_dhcp_classless_route(b, sizeof(b), net, -1, gw) == -1, "a negative width is refused");
}

int main(void)
{
    static struct netif nif, nif2;
    ip4_addr_t ip, mask, gw0;
    ds_dhcp_cfg_t cfg = {"192.168.1.100", "192.168.1.101", "192.168.169.0", "255.255.255.0", 1};
    const uint8_t macA[6] = {0xaa, 0, 0, 0, 0, 1}, macB[6] = {0xaa, 0, 0, 0, 0, 2}, macC[6] = {0xaa, 0, 0, 0, 0, 3};
    const uint8_t server[4] = {192, 168, 1, 1};
    uint8_t offered[4];
    const uint8_t *o;
    int olen, t;

    setvbuf(stdout, NULL, _IONBF, 0);
    test_encoder();

    lwip_init();
    IP4_ADDR(&ip, 192, 168, 1, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw0, 0, 0, 0, 0);
    netif_add(&nif, &ip, &mask, &gw0, (void *)1, nif_init, ethernet_input);
    netif_set_up(&nif);
    {
        ip4_addr_t ip2;

        IP4_ADDR(&ip2, 192, 168, 2, 1);
        netif_add(&nif2, &ip2, &mask, &gw0, (void *)2, nif_init, ethernet_input);
        netif_set_up(&nif2);
    }

    /* 0: another server holds port 67 on all addresses (the one of the hotspot, started earlier): the start says
     * so, and leaves nothing behind that could answer */
    {
        struct udp_pcb *other = udp_new();
        ds_dhcp_cfg_t c2 = cfg;

        CHECK(udp_bind(other, IP_ADDR_ANY, 67) == ERR_OK, "the stand-in for the other server binds port 67");
        c2.pool_start = "192.168.2.100";
        c2.pool_end = "192.168.2.110";
        CHECK(ds_dhcp_start(&nif2, &c2) == ERR_USE, "a server on a port that is taken says ERR_USE");
        udp_remove(other);
        /* and settings that cannot be used */
        c2.pool_start = "nonsense";
        CHECK(ds_dhcp_start(&nif2, &c2) == ERR_ARG, "a pool that is no address is refused");
        c2.pool_start = "192.168.2.100";
        c2.route_mask = "255.0.255.0";
        CHECK(ds_dhcp_start(&nif2, &c2) == ERR_ARG, "a mask that is not a prefix is refused");
        c2.route_mask = "255.255.255.0";
        c2.lease_min = 0;
        CHECK(ds_dhcp_start(&nif2, &c2) == ERR_ARG, "a lease of no minutes is refused");
    }

    CHECK(ds_dhcp_start(&nif, &cfg) == ERR_OK, "the server starts on e0");

    /* 1: a client asks, the server offers */
    CHECK(exchange(&nif, macA, 1, NULL, NULL, 0x1001) == 1, "one offer for the first client (frames: %d)", g_nout);
    if (g_nout == 1) {
        CHECK(msg_type(0) == 2, "it is an OFFER (%d)", msg_type(0));
        CHECK(g_out[0][14 + 20 + 8] == 2, "BOOTREPLY");
        t = (int)yiaddr_host(0);
        CHECK(t == (int)((192u << 24) | (168u << 16) | (1u << 8) | 100u), "the first address of the pool: 0x%x", (unsigned)t);
        o = opt(0, 54, &olen);
        CHECK(o != NULL && olen == 4 && memcmp(o, server, 4) == 0, "server identifier is 192.168.1.1");
        o = opt(0, 1, &olen);
        CHECK(o != NULL && o[0] == 255 && o[1] == 255 && o[2] == 255 && o[3] == 0, "subnet mask 255.255.255.0");
        o = opt(0, 51, &olen);
        CHECK(o != NULL && olen == 4 && ((o[0] << 24) | (o[1] << 16) | (o[2] << 8) | o[3]) == 60, "lease of one minute: 60 s");
        CHECK(opt(0, 3, NULL) == NULL, "no default gateway is given");
        CHECK(opt(0, 6, NULL) == NULL, "no DNS server is given");
        o = opt(0, 121, &olen);
        {
            static const uint8_t want[] = {24, 192, 168, 169, 192, 168, 1, 1};
            CHECK(o != NULL && olen == 8 && memcmp(o, want, 8) == 0, "option 121: 192.168.169.0/24 via 192.168.1.1");
        }
        memcpy(offered, g_out[0] + 14 + 20 + 8 + 16, 4);
    }

    /* 2: the client takes it */
    CHECK(exchange(&nif, macA, 3, offered, server, 0x1001) == 1, "one answer to the request");
    if (g_nout == 1) {
        CHECK(msg_type(0) == 5, "it is an ACK (%d)", msg_type(0));
        CHECK(memcmp(g_out[0] + 14 + 20 + 8 + 16, offered, 4) == 0, "the same address");
        o = opt(0, 121, &olen);
        CHECK(o != NULL && olen == 8 && o[0] == 24, "the route is in the ACK as well");
        CHECK(opt(0, 3, NULL) == NULL, "no default gateway in the ACK");
    }

    /* 3: a second client gets the other address, a third finds the pool empty */
    CHECK(exchange(&nif, macB, 1, NULL, NULL, 0x2002) == 1, "an offer for the second client");
    if (g_nout == 1) {
        CHECK(yiaddr_host(0) == ((192u << 24) | (168u << 16) | (1u << 8) | 101u), "the second address of the pool: 0x%x", yiaddr_host(0));
        memcpy(offered, g_out[0] + 14 + 20 + 8 + 16, 4);
        CHECK(exchange(&nif, macB, 3, offered, server, 0x2002) == 1 && msg_type(0) == 5, "second client acknowledged");
    }
    exchange(&nif, macC, 1, NULL, NULL, 0x3003);
    CHECK(no_offer(), "no offer for the third client while the pool is taken (frames %d, type %d)", g_nout, g_nout ? msg_type(0) : -1);
    {
        dhcp_lease_info_t l[8];
        int n = dhcps_get_active_leases(l, 8), i, a = 0, b = 0;

        CHECK(n == 2, "the server lists the two leases it has given (%d)", n);
        for (i = 0; i < n; i++) {
            uint32_t ipv = lwip_ntohl(l[i].ip);

            if (memcmp(l[i].mac, macA, 6) == 0 && ipv == ((192u << 24) | (168u << 16) | (1u << 8) | 100u))
                a = 1;
            if (memcmp(l[i].mac, macB, 6) == 0 && ipv == ((192u << 24) | (168u << 16) | (1u << 8) | 101u))
                b = 1;
            CHECK(l[i].lease_timer > 0 && l[i].lease_timer <= 60, "the time left is a minute at most (%u s)", l[i].lease_timer);
        }
        CHECK(a && b, "with the address and the MAC of each client");
    }

    /* 4: the leases run out after a minute (the timer of the leases ticks once a second) */
    for (t = 0; t < 30; t++) { g_now += 1000; sys_check_timeouts(); }
    exchange(&nif, macC, 1, NULL, NULL, 0x3004);
    CHECK(no_offer(), "still no offer after 30 s (frames %d)", g_nout);
    for (t = 0; t < 40; t++) { g_now += 1000; sys_check_timeouts(); }
    CHECK(exchange(&nif, macC, 1, NULL, NULL, 0x3005) == 1 && msg_type(0) == 2, "an offer once the leases are over (frames: %d)", g_nout);

    /* 7: the server of the hotspot, bound to the address of its own interface, and ours on e0 do not meet: each one
     * hears the requests of its own interface and of no other */
    {
        struct udp_pcb *hotspot = udp_new();
        uint8_t f[600];
        int len;

        CHECK(udp_bind(hotspot, &nif2.ip_addr, 67) == ERR_OK, "a server bound to the address of the hotspot interface binds beside ours");
        udp_recv(hotspot, hotspot_recv, NULL);
        g_hotspot_heard = 0;
        len = build(f, macA, 1, 0x7001, NULL, NULL);
        send_to(&nif, f, len);
        CHECK(g_hotspot_heard == 0 && g_nout == 1, "a request on e0 is for ours alone (heard by the other: %d, frames %d)", g_hotspot_heard, g_nout);
        send_to(&nif2, f, len);
        CHECK(g_hotspot_heard == 1 && g_nout == 0, "a request on the hotspot interface is for the other alone (heard %d, frames of ours %d)", g_hotspot_heard, g_nout);
        udp_remove(hotspot);
    }

    /* 8: an address that is kept for a MAC (dhcp_manager.c) is given to that MAC and to nobody else */
    {
        static struct netif nif3;
        ip4_addr_t ip3;
        ds_dhcp_cfg_t c3 = {"192.168.3.100", "192.168.3.102", "192.168.169.0", "255.255.255.0", 60};
        const uint8_t macR[6] = {0xcc, 0, 0, 0, 0, 7};
        uint32_t kept;

        IP4_ADDR(&ip3, 192, 168, 3, 1);
        netif_add(&nif3, &ip3, &mask, &gw0, (void *)3, nif_init, ethernet_input);
        netif_set_up(&nif3);
        ip4addr_aton("192.168.3.100", (ip4_addr_t *)&kept);
        CHECK(ds_dhcp_start(&nif3, &c3) == ERR_OK, "a server on a third interface");
        CHECK(add_dhcp_reservation(macR, kept, "pc-r") == ESP_OK, "192.168.3.100 is kept for one MAC");
        CHECK(exchange(&nif3, macA, 1, NULL, NULL, 0x8001) == 1 && msg_type(0) == 2 && yiaddr_host(0) == ((192u << 24) | (168u << 16) | (3u << 8) | 101u),
              "another client is not given it: it gets .101 (0x%x)", g_nout ? yiaddr_host(0) : 0);
        CHECK(exchange(&nif3, macR, 1, NULL, NULL, 0x8002) == 1 && msg_type(0) == 2 && yiaddr_host(0) == ((192u << 24) | (168u << 16) | (3u << 8) | 100u),
              "the client it is kept for gets it (0x%x)", g_nout ? yiaddr_host(0) : 0);
        CHECK(del_dhcp_reservation(macR) == ESP_OK, "the reservation is deleted");
    }

    /* 9: a board that does not forward tells nobody of a route; the first client of a pool that starts at .2 gets .2 */
    {
        static struct netif nif4;
        ip4_addr_t ip4;
        ds_dhcp_cfg_t c4 = {"192.168.4.2", "192.168.4.10", NULL, NULL, 60};

        IP4_ADDR(&ip4, 192, 168, 4, 1);
        netif_add(&nif4, &ip4, &mask, &gw0, (void *)4, nif_init, ethernet_input);
        netif_set_up(&nif4);
        CHECK(ds_dhcp_start(&nif4, &c4) == ERR_OK, "a server without a route starts");
        CHECK(exchange(&nif4, macA, 1, NULL, NULL, 0x9001) == 1 && msg_type(0) == 2, "an offer");
        if (g_nout == 1) {
            CHECK(yiaddr_host(0) == ((192u << 24) | (168u << 16) | (4u << 8) | 2u), "the first client gets .2 (0x%x)", yiaddr_host(0));
            CHECK(opt(0, 121, NULL) == NULL, "no route is given");
            CHECK(opt(0, 3, NULL) == NULL, "no default gateway is given");
            CHECK(opt(0, 6, NULL) == NULL, "no DNS server is given");
        }
        c4.route_net = "";
        CHECK(ds_dhcp_start(&nif4, &c4) != ERR_ARG, "an empty route_net is the same as none");
        c4.route_net = "192.168.169.0";
        c4.route_mask = NULL;
        CHECK(ds_dhcp_start(&nif4, &c4) == ERR_ARG, "a route without a mask is refused");
    }

    printf("test_dhcps: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
