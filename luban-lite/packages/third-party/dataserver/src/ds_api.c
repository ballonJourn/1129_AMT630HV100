/* ds_api.c: the JSON interface of the router modules that state a licence, under /api/router on the web server of the gateway:
 * status, syslog and the level of the log. Everything here is for the Ethernet side and needs the digest login, like the
 * other management routes (ds_http_guard). Changes are POST with Content-Type: application/json (a page of another site cannot
 * send that without a preflight the server does not answer) or DELETE. Not from esp32_nat_router. */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "d211adasweb.h"
#include "ds_compat.h"
#include "ds_http_api.h"
#include "ds_router_page.h"
#include "router_config.h"
#include "syslog_client.h"
#include "wifi_config.h"

/* ---- a reply under construction ---- */
#define JBUF_MAX (48 * 1024)

void ds_jbuf_init(ds_jbuf_t *b)
{
    b->n = 0;
    b->cap = 512;
    b->fail = 0;
    b->p = (char *)malloc(b->cap);
    if (b->p == NULL)
        b->fail = 1;
    else
        b->p[0] = '\0';
}

void ds_jbuf_free(ds_jbuf_t *b)
{
    free(b->p);
    b->p = NULL;
    b->n = b->cap = 0;
}

static int jbuf_room(ds_jbuf_t *b, size_t need)
{
    if (b->fail)
        return 0;
    if (b->n + need + 1 > JBUF_MAX) {
        b->fail = 1;
        return 0;
    }
    while (b->n + need + 1 > b->cap) {
        size_t cap = b->cap * 2;
        char *q;

        if (cap > JBUF_MAX)
            cap = JBUF_MAX;
        q = (char *)realloc(b->p, cap);
        if (q == NULL) {
            b->fail = 1;
            return 0;
        }
        b->p = q;
        b->cap = cap;
    }
    return 1;
}

void ds_jbuf_printf(ds_jbuf_t *b, const char *fmt, ...)
{
    va_list ap, ap2;
    int need;

    va_start(ap, fmt);
    va_copy(ap2, ap);
    need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need > 0 && jbuf_room(b, (size_t)need)) {
        vsnprintf(b->p + b->n, (size_t)need + 1, fmt, ap2);
        b->n += (size_t)need;
    }
    va_end(ap2);
}

void ds_jbuf_str(ds_jbuf_t *b, const char *s)
{
    const unsigned char *c = (const unsigned char *)(s != NULL ? s : "");

    ds_jbuf_printf(b, "\"");
    for (; *c != '\0'; c++) {
        if (*c == '"' || *c == '\\')
            ds_jbuf_printf(b, "\\%c", *c);
        else if (*c < 0x20)
            ds_jbuf_printf(b, "\\u%04x", *c);
        else
            ds_jbuf_printf(b, "%c", *c);
    }
    ds_jbuf_printf(b, "\"");
}

int ds_jbuf_send(struct mg_connection *conn, int code, ds_jbuf_t *b)
{
    int r;

    if (b->fail || b->p == NULL)
        r = ds_http_error(conn, 500, "the reply is too large");
    else
        r = ds_http_json(conn, code, b->p);
    ds_jbuf_free(b);
    return r;
}

/* ---- helpers of the handlers ---- */
static int method_is(struct mg_connection *conn, const char *m)
{
    return strcmp(mg_get_request_info(conn)->request_method, m) == 0;
}

static int bad_json(struct mg_connection *conn, int n)
{
    return ds_http_error(conn, -n, n == -415 ? "Content-Type must be application/json"
                                             : "the body must be a flat JSON object of strings, numbers and booleans");
}

static void ip_text(uint32_t ip, char *out, size_t cap)
{
    snprintf(out, cap, "%u.%u.%u.%u", ip & 0xffu, (ip >> 8) & 0xffu, (ip >> 16) & 0xffu, (ip >> 24) & 0xffu);
}

/* ---- GET /api/router: what this is and what it can do ---- */
static int api_status(struct mg_connection *conn, void *cb)
{
    ds_jbuf_t b;
    char ip[16];
    int g = ds_http_guard(conn);

    (void)cb;
    if (g)
        return g;
    if (!method_is(conn, "GET"))
        return ds_http_error(conn, 405, "GET only");
    ds_jbuf_init(&b);
    ip_text(my_ap_ip, ip, sizeof(ip));
    ds_jbuf_printf(&b, "{\"product\":\"d211-adas gateway\",\"uptime_s\":%lu,\"free_heap\":%lu,\"hostname\":",
                   (unsigned long)(esp_timer_get_time() / 1000000), (unsigned long)esp_get_free_heap_size());
    if (hostname != NULL)
        ds_jbuf_str(&b, hostname);
    else
        ds_jbuf_printf(&b, "null");
    ds_jbuf_printf(&b, ",\"hotspot\":{\"up\":%s,\"ip\":", ap_connect ? "true" : "false");
    if (my_ap_ip != 0)
        ds_jbuf_str(&b, ip);
    else
        ds_jbuf_printf(&b, "null");
#ifdef DATASERVER_NETKIT_UNLICENSED
#define FW "true"
#else
#define FW "false"
#endif
    ds_jbuf_printf(&b, "},\"nat\":false,\"forwards\":{\"tcp\":%s,\"udp\":false},\"modules\":{\"syslog\":true,\"log\":true,\"firewall\":%s,\"portmap\":%s,\"dhcp\":%s,\"pcap\":%s,\"clients\":%s}}",
                   ds_portmap_capable(6) ? "true" : "false", FW, FW, FW, FW, FW);
    return ds_jbuf_send(conn, 200, &b);
}

/* ---- /api/router/syslog ---- */
static int api_syslog(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn);

    (void)cb;
    if (g)
        return g;
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX), port = SYSLOG_DEFAULT_PORT;
        const char *en = n >= 0 ? ds_json_get(kv, n, "enabled") : NULL;
        const char *server, *p;
        size_t i;
        esp_err_t err;

        if (n < 0)
            return bad_json(conn, n);
        if (en == NULL)
            return ds_http_error(conn, 400, "\"enabled\" is missing");
        if (strcmp(en, "0") == 0) {
            if (syslog_disable() != ESP_OK)
                return ds_http_error(conn, 500, "the setting could not be saved");
        } else if (strcmp(en, "1") == 0) {
            server = ds_json_get(kv, n, "server");
            p = ds_json_get(kv, n, "port");
            if (server == NULL || server[0] == '\0' || strlen(server) >= SYSLOG_MAX_SERVER_LEN)
                return ds_http_error(conn, 400, "\"server\" is missing or too long");
            for (i = 0; server[i] != '\0'; i++) {
                if (!isalnum((unsigned char)server[i]) && strchr(".-_:", server[i]) == NULL)
                    return ds_http_error(conn, 400, "\"server\" is a name or an address");
            }
            if (p != NULL) {
                char *end;
                long v = strtol(p, &end, 10);

                if (*p == '\0' || *end != '\0' || v < 1 || v > 65535)
                    return ds_http_error(conn, 400, "\"port\" is 1 to 65535");
                port = (int)v;
            }
            err = syslog_enable(server, (uint16_t)port);
            if (err != ESP_OK)
                return ds_http_error(conn, 500, esp_err_to_name(err));
        } else {
            return ds_http_error(conn, 400, "\"enabled\" is true or false");
        }
    } else if (!method_is(conn, "GET")) {
        return ds_http_error(conn, 405, "GET or POST");
    }
    {
        ds_jbuf_t b;
        bool en;
        char server[SYSLOG_MAX_SERVER_LEN + 1] = "";
        uint16_t port = SYSLOG_DEFAULT_PORT;

        syslog_get_config(&en, server, sizeof(server), &port);
        ds_jbuf_init(&b);
        ds_jbuf_printf(&b, "{\"enabled\":%s,\"server\":", en ? "true" : "false");
        ds_jbuf_str(&b, server);
        ds_jbuf_printf(&b, ",\"port\":%u,\"default_port\":%d}", (unsigned)port, SYSLOG_DEFAULT_PORT);
        return ds_jbuf_send(conn, 200, &b);
    }
}

/* ---- /api/router/log: the level of the log ---- */
static const char *const LEVELS[] = {"none", "error", "warn", "info", "debug", "verbose"};

static int level_of(const char *s)
{
    int i;

    for (i = 0; i < 6; i++) {
        if (strcasecmp(s, LEVELS[i]) == 0)
            return i;
    }
    if (s[0] >= '0' && s[0] <= '5' && s[1] == '\0')
        return s[0] - '0';
    return -1;
}

static int tag_ok(const char *t)
{
    size_t i;

    if (t[0] == '\0' || strlen(t) > 23)
        return 0;
    for (i = 0; t[i] != '\0'; i++) {
        if (!isalnum((unsigned char)t[i]) && strchr("_-.*", t[i]) == NULL)
            return 0;
    }
    return 1;
}

static int api_log(struct mg_connection *conn, void *cb)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    ds_jbuf_t b;
    char tag[32] = "*";
    int g = ds_http_guard(conn);

    (void)cb;
    if (g)
        return g;
    if (method_is(conn, "POST")) {
        ds_jkv_t kv[DS_JKV_MAX];
        int n = ds_http_read_json(conn, kv, DS_JKV_MAX), lvl;
        const char *l, *t;

        if (n < 0)
            return bad_json(conn, n);
        l = ds_json_get(kv, n, "level");
        t = ds_json_get(kv, n, "tag");
        if (l == NULL || (lvl = level_of(l)) < 0)
            return ds_http_error(conn, 400, "\"level\" is none, error, warn, info, debug, verbose (or 0 to 5)");
        if (t != NULL && !tag_ok(t))
            return ds_http_error(conn, 400, "\"tag\" is a name of up to 23 characters");
        if (t == NULL || strcmp(t, "*") == 0) {
            nvs_handle_t h;
            esp_err_t err = nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &h);

            if (err == ESP_OK) {
                err = nvs_set_u8(h, "log_level", (uint8_t)lvl);
                if (err == ESP_OK)
                    err = nvs_commit(h);
                nvs_close(h);
            }
            if (err != ESP_OK)
                return ds_http_error(conn, 500, "the level could not be saved");
            esp_log_level_set("*", (esp_log_level_t)lvl);
        } else {
            esp_log_level_set(t, (esp_log_level_t)lvl); /* one tag: for this run only, as with the console */
            snprintf(tag, sizeof(tag), "%s", t);
        }
    } else if (method_is(conn, "GET")) {
        if (ri->query_string != NULL && mg_get_var(ri->query_string, strlen(ri->query_string), "tag", tag, sizeof(tag)) > 0 && !tag_ok(tag))
            return ds_http_error(conn, 400, "\"tag\" is a name of up to 23 characters");
    } else {
        return ds_http_error(conn, 405, "GET or POST");
    }
    ds_jbuf_init(&b);
    ds_jbuf_printf(&b, "{\"tag\":");
    ds_jbuf_str(&b, tag);
    ds_jbuf_printf(&b, ",\"level\":\"%s\",\"default\":\"%s\",\"levels\":[", LEVELS[esp_log_level_get(tag)], LEVELS[esp_log_level_get("*")]);
    {
        int i;

        for (i = 0; i < 6; i++)
            ds_jbuf_printf(&b, "%s\"%s\"", i ? "," : "", LEVELS[i]);
    }
    ds_jbuf_printf(&b, "]}");
    return ds_jbuf_send(conn, 200, &b);
}

/* ---- GET /router: the page that works the routes above ---- */
static int api_page(struct mg_connection *conn, void *cb)
{
    int g = ds_http_guard(conn);
    size_t n = sizeof(DS_ROUTER_PAGE) - 1;

    (void)cb;
    if (g)
        return g;
    if (!method_is(conn, "GET") && !method_is(conn, "HEAD"))
        return ds_http_error(conn, 405, "GET only");
    /* one page of the gateway, with its own script: nothing else may be loaded into it, it may not be put in a frame, and what it
     * asks of the server goes to this server only */
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %lu\r\nCache-Control: no-store\r\n"
              "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; "
              "base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
              "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n\r\n",
              (unsigned long)n);
    if (method_is(conn, "GET"))
        mg_write(conn, DS_ROUTER_PAGE, n);
    return 200;
}

void ds_api_register(struct mg_context *ctx)
{
    mg_set_request_handler(ctx, "/router$", api_page, NULL);
    mg_set_request_handler(ctx, "/api/router$", api_status, NULL);
    mg_set_request_handler(ctx, "/api/router/syslog$", api_syslog, NULL);
    mg_set_request_handler(ctx, "/api/router/log$", api_log, NULL);
}
