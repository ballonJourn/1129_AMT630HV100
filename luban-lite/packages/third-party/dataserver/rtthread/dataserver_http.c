#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "d211adasweb.h"
#include "dataserver_http.h"

#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#define dsh_log(fmt, ...)  rt_kprintf("[dsh] " fmt "\n", ##__VA_ARGS__)
#else
#define dsh_log(fmt, ...)  fprintf(stderr, "[dsh] " fmt "\n", ##__VA_ARGS__)
#endif

#define DSH_PATH_MAX   384
#define DSH_MAX_DEPTH  8
#define DSH_CHUNK      1024

static struct mg_context *g_ctx;
static char g_root[DSH_PATH_MAX];

typedef struct {
    struct mg_connection *conn;
    char   buf[DSH_CHUNK];
    size_t len;
    int    failed;
    int    first;
    int    skipped;
} jout_t;

static void jout_flush(jout_t *j)
{
    if (j->len && !j->failed && mg_send_chunk(j->conn, j->buf, (unsigned)j->len) < 0)
        j->failed = 1;
    j->len = 0;
}

static void jout_put(jout_t *j, const char *s, size_t n)
{
    while (n > 0) {
        size_t room = sizeof(j->buf) - j->len;
        size_t take = n < room ? n : room;
        memcpy(j->buf + j->len, s, take);
        j->len += take;
        s += take;
        n -= take;
        if (j->len == sizeof(j->buf))
            jout_flush(j);
    }
}

static void jout_str(jout_t *j, const char *s)
{
    static const char hex[] = "0123456789abcdef";
    char esc[7];

    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            esc[0] = '\\';
            esc[1] = (char)c;
            jout_put(j, esc, 2);
        } else if (c < 0x20) {
            esc[0] = '\\'; esc[1] = 'u'; esc[2] = '0'; esc[3] = '0';
            esc[4] = hex[c >> 4];
            esc[5] = hex[c & 15];
            jout_put(j, esc, 6);
        } else {
            jout_put(j, (const char *)&c, 1);
        }
    }
}

static void jout_printf(jout_t *j, const char *fmt, ...)
{
    char tmp[96];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0 && n < (int)sizeof(tmp))
        jout_put(j, tmp, (size_t)n);
}

static int utf8_ok(const unsigned char *s)
{
    while (*s) {
        int extra;
        if (*s < 0x80) { s++; continue; }
        if (*s >= 0xC2 && *s <= 0xDF) extra = 1;
        else if (*s >= 0xE0 && *s <= 0xEF) extra = 2;
        else if (*s >= 0xF0 && *s <= 0xF4) extra = 3;
        else return 0;
        s++;
        while (extra--) {
            if ((*s & 0xC0) != 0x80)
                return 0;
            s++;
        }
    }
    return 1;
}

static int name_ok(const char *name)
{
    const unsigned char *p;

    if (!*name || !strcmp(name, ".") || !strcmp(name, ".."))
        return 0;
    for (p = (const unsigned char *)name; *p; p++)
        if (*p < 0x20 || *p == 0x7f || *p == '\\' || *p == '/')
            return 0;
    return utf8_ok((const unsigned char *)name);
}

static int rel_ok(const char *rel)
{
    char seg[DSH_PATH_MAX];
    const char *p = rel;

    while (*p == '/')
        p++;
    while (*p) {
        size_t n = strcspn(p, "/");
        if (n >= sizeof(seg))
            return 0;
        memcpy(seg, p, n);
        seg[n] = '\0';
        if (!name_ok(seg))
            return 0;
        p += n;
        while (*p == '/')
            p++;
    }
    return 1;
}

static int join_path(char *out, size_t cap, const char *rel)
{
    size_t rl = strlen(g_root), n;

    while (*rel == '/')
        rel++;
    n = strlen(rel);
    while (n > 0 && rel[n - 1] == '/')
        n--;
    if (rl + 1 + n >= cap)
        return -1;
    memcpy(out, g_root, rl);
    if (n) {
        out[rl] = '/';
        memcpy(out + rl + 1, rel, n);
        rl += 1 + n;
    }
    out[rl] = '\0';
    return (int)rl;
}

static void walk(jout_t *j, char *path, size_t plen, size_t rel_off, int depth)
{
    DIR *d = opendir(path);
    struct dirent *e;

    if (!d)
        return;
    while (!j->failed && (e = readdir(d)) != NULL) {
        size_t nl;
        struct stat st;

        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        nl = strlen(e->d_name);
        if (!name_ok(e->d_name) || plen + 1 + nl >= DSH_PATH_MAX) {
            j->skipped++;
            continue;
        }
        path[plen] = '/';
        memcpy(path + plen + 1, e->d_name, nl + 1);
        if (stat(path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (depth + 1 < DSH_MAX_DEPTH)
                    walk(j, path, plen + 1 + nl, rel_off, depth + 1);
                else
                    j->skipped++;
            } else if (S_ISREG(st.st_mode)) {
                if (!j->first)
                    jout_put(j, ",", 1);
                j->first = 0;
                jout_put(j, "{\"path\":\"", 9);
                jout_str(j, path + rel_off);
                jout_printf(j, "\",\"size\":%lld,\"mtime\":%lld}",
                            (long long)st.st_size, (long long)st.st_mtime);
            }
        }
        path[plen] = '\0';
    }
    closedir(d);
}

static int reply_status(struct mg_connection *conn, int code, const char *msg)
{
    mg_send_http_error(conn, code, "%s", msg);
    return code;
}

static int is_get(const struct mg_request_info *ri)
{
    return !strcmp(ri->request_method, "GET");
}

static int h_index(struct mg_connection *conn, void *cbdata)
{
    static const char body[] =
        "{\"service\":\"dataserver\",\"list\":\"/api/list?dir=\","
        "\"files\":\"/files/\",\"stats\":\"/api/stats\"}";

    (void)cbdata;
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n%s",
              (int)(sizeof(body) - 1), body);
    return 200;
}

static int h_list(struct mg_connection *conn, void *cbdata)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    char dir[DSH_PATH_MAX], path[DSH_PATH_MAX];
    struct stat st;
    jout_t j;
    int plen, r;

    (void)cbdata;
    if (!is_get(ri))
        return reply_status(conn, 405, "GET only");
    dir[0] = '\0';
    if (ri->query_string) {
        r = mg_get_var(ri->query_string, strlen(ri->query_string), "dir", dir, sizeof(dir));
        if (r == -2)
            return reply_status(conn, 400, "dir too long");
        if (r < 0)
            dir[0] = '\0';
    }
    if (!rel_ok(dir))
        return reply_status(conn, 400, "bad dir");
    plen = join_path(path, sizeof(path), dir);
    if (plen < 0)
        return reply_status(conn, 400, "dir too long");
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return reply_status(conn, 404, "no such directory");

    memset(&j, 0, sizeof(j));
    j.conn = conn;
    j.first = 1;
    mg_response_header_start(conn, 200);
    mg_response_header_add(conn, "Content-Type", "application/json; charset=utf-8", -1);
    mg_response_header_add(conn, "Transfer-Encoding", "chunked", -1);
    mg_response_header_add(conn, "Cache-Control", "no-store", -1);
    mg_response_header_send(conn);

    jout_put(&j, "{\"dir\":\"", 8);
    jout_str(&j, dir);
    jout_put(&j, "\",\"files\":[", 11);
    walk(&j, path, (size_t)plen, strlen(g_root) + 1, 0);
    jout_printf(&j, "],\"skipped\":%d}", j.skipped);
    jout_flush(&j);
    mg_send_chunk(conn, "", 0);
    return 200;
}

static int parse_range(const char *h, long long size, long long *s, long long *e)
{
    const char *p;
    char *end;
    long long a, b;

    if (!h || strncmp(h, "bytes=", 6))
        return 0;
    p = h + 6;
    if (strchr(p, ','))
        return 0;
    if (*p == '-') {
        b = strtoll(p + 1, &end, 10);
        if (end == p + 1 || *end)
            return 0;
        if (b <= 0 || size == 0)
            return -1;
        if (b > size)
            b = size;
        *s = size - b;
        *e = size - 1;
        return 1;
    }
    a = strtoll(p, &end, 10);
    if (end == p || *end != '-')
        return 0;
    p = end + 1;
    if (a < 0)
        return 0;
    if (*p == '\0') {
        b = size - 1;
    } else {
        b = strtoll(p, &end, 10);
        if (end == p || *end || b < a)
            return 0;
    }
    if (a >= size)
        return -1;
    if (b >= size)
        b = size - 1;
    *s = a;
    *e = b;
    return 1;
}

static int send_span(struct mg_connection *conn, const char *path, long long s, long long e,
                     long long size, int partial)
{
    char buf[2048];
    long long left = e - s + 1;
    FILE *f = fopen(path, "rb");

    if (!f)
        return reply_status(conn, 404, "not found");
    if (fseek(f, (long)s, SEEK_SET) != 0) {
        fclose(f);
        return reply_status(conn, 500, "seek failed");
    }
    if (partial)
        mg_printf(conn,
                  "HTTP/1.1 206 Partial Content\r\nContent-Type: application/octet-stream\r\n"
                  "Content-Length: %lld\r\nContent-Range: bytes %lld-%lld/%lld\r\n"
                  "Accept-Ranges: bytes\r\nX-Content-Type-Options: nosniff\r\n\r\n",
                  left, s, e, size);
    else
        mg_printf(conn,
                  "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n"
                  "Content-Length: %lld\r\nAccept-Ranges: bytes\r\n"
                  "X-Content-Type-Options: nosniff\r\n\r\n", left);
    while (left > 0) {
        size_t want = left < (long long)sizeof(buf) ? (size_t)left : sizeof(buf);
        size_t got = fread(buf, 1, want, f);

        if (got == 0 || mg_write(conn, buf, got) < 0)
            break;
        left -= (long long)got;
    }
    fclose(f);
    return partial ? 206 : 200;
}

static int h_files(struct mg_connection *conn, void *cbdata)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    static const char prefix[] = "/files/";
    char path[DSH_PATH_MAX];
    const char *rel;
    struct stat st;

    (void)cbdata;
    if (strcmp(ri->request_method, "GET") && strcmp(ri->request_method, "HEAD"))
        return reply_status(conn, 405, "GET or HEAD only");
    if (strncmp(ri->local_uri, prefix, sizeof(prefix) - 1))
        return reply_status(conn, 404, "not found");
    rel = ri->local_uri + sizeof(prefix) - 1;
    if (!*rel || !rel_ok(rel) || join_path(path, sizeof(path), rel) < 0)
        return reply_status(conn, 404, "not found");
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return reply_status(conn, 404, "not found");
    if (!strcmp(ri->request_method, "GET") && mg_get_header(conn, "Range")) {
        long long size = (long long)st.st_size, s = 0, e = 0;
        int pr = mg_get_header(conn, "If-Range") ? 0
                 : parse_range(mg_get_header(conn, "Range"), size, &s, &e);

        if (pr < 0) {
            mg_printf(conn,
                      "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%lld\r\n"
                      "Content-Length: 0\r\n\r\n", size);
            return 416;
        }
        if (pr > 0)
            return send_span(conn, path, s, e, size, 1);
        return send_span(conn, path, 0, size - 1, size, 0);
    }
    mg_send_mime_file2(conn, path, NULL, "X-Content-Type-Options: nosniff\r\n");
    return 200;
}

static int h_stats(struct mg_connection *conn, void *cbdata)
{
    char buf[1536];
    int n = mg_get_context_info(g_ctx, buf, sizeof(buf));

    (void)cbdata;
    if (n <= 0 || n >= (int)sizeof(buf))
        return reply_status(conn, 500, "stats unavailable");
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n", n);
    mg_write(conn, buf, (size_t)n);
    return 200;
}

void dsh_default_config(dsh_config_t *cfg)
{
    cfg->port = 8080;
    cfg->threads = 2;
    cfg->root = "/data/adas";
}

int dsh_running(void)
{
    return g_ctx != NULL;
}

int dsh_start(const dsh_config_t *cfg)
{
    char port[16], thr[16];
    size_t n;
    const char *opts[] = {
        "listening_ports", port,
        "num_threads", thr,
        "enable_keep_alive", "yes",
        "request_timeout_ms", "30000",
        "static_file_max_age", "0",
        "extra_mime_types",
        ".bin=application/octet-stream,.log=text/plain,.json=application/json,"
        ".jpg=image/jpeg,.png=image/png,.mp4=video/mp4,.h264=video/h264,.h265=video/h265",
        NULL
    };

    if (g_ctx)
        return 0;
    if (!cfg || !cfg->root || cfg->port < 1 || cfg->port > 65535 ||
        cfg->threads < 1 || cfg->threads > 8)
        return -1;
    n = strlen(cfg->root);
    if (n == 0 || n >= sizeof(g_root))
        return -1;
    memcpy(g_root, cfg->root, n + 1);
    while (n > 1 && g_root[n - 1] == '/')
        g_root[--n] = '\0';
    snprintf(port, sizeof(port), "%d", cfg->port);
    snprintf(thr, sizeof(thr), "%d", cfg->threads);

    mg_init_library(0);
    g_ctx = mg_start(NULL, NULL, opts);
    if (!g_ctx) {
        dsh_log("cannot listen on port %d", cfg->port);
        mg_exit_library();
        return -1;
    }
    mg_set_request_handler(g_ctx, "/$", h_index, NULL);
    mg_set_request_handler(g_ctx, "/api/list$", h_list, NULL);
    mg_set_request_handler(g_ctx, "/api/stats$", h_stats, NULL);
    mg_set_request_handler(g_ctx, "/files/", h_files, NULL);
    dsh_log("serving %s on port %d, %d threads", g_root, cfg->port, cfg->threads);
    return 0;
}

void dsh_stop(void)
{
    if (!g_ctx)
        return;
    mg_stop(g_ctx);
    g_ctx = NULL;
    mg_exit_library();
}
