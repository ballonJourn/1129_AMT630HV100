/* ds_http_api.h: what the JSON interface of the router modules (ds_api.c, ds_api_fw.c) takes from the web server of the gateway
 * (dataserver.c): the zone check and the digest login of the management routes, a flat JSON reader, replies in JSON,
 * and a buffer to build a reply in. Not from esp32_nat_router. */
#ifndef DS_HTTP_API_H
#define DS_HTTP_API_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct mg_connection;
struct mg_context;

/* a flat JSON object: the value of a key is its text (strings without their quotes, numbers, true as 1 and false as 0) */
typedef struct {
    char key[24];
    char val[96];
} ds_jkv_t;
#define DS_JKV_MAX 12

/* The management routes are for the Ethernet side and need the digest login. 0 = go on; anything else is the status that has
 * been answered already (403 or 401): return it. */
int ds_http_guard(struct mg_connection *conn);

/* JSON replies with the status code; ds_http_error gives {"error":"..."} */
int ds_http_json(struct mg_connection *conn, int code, const char *json);
int ds_http_error(struct mg_connection *conn, int code, const char *msg);

/* The body of the request as a flat JSON object (Content-Type: application/json, at most 1 KB). Returns the number of pairs, or
 * the negative of the status that fits (-415, -400). */
int ds_http_read_json(struct mg_connection *conn, ds_jkv_t *kv, int max);
const char *ds_json_get(const ds_jkv_t *kv, int n, const char *key);

/* a reply under construction: text with quoted strings; it stops growing at 48 KB and says so */
typedef struct {
    char *p;
    size_t n, cap;
    int fail;
} ds_jbuf_t;

void ds_jbuf_init(ds_jbuf_t *b);
void ds_jbuf_free(ds_jbuf_t *b);
void ds_jbuf_printf(ds_jbuf_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ds_jbuf_str(ds_jbuf_t *b, const char *s); /* "s", with the quotes and what has to be escaped */
/* sends the buffer; 500 if it overflowed or could not grow */
int ds_jbuf_send(struct mg_connection *conn, int code, ds_jbuf_t *b);

/* the routes: the part with modules that state a licence, and the part with the ones that do not */
void ds_api_register(struct mg_context *ctx);
void ds_api_fw_register(struct mg_context *ctx);

#ifdef __cplusplus
}
#endif

#endif
