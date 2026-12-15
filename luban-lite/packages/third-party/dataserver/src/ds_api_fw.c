/* ds_api_fw.c: the JSON interface of the router modules that state no licence, under /api/router on the web server of the
 * gateway: the firewall (acl), port maps, DHCP (leases of the gateway's own server, fixed addresses, "known clients only"),
 * the packet capture, and the clients of the hotspot with their counters. Same rules as ds_api.c: the Ethernet side, the digest
 * login, POST with JSON or DELETE for what changes something. What the console checks, these check too (a fixed address or a port
 * map must lie in the network of the hotspot). Not from esp32_nat_router. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "acl.h"
#include "client_stats.h"
#include "d211adasweb.h"
#include "dhcp_reservations.h"
#include "ds_compat.h"
#include "ds_http_api.h"
#include "pcap_capture.h"
#include "portmap.h"
#include "router_config.h"
#include "wifi_config.h"

/* the handlers run on several threads of the web server; they take turns, so that the tables they change are changed by one */
static pthread_mutex_t g_api_lock = PTHREAD_MUTEX_INITIALIZER;

static int method_is(struct mg_connection *conn, const char *m)
{
    return strcmp(mg_get_request_info(conn)->request_method, m) == 0;
}

static int bad_json(struct mg_connection *conn, int n)
{
    return ds_http_error(conn, -n, n == -415 ? "Content-Type must be application/json"
                                             : "the body must be a flat JSON object of strings, numbers and booleans");
}

static const char *query(struct mg_connection *conn, const char *name, char *out, size_t cap)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);

    if (ri->query_string == NULL || mg_get_var(ri->query_string, strlen(ri->query_string), name, out, cap) <= 0)
        return NULL;
    return out;
}

static void ip_text(uint32_t ip, char *out, size_t cap)
{
    snprintf(out, cap, "%u.%u.%u.%u", ip & 0xffu, (ip >> 8) & 0xffu, (ip >> 16) & 0xffu, (ip >> 24) & 0xffu);
}

static void mac_text(const uint8_t *m, char *out, size_t cap)
{
    snprintf(out, cap, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
}

/* "aa:bb:cc:dd:ee:ff" or with minus signs */
static int mac_parse(const char *s, uint8_t *mac)
{
    unsigned v[6];
    char sep[5], rest;
    int n = sscanf(s, "%2x%c%2x%c%2x%c%2x%c%2x%c%2x%c", &v[0], &sep[0], &v[1], &sep[1], &v[2], &sep[2], &v[3], &sep[3], &v[4], &sep[4], &v[5], &rest);
    int i;

    if (n != 11 || strlen(s) != 17)
        return 0;
    for (i = 0; i < 5; i++) {
        if (sep[i] != ':' && sep[i] != '-')
            return 0;
    }
    for (i = 0; i < 6; i++)
        mac[i] = (uint8_t)v[i];
    return 1;
}

/* an address as the text "a.b.c.d" (no short forms), network byte order */
static int ip_parse(const char *s, uint32_t *ip)
{
    unsigned v[4];
    char rest;
    uint8_t b[4];
    int i;

    if (sscanf(s, "%3u.%3u.%3u.%3u%c", &v[0], &v[1], &v[2], &v[3], &rest) != 4)
        return 0;
    for (i = 0; i < 4; i++) {
        if (v[i] > 255)
            return 0;
        b[i] = (uint8_t)v[i];
    }
    memcpy(ip, b, 4);
    return 1;
}

/* the same /24 as the hotspot: the console asks for it, and a hotspot that is not up has no network to ask */
static int in_ap_net(uint32_t ip)
{
    return my_ap_ip != 0 && (ip & 0x00ffffffu) == (my_ap_ip & 0x00ffffffu);
}

static int int_in(const char *s, long lo, long hi, long *out)
{
    char *end;
    long v;

    if (s == NULL || *s == '\0')
        return 0;
    v = strtol(s, &end, 10);
    if (*end != '\0' || v < lo || v > hi)
        return 0;
    *out = v;
    return 1;
}

/* ================================================================ firewall */
static const char *proto_name(uint8_t p)
{
    switch (p) {
    case ACL_PROTO_ICMP: return "ICMP";
    case ACL_PROTO_TCP: return "TCP";
    case ACL_PROTO_UDP: return "UDP";
    default: return "IP";
    }
}

static int proto_parse(const char *s, uint8_t *p)
{
    if (strcasecmp(s, "ip") == 0)
        *p = ACL_PROTO_IP;
    else if (strcasecmp(s, "icmp") == 0)
        *p = ACL_PROTO_ICMP;
    else if (strcasecmp(s, "tcp") == 0)
        *p = ACL_PROTO_TCP;
    else if (strcasecmp(s, "udp") == 0)
        *p = ACL_PROTO_UDP;
    else
        return 0;
    return 1;
}

/* "any", an address, an address with a mask (/24), or the name of a fixed DHCP address */
static int addr_parse(const char *s, uint32_t *ip, uint32_t *mask)
{
    if (strcasecmp(s, "any") == 0) {
        *ip = 0;
        *mask = 0;
        return 1;
    }
    if (acl_parse_ip(s, ip, mask))
        return 1;
    if (resolve_device_name_to_ip(s, ip)) {
        *mask = 0xffffffffu;
        return 1;
    }
    return 0;
}

static int list_of(const char *name)
{
    return name == NULL ? -1 : acl_parse_name(name);
}

static void acl_json_list(ds_jbuf_t *b, int list)
{
    acl_entry_t *r = acl_get_rules(list);
    acl_stats_t *st = acl_get_stats(list);
    int i, first = 1;
    char src[32], dst[32];

    ds_jbuf_printf(b, "{\"name\":");
    ds_jbuf_str(b, acl_get_name((uint8_t)list));
    ds_jbuf_printf(b, ",\"stats\":{\"allowed\":%u,\"denied\":%u,\"no_match\":%u},\"rules\":[", st->packets_allowed, st->packets_denied, st->packets_nomatch);
    acl_lock();
    for (i = 0; i < MAX_ACL_ENTRIES; i++) {
        if (!r[i].valid)
            continue;
        acl_format_ip(r[i].src, r[i].s_mask, src, sizeof(src));
        acl_format_ip(r[i].dest, r[i].d_mask, dst, sizeof(dst));
        ds_jbuf_printf(b, "%s{\"index\":%d,\"proto\":\"%s\",\"src\":\"%s\",\"sport\":%u,\"dst\":\"%s\",\"dport\":%u,\"action\":\"%s\",\"monitor\":%s,\"hits\":%u}",
                       first ? "" : ",", i, proto_name(r[i].proto), src, r[i].s_port, dst, r[i].d_port, (r[i].allow & 1) ? "allow" : "deny",
                       (r[i].allow & ACL_MONITOR) ? "true" : "false", r[i].hit_count);
        first = 0;
    }
    acl_unlock();
    ds_jbuf_printf(b, "]}");
}

static int api_acl(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn), code = 200, i, list;
    ds_jbuf_t b;
    char buf[48], idx[16];

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX);
        uint8_t proto, allow;
        uint32_t sip, smask, dip, dmask;
        long sport = 0, dport = 0;
        const char *v;
        int slot = -1;

        if (n < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, n);
        }
        list = list_of(ds_json_get(kv, n, "list"));
        if (list < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"list\" is from_esp, to_esp, from_ap or to_ap");
        }
        if ((v = ds_json_get(kv, n, "proto")) == NULL || !proto_parse(v, &proto)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"proto\" is IP, ICMP, TCP or UDP");
        }
        v = ds_json_get(kv, n, "src");
        if (!addr_parse(v != NULL ? v : "any", &sip, &smask)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"src\" is any, an address, an address/mask or the name of a fixed address");
        }
        v = ds_json_get(kv, n, "dst");
        if (!addr_parse(v != NULL ? v : "any", &dip, &dmask)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"dst\" is any, an address, an address/mask or the name of a fixed address");
        }
        if ((v = ds_json_get(kv, n, "sport")) != NULL && !int_in(v, 0, 65535, &sport)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"sport\" is 0 (any) to 65535");
        }
        if ((v = ds_json_get(kv, n, "dport")) != NULL && !int_in(v, 0, 65535, &dport)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"dport\" is 0 (any) to 65535");
        }
        if ((sport != 0 || dport != 0) && proto != ACL_PROTO_TCP && proto != ACL_PROTO_UDP) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "ports belong to TCP and UDP rules only");
        }
        v = ds_json_get(kv, n, "action");
        if (v == NULL) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"action\" is allow, deny, allow_monitor or deny_monitor");
        }
        if (strcasecmp(v, "allow") == 0)
            allow = ACL_ALLOW;
        else if (strcasecmp(v, "deny") == 0)
            allow = ACL_DENY;
        else if (strcasecmp(v, "allow_monitor") == 0)
            allow = ACL_ALLOW | ACL_MONITOR;
        else if (strcasecmp(v, "deny_monitor") == 0)
            allow = ACL_DENY | ACL_MONITOR;
        else {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"action\" is allow, deny, allow_monitor or deny_monitor");
        }
        if (acl_get_count((uint8_t)list) >= MAX_ACL_ENTRIES) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 507, "the list is full");
        }
        if (!acl_add((uint8_t)list, sip, smask, dip, dmask, proto, (uint16_t)sport, (uint16_t)dport, allow)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the rule could not be added");
        }
        for (i = 0; i < MAX_ACL_ENTRIES; i++) {
            if (acl_get_rules((uint8_t)list)[i].valid)
                slot = i; /* the list has no gaps: the rule just added is the last one */
        }
        if (save_acl_rules() != ESP_OK) {
            if (slot >= 0)
                acl_delete((uint8_t)list, (uint8_t)slot);
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the rules could not be saved; the rule was taken back");
        }
        ds_jbuf_init(&b);
        ds_jbuf_printf(&b, "{\"list\":\"%s\",\"index\":%d,\"count\":%d}", acl_get_name((uint8_t)list), slot, acl_get_count((uint8_t)list));
        pthread_mutex_unlock(&g_api_lock);
        return ds_jbuf_send(conn, 201, &b);
    }
    if (method_is(conn, "DELETE")) {
        long index;

        if (query(conn, "list", buf, sizeof(buf)) == NULL || (list = list_of(buf)) < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "?list= is from_esp, to_esp, from_ap or to_ap");
        }
        if (query(conn, "index", idx, sizeof(idx)) != NULL) {
            if (!int_in(idx, 0, MAX_ACL_ENTRIES - 1, &index)) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "?index= is a rule number");
            }
            if (!acl_delete((uint8_t)list, (uint8_t)index)) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 404, "no such rule");
            }
        } else if (query(conn, "all", idx, sizeof(idx)) != NULL && strcmp(idx, "1") == 0) {
            acl_clear((uint8_t)list);
        } else {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "?index=N for a rule, ?all=1 for the whole list");
        }
        if (save_acl_rules() != ESP_OK) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the rules could not be saved");
        }
        code = 200;
    } else if (!method_is(conn, "GET") && !method_is(conn, "POST")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET, POST or DELETE");
    }
    ds_jbuf_init(&b);
    ds_jbuf_printf(&b, "{\"max_rules\":%d,\"lists\":[", MAX_ACL_ENTRIES);
    for (i = 0; i < MAX_ACL_LISTS; i++) {
        if (i)
            ds_jbuf_printf(&b, ",");
        acl_json_list(&b, i);
    }
    ds_jbuf_printf(&b, "]}");
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, code, &b);
}

/* ================================================================ port maps */
static void portmap_json(ds_jbuf_t *b)
{
    int i, first = 1;
    char ip[16];

    ds_jbuf_printf(b, "{\"forwarding\":{\"tcp\":%s,\"udp\":false},\"max\":%d,\"maps\":[", ds_portmap_capable(PROTO_TCP) ? "true" : "false", IP_PORTMAP_MAX);
    for (i = 0; i < IP_PORTMAP_MAX; i++) {
        unsigned acc = 0, ref = 0;
        int fw;

        if (!portmap_tab[i].valid)
            continue;
        fw = ds_portmap_forwarded(portmap_tab[i].proto, portmap_tab[i].mport, &acc, &ref);
        ip_text(portmap_tab[i].daddr, ip, sizeof(ip));
        ds_jbuf_printf(b, "%s{\"proto\":\"%s\",\"ext_port\":%u,\"int_ip\":\"%s\",\"int_port\":%u,\"iface\":\"%s\",\"forwarded\":%s,\"accepted\":%u,\"refused\":%u}",
                       first ? "" : ",", portmap_tab[i].proto == PROTO_TCP ? "TCP" : "UDP", portmap_tab[i].mport, ip, portmap_tab[i].dport,
                       portmap_tab[i].iface ? "vpn" : "uplink", fw ? "true" : "false", acc, ref);
        first = 0;
    }
    ds_jbuf_printf(b, "]}");
}

static int proto_tcp_udp(const char *s, uint8_t *p)
{
    if (strcasecmp(s, "tcp") == 0)
        *p = PROTO_TCP;
    else if (strcasecmp(s, "udp") == 0)
        *p = PROTO_UDP;
    else
        return 0;
    return 1;
}

static int api_portmap(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn), code = 200, i;
    ds_jbuf_t b;
    char buf[32], prt[16];

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX);
        uint8_t proto;
        long ext, in;
        uint32_t ip;
        const char *v;
        esp_err_t err;

        if (n < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, n);
        }
        if ((v = ds_json_get(kv, n, "proto")) == NULL || !proto_tcp_udp(v, &proto)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"proto\" is TCP or UDP");
        }
        if (!int_in(ds_json_get(kv, n, "ext_port"), 1, 65535, &ext) || !int_in(ds_json_get(kv, n, "int_port"), 1, 65535, &in)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"ext_port\" and \"int_port\" are 1 to 65535");
        }
        v = ds_json_get(kv, n, "int_ip");
        if (v == NULL || (!ip_parse(v, &ip) && !resolve_device_name_to_ip(v, &ip))) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"int_ip\" is an address or the name of a fixed address");
        }
        if (!in_ap_net(ip)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"int_ip\" must lie in the network of the hotspot (is the hotspot up?)");
        }
        for (i = 0; i < IP_PORTMAP_MAX; i++) {
            if (portmap_tab[i].valid && portmap_tab[i].proto == proto && portmap_tab[i].mport == (uint16_t)ext) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 409, "that external port is mapped already");
            }
        }
        err = add_portmap(proto, (uint16_t)ext, ip, (uint16_t)in, 0);
        if (err != ESP_OK) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, err == ESP_ERR_NO_MEM ? 507 : 500, err == ESP_ERR_NO_MEM ? "the table is full" : "the map could not be saved");
        }
        ds_jbuf_init(&b);
        ds_jbuf_printf(&b, "{\"stored\":true,\"forwarded\":%s}", ds_portmap_forwarded(proto, (uint16_t)ext, NULL, NULL) ? "true" : "false");
        pthread_mutex_unlock(&g_api_lock);
        return ds_jbuf_send(conn, 201, &b);
    }
    if (method_is(conn, "DELETE")) {
        uint8_t proto;
        long ext;
        int found = 0;

        if (query(conn, "all", prt, sizeof(prt)) != NULL && strcmp(prt, "1") == 0) {
            if (clear_all_portmaps() != ESP_OK) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 500, "the maps could not be removed");
            }
        } else {
            if (query(conn, "proto", buf, sizeof(buf)) == NULL || !proto_tcp_udp(buf, &proto) || query(conn, "ext_port", prt, sizeof(prt)) == NULL ||
                !int_in(prt, 1, 65535, &ext)) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "?proto=TCP&ext_port=N for a map, ?all=1 for all");
            }
            for (i = 0; i < IP_PORTMAP_MAX; i++)
                found |= portmap_tab[i].valid && portmap_tab[i].proto == proto && portmap_tab[i].mport == (uint16_t)ext;
            if (!found) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 404, "no such map");
            }
            if (del_portmap(proto, (uint16_t)ext) != ESP_OK) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 500, "the map could not be removed");
            }
        }
    } else if (!method_is(conn, "GET")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET, POST or DELETE");
    }
    ds_jbuf_init(&b);
    portmap_json(&b);
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, code, &b);
}

/* ================================================================ DHCP */
static void reservations_json(ds_jbuf_t *b)
{
    int i, first = 1;
    char mac[20], ip[16];

    ds_jbuf_printf(b, "[");
    for (i = 0; i < MAX_DHCP_RESERVATIONS; i++) {
        if (!dhcp_reservations[i].valid)
            continue;
        mac_text(dhcp_reservations[i].mac, mac, sizeof(mac));
        ds_jbuf_printf(b, "%s{\"mac\":\"%s\",\"ip\":", first ? "" : ",", mac);
        if (dhcp_reservations[i].ip != 0) {
            ip_text(dhcp_reservations[i].ip, ip, sizeof(ip));
            ds_jbuf_printf(b, "\"%s\"", ip);
        } else {
            ds_jbuf_printf(b, "null");
        }
        ds_jbuf_printf(b, ",\"name\":");
        ds_jbuf_str(b, dhcp_reservations[i].name);
        ds_jbuf_printf(b, ",\"blocked\":%s}", dhcp_reservations[i].ip == 0 ? "true" : "false");
        first = 0;
    }
    ds_jbuf_printf(b, "]");
}

static void dhcp_json(ds_jbuf_t *b)
{
    dhcp_lease_info_t leases[8];
    int n = dhcps_get_active_leases(leases, 8), i;
    char mac[20], ip[16];

    ds_jbuf_printf(b, "{\"known_only\":%s,\"max_reservations\":%d,\"leases\":[", ap_known_only ? "true" : "false", MAX_DHCP_RESERVATIONS);
    for (i = 0; i < n; i++) {
        mac_text(leases[i].mac, mac, sizeof(mac));
        ip_text(leases[i].ip, ip, sizeof(ip));
        ds_jbuf_printf(b, "%s{\"mac\":\"%s\",\"ip\":\"%s\",\"remaining_s\":%u,\"hostname\":", i ? "," : "", mac, ip, leases[i].lease_timer);
        ds_jbuf_str(b, leases[i].hostname);
        ds_jbuf_printf(b, "}");
    }
    ds_jbuf_printf(b, "],\"reservations\":");
    reservations_json(b);
    ds_jbuf_printf(b, "}");
}

static int api_dhcp(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn);
    ds_jbuf_t b;

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX);
        const char *k;

        if (n < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, n);
        }
        k = ds_json_get(kv, n, "known_only");
        if (k == NULL || (strcmp(k, "0") != 0 && strcmp(k, "1") != 0)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"known_only\" is true or false");
        }
        if (set_config_param_int("ap_known_only", k[0] - '0') != ESP_OK) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the setting could not be saved");
        }
        ap_known_only = (uint8_t)(k[0] - '0');
    } else if (!method_is(conn, "GET")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET or POST");
    }
    ds_jbuf_init(&b);
    dhcp_json(&b);
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, 200, &b);
}

static int api_reservations(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn), code = 200;
    ds_jbuf_t b;
    char buf[32];

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX);
        uint8_t mac[6];
        uint32_t ip = 0;
        const char *v, *name;
        int blocked, existed;
        esp_err_t err;
        size_t i;

        if (n < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, n);
        }
        if ((v = ds_json_get(kv, n, "mac")) == NULL || !mac_parse(v, mac)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"mac\" is aa:bb:cc:dd:ee:ff");
        }
        v = ds_json_get(kv, n, "blocked");
        blocked = v != NULL && strcmp(v, "1") == 0;
        if (v != NULL && strcmp(v, "1") != 0 && strcmp(v, "0") != 0) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"blocked\" is true or false");
        }
        v = ds_json_get(kv, n, "ip");
        if (blocked) {
            if (v != NULL) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "a blocked client has no address");
            }
        } else {
            if (v == NULL || !ip_parse(v, &ip) || ip == 0) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"ip\" is an address (or \"blocked\": true)");
            }
            if (!in_ap_net(ip)) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"ip\" must lie in the network of the hotspot (is the hotspot up?)");
            }
            if (is_ip_reserved_for_other(ip, mac)) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 409, "that address is kept for another client");
            }
        }
        name = ds_json_get(kv, n, "name");
        if (name != NULL) {
            if (strlen(name) >= DHCP_RESERVATION_NAME_LEN) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"name\" is up to 31 characters");
            }
            for (i = 0; name[i] != '\0'; i++) {
                if (!isalnum((unsigned char)name[i]) && strchr("_-.", name[i]) == NULL) {
                    pthread_mutex_unlock(&g_api_lock);
                    return ds_http_error(conn, 400, "\"name\" has letters, digits, minus, dot and underscore only");
                }
            }
        }
        existed = 0;
        for (i = 0; i < MAX_DHCP_RESERVATIONS; i++)
            existed |= dhcp_reservations[i].valid && memcmp(dhcp_reservations[i].mac, mac, 6) == 0;
        err = add_dhcp_reservation(mac, ip, name);
        if (err != ESP_OK) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, err == ESP_ERR_NO_MEM ? 507 : 500, err == ESP_ERR_NO_MEM ? "the table is full" : "the table could not be saved");
        }
        code = existed ? 200 : 201;
    } else if (method_is(conn, "DELETE")) {
        uint8_t mac[6];
        int i, found = 0;

        if (query(conn, "mac", buf, sizeof(buf)) == NULL || !mac_parse(buf, mac)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "?mac=aa:bb:cc:dd:ee:ff");
        }
        for (i = 0; i < MAX_DHCP_RESERVATIONS; i++)
            found |= dhcp_reservations[i].valid && memcmp(dhcp_reservations[i].mac, mac, 6) == 0;
        if (!found) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 404, "no such entry");
        }
        if (del_dhcp_reservation(mac) != ESP_OK) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the table could not be saved");
        }
    } else if (!method_is(conn, "GET")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET, POST or DELETE");
    }
    ds_jbuf_init(&b);
    ds_jbuf_printf(&b, "{\"max\":%d,\"reservations\":", MAX_DHCP_RESERVATIONS);
    reservations_json(&b);
    ds_jbuf_printf(&b, "}");
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, code, &b);
}

/* ================================================================ packet capture */
static int api_pcap(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn);
    ds_jbuf_t b;
    size_t used = 0, total = 0;

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX);
        const char *mode, *snap;
        long snaplen = 0;
        pcap_capture_mode_t m = PCAP_MODE_OFF;

        if (n < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, n);
        }
        mode = ds_json_get(kv, n, "mode");
        snap = ds_json_get(kv, n, "snaplen");
        if (mode == NULL && snap == NULL) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"mode\" (off, acl, promisc) or \"snaplen\" (64 to 1600) is needed");
        }
        if (mode != NULL) {
            if (strcasecmp(mode, "off") == 0)
                m = PCAP_MODE_OFF;
            else if (strcasecmp(mode, "acl") == 0)
                m = PCAP_MODE_ACL_MONITOR;
            else if (strcasecmp(mode, "promisc") == 0)
                m = PCAP_MODE_PROMISCUOUS;
            else {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"mode\" is off, acl or promisc");
            }
        }
        if (snap != NULL && !int_in(snap, 64, 1600, &snaplen)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"snaplen\" is 64 to 1600");
        }
        if (snap != NULL && !pcap_set_snaplen((uint16_t)snaplen)) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 500, "the snap length could not be set");
        }
        if (mode != NULL) {
            pcap_set_mode(m);
            if (pcap_get_mode() != m) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 500, "the capture could not be started");
            }
        }
    } else if (!method_is(conn, "GET")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET or POST");
    }
    pcap_get_buffer_usage(&used, &total);
    ds_jbuf_init(&b);
    ds_jbuf_printf(&b, "{\"mode\":\"%s\",\"port\":19000,\"client_connected\":%s,\"snaplen\":%u,\"captured\":%u,\"dropped\":%u,\"buffer\":{\"used\":%zu,\"total\":%zu}}",
                   pcap_mode_to_string(pcap_get_mode()), pcap_client_connected() ? "true" : "false", (unsigned)pcap_get_snaplen(),
                   (unsigned)pcap_get_captured_count(), (unsigned)pcap_get_dropped_count(), used, total);
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, 200, &b);
}

/* ================================================================ clients of the hotspot */
static int api_clients(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn), i, j, n, ns = 0;
    ds_jbuf_t b;
    connected_client_t cl[CLIENT_STATS_MAX + 3];
    client_stats_entry_t st[CLIENT_STATS_MAX];
    wifi_sta_list_t sta;
    char mac[20], ip[16];

    (void)cb;
    if (g)
        return g;
    pthread_mutex_lock(&g_api_lock);
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int k = ds_http_read_json(conn, kv, DS_JKV_MAX);
        const char *s, *r;

        if (k < 0) {
            pthread_mutex_unlock(&g_api_lock);
            return bad_json(conn, k);
        }
        s = ds_json_get(kv, k, "stats");
        r = ds_json_get(kv, k, "reset");
        if (s == NULL && r == NULL) {
            pthread_mutex_unlock(&g_api_lock);
            return ds_http_error(conn, 400, "\"stats\" (true or false) or \"reset\" (true) is needed");
        }
        if (s != NULL) {
            if (strcmp(s, "0") != 0 && strcmp(s, "1") != 0) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"stats\" is true or false");
            }
            if (set_config_param_int("cstats_en", s[0] - '0') != ESP_OK) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 500, "the setting could not be saved");
            }
            client_stats_enabled = s[0] == '1';
        }
        if (r != NULL) {
            if (strcmp(r, "1") != 0) {
                pthread_mutex_unlock(&g_api_lock);
                return ds_http_error(conn, 400, "\"reset\" is true");
            }
            client_stats_reset_all();
        }
    } else if (!method_is(conn, "GET")) {
        pthread_mutex_unlock(&g_api_lock);
        return ds_http_error(conn, 405, "GET or POST");
    }
    n = get_connected_clients(cl, CLIENT_STATS_MAX + 3);
    if (n < 0)
        n = 0;
    if (client_stats_enabled)
        ns = client_stats_get_all(st, CLIENT_STATS_MAX);
    memset(&sta, 0, sizeof(sta));
    (void)esp_wifi_ap_get_sta_list(&sta);
    ds_jbuf_init(&b);
    ds_jbuf_printf(&b, "{\"stats_enabled\":%s,\"clients\":[", client_stats_enabled ? "true" : "false");
    for (i = 0; i < n; i++) {
        mac_text(cl[i].mac, mac, sizeof(mac));
        ds_jbuf_printf(&b, "%s{\"mac\":\"%s\",\"ip\":", i ? "," : "", mac);
        uint32_t known = cl[i].has_ip ? cl[i].ip : 0;

        if (known == 0)
            known = ds_arp_ip_of_mac(cl[i].mac); /* the hotspot has the DHCP server of the SDK: its leases are not visible, the ARP table is */
        if (known != 0) {
            ip_text(known, ip, sizeof(ip));
            ds_jbuf_printf(&b, "\"%s\"", ip);
        } else {
            ds_jbuf_printf(&b, "null");
        }
        ds_jbuf_printf(&b, ",\"name\":");
        ds_jbuf_str(&b, cl[i].name);
        ds_jbuf_printf(&b, ",\"rssi\":");
        for (j = 0; j < sta.num && memcmp(sta.sta[j].mac, cl[i].mac, 6) != 0; j++) {
        }
        if (j < sta.num)
            ds_jbuf_printf(&b, "%d", sta.sta[j].rssi);
        else
            ds_jbuf_printf(&b, "null");
        for (j = 0; j < ns; j++) {
            if (memcmp(st[j].mac, cl[i].mac, 6) == 0) {
                ds_jbuf_printf(&b, ",\"bytes_sent\":%llu,\"bytes_received\":%llu,\"packets_sent\":%u,\"packets_received\":%u", (unsigned long long)st[j].bytes_sent,
                               (unsigned long long)st[j].bytes_received, st[j].packets_sent, st[j].packets_received);
                break;
            }
        }
        ds_jbuf_printf(&b, "}");
    }
    ds_jbuf_printf(&b, "]}");
    pthread_mutex_unlock(&g_api_lock);
    return ds_jbuf_send(conn, 200, &b);
}

void ds_api_fw_register(struct mg_context *ctx)
{
    mg_set_request_handler(ctx, "/api/router/acl$", api_acl, NULL);
    mg_set_request_handler(ctx, "/api/router/portmap$", api_portmap, NULL);
    mg_set_request_handler(ctx, "/api/router/dhcp$", api_dhcp, NULL);
    mg_set_request_handler(ctx, "/api/router/dhcp/reservations$", api_reservations, NULL);
    mg_set_request_handler(ctx, "/api/router/pcap$", api_pcap, NULL);
    mg_set_request_handler(ctx, "/api/router/clients$", api_clients, NULL);
}
