#ifndef DATASERVER_H
#define DATASERVER_H

#include <stdint.h>
#include <stddef.h>

#define DATASERVER_ROOT_MAX   64
#define DATASERVER_MAX_DEPTH  8

typedef struct {
    char     ssid[33];
    char     password[64];
    int      channel;
    unsigned rate_mbit;
    char     eth_ip[16];
    char     eth_mask[16];
} dataserver_relay_config_t;

typedef struct {
    int         port;
    int         thread_pool_size;
    int         queue_size;
    int         block_size;
    const char *root;
    size_t      thread_stack;
    int         http_port;
    int         http_threads;
    const char *http_acl;
    const char *http_auth_file;
    const char *http_auth_user;
    const char *http_auth_realm;
    const char *http_auth_password;
    const char *http_config_file;
    int         http_log_level;
    const char *http_zones;
    const char *adas_addr;
    int         adas_port;
    long long   relay_upload_max; /* bytes the relay passes to the ADAS module with PUT/POST; 0 = downloads only */
    int         relay_auth;       /* 1: every relay request needs the web login */
    const char *relay_ap_ip;
    const char *relay_ap_mask;
    void      (*http_reboot)(void);
    dataserver_relay_config_t relay;
} dataserver_config_t;

typedef struct {
    uint32_t connections;
    uint32_t requests_done;
    uint32_t files_sent;
    uint32_t rejected;
    uint32_t queued;
    uint64_t bytes_sent;
} dataserver_stats_t;

void dataserver_default_config(dataserver_config_t *cfg);
int  dataserver_start(const dataserver_config_t *cfg);
int  dataserver_running(void);
int  dataserver_http_start(const dataserver_config_t *cfg, int files);
int  dataserver_http_running(void);
int  dataserver_set_password(const char *pass);
int  dataserver_relay_config_init(const dataserver_config_t *cfg);
int  dataserver_relay_config_get(dataserver_relay_config_t *out);
int  dataserver_set_ap_password(const char *pass);
/* 1 if a client with this IPv4 address (host byte order) is on the Ethernet side, or if zones are off */
int  dataserver_zone_is_lan(uint32_t ip);
void dataserver_rate_set(unsigned mbit);
int  dataserver_rate_allow(unsigned len);
void dataserver_get_stats(dataserver_stats_t *out);

/* ---- ADAS source port ---------------------------------------------------------
 * What the board needs from "an ADAS module", and nothing about how it is reached.
 *
 * Three layers, one direction of dependency:
 *
 *   phone  --(northbound: /adas/PATH)-->  board relay  --(this port)-->  adapter  -->  a module
 *
 * NORTHBOUND is the board's promise to the app, the same for every module:
 *   - the resource is /adas/PATH, PATH is opaque to the board (logs, event clips,
 *     calibration files are just paths; the board does not know the categories);
 *   - GET and HEAD fetch (with an optional byte range), PUT and POST store;
 *   - nothing is kept on the board, the body is handed on while it arrives;
 *   - a store exists only when relay_upload_max > 0 (otherwise 405); it always needs the
 *     web login, a Content-Length (411) and no more than relay_upload_max (413); a fetch
 *     needs the login only when relay_auth is on;
 *   - at most RELAY_MAX_STREAMS requests at once, fetches and stores together, and at
 *     most one of them a store; one more is answered 503;
 *   - a client outside the Ethernet and hotspot networks gets 403;
 *   - every failure on the module's side reaches the app as 502, a module that is not
 *     configured as 404, the module's own answer only when its status is allowed below.
 *
 * THIS PORT is what an adapter must provide. The relay calls it in this order:
 *
 *       begin ( write* )  reply  ( read* )  end
 *
 *   fetch:  begin, reply, read until 0, end
 *   store:  begin, write until the whole body is sent, reply, end
 *
 * What the relay guarantees to the adapter (it may rely on it, it need not check):
 *   - req->path is clean: not empty-segmented, no "..", no leading '/', no control
 *     character, no backslash, at most 400 bytes;
 *   - req->range is NULL or "bytes=" followed only by digits, '-', ',' and ' ';
 *   - req->content_type is NULL or printable ASCII, 1..100 bytes;
 *   - for a store, req->content_length >= 0 and not above the configured limit.
 *
 * What the adapter guarantees to the relay:
 *   - no call blocks longer than req->io_timeout_s;
 *   - the body goes through in pieces: the adapter never needs the whole file in memory;
 *   - reply fields use only the names below (a module's other headers do not exist
 *     for the app), strings stay valid until end();
 *
 * What is NOT in the port, because it belongs to the adapter and to the module:
 *   how the module is reached (today: HTTP/1.0 over TCP to one fixed address and port,
 *   DATASERVER_ADAS_ADDR / DATASERVER_ADAS_PORT), how its files are laid out, what a
 *   path means, how the module is logged in to, what a store is for.
 */

#define DATASERVER_ADAS_IO_TMO_FETCH_S  15
#define DATASERVER_ADAS_IO_TMO_STORE_S  60

/* the only statuses of a module that the relay passes on; any other becomes 502 */
#define DATASERVER_ADAS_STATUS_OK(c) \
    ((c) == 200 || (c) == 201 || (c) == 202 || (c) == 204 || (c) == 206 || (c) == 301 || (c) == 304 || \
     (c) == 400 || (c) == 404 || (c) == 409 || (c) == 413 || (c) == 415 || (c) == 416 || (c) == 422)

typedef struct {
    const char *path;         /* see "what the relay guarantees" */
    const char *method;       /* "GET" "HEAD" "PUT" "POST", as the client sent it; an adapter may ignore it */
    const char *range;        /* fetch only, or NULL */
    const char *content_type; /* store only, or NULL */
    long long   content_length; /* store only; 0 otherwise */
    int         io_timeout_s;
} dataserver_adas_request_t;

typedef struct {
    int         status;       /* DATASERVER_ADAS_STATUS_OK(status) is the relay's check, not the adapter's */
    long long   length;       /* body length, -1 if the module did not say */
    const char *content_type;   /* each of these: NULL = the module sent none */
    const char *content_range;
    const char *accept_ranges;
    const char *last_modified;
    const char *etag;
    const char *location;     /* only with status 301, and only a path that starts with '/' */
} dataserver_adas_reply_t;

/* result codes of the port calls (negative); the relay turns each into one 502 text */
#define DATASERVER_ADAS_E_UNREACHABLE (-1) /* begin: the module cannot be reached      -> "not reachable" */
#define DATASERVER_ADAS_E_STOPPED     (-2) /* write: the module stopped taking the body -> "stopped reading" */
#define DATASERVER_ADAS_E_BAD_ANSWER  (-3) /* reply: no answer the adapter can read     -> "bad answer" */
#define DATASERVER_ADAS_E_CLOSED      (-4) /* reply/read: the module hung up early      -> "closed the connection" */

typedef struct {
    void *ctx;                /* the adapter's own state (address, port, ...) */
    /* start one request; *h is the adapter's handle for it. 0, or DATASERVER_ADAS_E_UNREACHABLE */
    int  (*begin)(void *ctx, const dataserver_adas_request_t *req, void **h);
    /* store only: the next piece of the body, all n bytes or an error */
    int  (*write)(void *h, const void *buf, size_t n);
    /* the module's answer, once the body (if any) is sent; fills *out */
    int  (*reply)(void *h, dataserver_adas_reply_t *out);
    /* fetch only: up to cap bytes of the body; returns the count, 0 = end, <0 = DATASERVER_ADAS_E_CLOSED */
    int  (*read)(void *h, void *buf, size_t cap);
    /* always called once after a successful begin, whatever happened in between */
    void (*end)(void *h);
} dataserver_adas_source_t;

#endif
