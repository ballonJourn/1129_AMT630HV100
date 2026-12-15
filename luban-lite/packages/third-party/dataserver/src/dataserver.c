#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dataserver.h"

#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#ifdef RT_USING_ULOG
#include <ulog.h>
#endif
#define ds_log(fmt, ...)  rt_kprintf("[dataServer] " fmt "\n", ##__VA_ARGS__)
#else
#define ds_log(fmt, ...)  fprintf(stderr, "[dataServer] " fmt "\n", ##__VA_ARGS__)
#endif

#ifdef DATASERVER_HTTP
#include "d211adasweb.h"
#include "dsstat.h"
#include "ds_http_api.h"
#ifdef LPKG_USING_CPU_USAGE
#include "cpu_usage.h"
#endif
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define PATH_FIELD      512
#define MAX_CONNS       16
#define SOCK_TIMEOUT_S  15

typedef struct fpath {
    char         *name;
    char         *path;
    int           depth;
    struct fpath *parent;
    struct fpath *next;
    int           isDir;
    struct fpath *first;
} fpath;

static void *ds_zalloc(size_t size)
{
    void *raw = calloc(1, size + sizeof(uintptr_t) + 8);
    uintptr_t *p;

    if (raw == NULL)
        return NULL;
    p = (uintptr_t *)(((uintptr_t)raw + sizeof(uintptr_t) + 7) & ~(uintptr_t)7);
    p[-1] = (uintptr_t)raw;
    return p;
}

static void ds_zfree(void *mem)
{
    if (mem != NULL)
        free((void *)((uintptr_t *)mem)[-1]);
}

static char *dup_str(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)malloc(n);
    if (d)
        memcpy(d, s, n);
    return d;
}

static fpath *fpath_new(const char *path, const char *name, int depth,
                        fpath *parent, int isDir)
{
    fpath *f = (fpath *)ds_zalloc(sizeof(*f));
    if (!f)
        return NULL;
    f->path = dup_str(path);
    f->name = dup_str(name);
    if (!f->path || !f->name) {
        free(f->path);
        free(f->name);
        ds_zfree(f);
        return NULL;
    }
    f->depth = depth;
    f->parent = parent;
    f->isDir = isDir;
    return f;
}

static void fpath_delete(fpath *f)
{
    if (!f)
        return;
    free(f->path);
    free(f->name);
    ds_zfree(f);
}

static void free_tree(fpath *node)
{
    fpath *current = node->first;
    while (current != NULL) {
        fpath *next = current->next;
        free_tree(current);
        current = next;
    }
    fpath_delete(node);
}

typedef struct q_node {
    struct q_node *next_node;
    int            sock;
    fpath         *file;
} q_node;

typedef struct q {
    q_node *front_node;
    q_node *back_node;
    int     capacityq;
    int     sizeq;
} q;

static void q_push(q *qu, q_node *n)
{
    n->next_node = NULL;
    if (qu->back_node)
        qu->back_node->next_node = n;
    else
        qu->front_node = n;
    qu->back_node = n;
    qu->sizeq++;
}

static q_node *q_take_first(q *qu, int (*ok)(int sock))
{
    q_node *prev = NULL, *n = qu->front_node;

    while (n) {
        if (ok(n->sock)) {
            if (prev)
                prev->next_node = n->next_node;
            else
                qu->front_node = n->next_node;
            if (qu->back_node == n)
                qu->back_node = prev;
            qu->sizeq--;
            n->next_node = NULL;
            return n;
        }
        prev = n;
        n = n->next_node;
    }
    return NULL;
}

struct conn_info {
    int sock;
    int num_of_files;
    int files_sent;
};

static struct {
    dataserver_config_t cfg;
    char             root[DATASERVER_ROOT_MAX];
    int              running;
    int              server_fd;
    q                file_q;
    int             *busy;
    pthread_mutex_t  q_lock;
    pthread_cond_t   emp;
    pthread_cond_t   f;
    pthread_mutex_t  vec_lock;
    struct conn_info conns[MAX_CONNS];
    dataserver_stats_t stats;
    pthread_mutex_t  st_lock;
} S;

static int g_inited;

#define STAT_ADD(field, v) do {                 \
        pthread_mutex_lock(&S.st_lock);         \
        S.stats.field += (v);                   \
        pthread_mutex_unlock(&S.st_lock);       \
    } while (0)

static int respond(int sock)
{
    static const char buf[4] = "}#%";
    return send(sock, buf, 4, MSG_NOSIGNAL) == 4 ? 0 : -1;
}

static int wait_respond(int sock)
{
    char buf[4];
    int got = 0;

    while (got < 4) {
        int n = (int)recv(sock, buf + got, 4 - got, 0);
        if (n <= 0)
            return -1;
        got += n;
    }
    return (buf[0] == '}' && buf[1] == '#' && buf[2] == '%') ? 0 : -1;
}

static int send_data(int sock, const char *buf, int size)
{
    int total = 0;

    while (total < size) {
        int n = (int)send(sock, buf + total, size - total, MSG_NOSIGNAL);
        if (n <= 0)
            return -1;
        total += n;
    }
    return wait_respond(sock);
}

static int read_data(int sock, char *buf, int size)
{
    int total = 0;

    while (total < size) {
        int n = (int)recv(sock, buf + total, size - total, 0);
        if (n <= 0)
            return -1;
        total += n;
    }
    return respond(sock);
}

static int send_info(int sock, int block)
{
    char tmp[sizeof(int)];
    memcpy(tmp, &block, sizeof(int));
    return send_data(sock, tmp, sizeof(int));
}

static int get_path(int sock, char *out, size_t outsz)
{
    char buffer[PATH_FIELD];
    size_t n;

    if (read_data(sock, buffer, PATH_FIELD) != 0)
        return -1;
    buffer[PATH_FIELD - 1] = '\0';
    n = strlen(buffer);
    if (n >= outsz)
        return -1;
    memcpy(out, buffer, n + 1);
    return 0;
}

static int resolve_request(const char *req, char *out, size_t outsz)
{
    size_t pos = (size_t)snprintf(out, outsz, "%s", S.root);
    const char *p = req;

    if (pos >= outsz)
        return -1;
    while (*p) {
        const char *e;
        size_t len;
        while (*p == '/')
            p++;
        e = p;
        while (*e && *e != '/')
            e++;
        len = (size_t)(e - p);
        if (len == 0)
            break;
        if (memchr(p, '\\', len))
            return -1;
        if (!(len == 1 && p[0] == '.')) {
            if (len == 2 && p[0] == '.' && p[1] == '.')
                return -1;
            if (pos + 1 + len >= outsz)
                return -1;
            out[pos++] = '/';
            memcpy(out + pos, p, len);
            pos += len;
            out[pos] = '\0';
        }
        p = e;
    }
    return 0;
}

static const char *client_path(const char *path)
{
    size_t rl = strlen(S.root);
    if (strncmp(path, S.root, rl) == 0 && path[rl] == '/')
        return path + rl + 1;
    return path;
}

static int get_files_info(const char *path, fpath *parent, int depth)
{
    DIR *dir;
    struct dirent *ent;
    fpath *prev = NULL, *current;
    char *sub;
    size_t plen = strlen(path);

    depth++;
    if (depth > DATASERVER_MAX_DEPTH)
        return -1;
    dir = opendir(path);
    if (dir == NULL)
        return -1;
    sub = (char *)malloc(plen + 2 + 256);
    if (!sub) {
        closedir(dir);
        return -1;
    }
    while ((ent = readdir(dir)) != NULL) {
        struct stat st;
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
            continue;
        if (strlen(ent->d_name) > 255)
            continue;
        snprintf(sub, plen + 2 + 256, "%s/%s", path, ent->d_name);
        if (stat(sub, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            current = fpath_new(sub, ent->d_name, depth, parent, 1);
            if (!current)
                break;
            get_files_info(sub, current, depth);
        } else {
            current = fpath_new(sub, ent->d_name, depth, parent, 0);
            if (!current)
                break;
        }
        if (parent->first == NULL)
            parent->first = current;
        else
            prev->next = current;
        prev = current;
    }
    free(sub);
    closedir(dir);
    return 1;
}

static void num_of_files(int *counter, fpath *file)
{
    fpath *current = file->first;
    while (current != NULL) {
        if (current->isDir)
            num_of_files(counter, current);
        else
            (*counter)++;
        current = current->next;
    }
}

static int sock_not_busy(int sock)
{
    int i;
    for (i = 0; i < S.cfg.thread_pool_size; i++)
        if (S.busy[i] == sock)
            return 0;
    return 1;
}

static int push_entry(int sock, fpath *file)
{
    q_node *n = (q_node *)ds_zalloc(sizeof(*n));
    if (!n)
        return -1;
    n->sock = sock;
    n->file = fpath_new(file->path, file->name, file->depth, NULL, 0);
    if (!n->file) {
        ds_zfree(n);
        return -1;
    }
    pthread_mutex_lock(&S.q_lock);
    while (S.file_q.sizeq >= S.file_q.capacityq && S.running)
        pthread_cond_wait(&S.f, &S.q_lock);
    q_push(&S.file_q, n);
    pthread_cond_broadcast(&S.emp);
    pthread_mutex_unlock(&S.q_lock);
    return 0;
}

static int push_entries(int sock, fpath *file)
{
    int pushed = 0;
    fpath *current = file->first;
    while (current != NULL) {
        if (current->isDir)
            pushed += push_entries(sock, current);
        else if (push_entry(sock, current) == 0)
            pushed++;
        current = current->next;
    }
    return pushed;
}

static void send_file(int sock, fpath *file, int block)
{
    char info[PATH_FIELD];
    char temp[sizeof(int)];
    struct stat st;
    int fd, size = 0, send_requests, i;
    char *buffer;

    fd = open(file->path, O_RDONLY);
    if (fd >= 0 && fstat(fd, &st) == 0)
        size = (int)st.st_size;
    else if (fd < 0)
        ds_log("couldn't open %s", file->path);

    memset(info, 0, sizeof(info));
    strncpy(info, client_path(file->path), sizeof(info) - 1);
    if (send_data(sock, info, PATH_FIELD) != 0)
        goto out;

    memcpy(temp, &size, sizeof(int));
    if (send_data(sock, temp, sizeof(int)) != 0)
        goto out;

    send_requests = (size + block - 1) / block;
    buffer = (char *)malloc((size_t)block);
    if (!buffer)
        goto out;
    for (i = 0; i < send_requests; i++) {
        int got = 0;
        memset(buffer, 0, (size_t)block);
        while (got < block) {
            int n = (int)read(fd, buffer + got, (size_t)(block - got));
            if (n <= 0)
                break;
            got += n;
        }
        if (send_data(sock, buffer, block) != 0)
            break;
        STAT_ADD(bytes_sent, (uint64_t)(got));
    }
    free(buffer);
    if (i == send_requests)
        STAT_ADD(files_sent, 1);
out:
    if (fd >= 0)
        close(fd);
}

static void file_done(int sock)
{
    int i;

    pthread_mutex_lock(&S.vec_lock);
    for (i = 0; i < MAX_CONNS; i++) {
        struct conn_info *c = &S.conns[i];
        if (c->sock == sock && c->num_of_files > 0) {
            c->files_sent++;
            if (c->files_sent == c->num_of_files) {
                close(sock);
                c->sock = -1;
                c->num_of_files = c->files_sent = 0;
                STAT_ADD(requests_done, 1);
            }
            break;
        }
    }
    pthread_mutex_unlock(&S.vec_lock);
}

static void *thread_func_worker(void *arg)
{
    int index = (int)(intptr_t)arg;

    for (;;) {
        q_node *entry;
        int temp_sock;

        pthread_mutex_lock(&S.q_lock);
        while ((entry = q_take_first(&S.file_q, sock_not_busy)) == NULL)
            pthread_cond_wait(&S.emp, &S.q_lock);
        temp_sock = entry->sock;
        S.busy[index] = temp_sock;
        pthread_cond_broadcast(&S.f);
        pthread_mutex_unlock(&S.q_lock);

        send_file(temp_sock, entry->file, S.cfg.block_size);
        fpath_delete(entry->file);
        ds_zfree(entry);

        pthread_mutex_lock(&S.q_lock);
        S.busy[index] = -1;
        pthread_cond_broadcast(&S.emp);
        pthread_mutex_unlock(&S.q_lock);

        file_done(temp_sock);
    }
    return NULL;
}

static void *thread_func_comm(void *arg)
{
    int current_socket = (int)(intptr_t)arg;
    char req[PATH_FIELD], full[DATASERVER_ROOT_MAX + PATH_FIELD];
    fpath *root = NULL;
    int counter = 0, slot = -1, pushed, i;
    struct timeval tv;

    tv.tv_sec = SOCK_TIMEOUT_S;
    tv.tv_usec = 0;
    setsockopt(current_socket, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(current_socket, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (send_info(current_socket, S.cfg.block_size) != 0)
        goto close_out;
    if (get_path(current_socket, req, sizeof(req)) != 0)
        goto close_out;
    if (resolve_request(req, full, sizeof(full)) != 0) {
        ds_log("rejected request outside the root: %s", req);
        STAT_ADD(rejected, 1);
        goto close_out;
    }
    ds_log("about to scan directory %s", full);

    root = fpath_new(full, full, 0, NULL, 1);
    if (!root)
        goto close_out;
    get_files_info(full, root, root->depth);
    num_of_files(&counter, root);
    if (counter == 0)
        goto close_out;

    pthread_mutex_lock(&S.vec_lock);
    for (i = 0; i < MAX_CONNS; i++) {
        if (S.conns[i].num_of_files == 0) {
            S.conns[i].sock = current_socket;
            S.conns[i].num_of_files = counter;
            S.conns[i].files_sent = 0;
            slot = i;
            break;
        }
    }
    pthread_mutex_unlock(&S.vec_lock);
    if (slot < 0) {
        ds_log("too many clients");
        STAT_ADD(rejected, 1);
        goto close_out;
    }

    pushed = push_entries(current_socket, root);
    if (pushed != counter) {
        pthread_mutex_lock(&S.vec_lock);
        S.conns[slot].num_of_files = pushed;
        if (S.conns[slot].files_sent >= pushed) {
            close(current_socket);
            S.conns[slot].sock = -1;
            S.conns[slot].num_of_files = S.conns[slot].files_sent = 0;
        }
        pthread_mutex_unlock(&S.vec_lock);
    }
    free_tree(root);
    return NULL;

close_out:
    if (root)
        free_tree(root);
    close(current_socket);
    return NULL;
}

static int start_thread(pthread_t *t, void *(*fn)(void *), void *arg, int detach)
{
    pthread_attr_t attr;
    size_t stack = S.cfg.thread_stack;
    int rc;

#ifndef DATASERVER_RTTHREAD
    if (stack < 64 * 1024)
        stack = 64 * 1024;
#endif
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack);
    if (detach)
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    rc = pthread_create(t, &attr, fn, arg);
    pthread_attr_destroy(&attr);
    return rc;
}

static void *thread_func_accept(void *arg)
{
    (void)arg;
    for (;;) {
        struct sockaddr_in address;
        socklen_t addrlen = sizeof(address);
        pthread_t new_thread;
        int new_socket = accept(S.server_fd, (struct sockaddr *)&address, &addrlen);

        if (new_socket < 0) {
            usleep(100 * 1000);
            continue;
        }
        STAT_ADD(connections, 1);
        if (start_thread(&new_thread, thread_func_comm,
                         (void *)(intptr_t)new_socket, 1) != 0) {
            ds_log("cannot create comm thread");
            STAT_ADD(rejected, 1);
            close(new_socket);
        }
    }
    return NULL;
}

static uint64_t ds_ms(void)
{
#ifdef DATASERVER_RTTHREAD
    return (uint64_t)rt_tick_get() * 1000u / RT_TICK_PER_SECOND;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

#ifdef DATASERVER_HTTP
static void ds_sleep_ms(unsigned ms)
{
#ifdef DATASERVER_RTTHREAD
    rt_thread_mdelay(ms);
#else
    usleep(ms * 1000u);
#endif
}
#endif

static volatile uint32_t g_rate_mbit;
static uint64_t g_rate_tokens;
static uint64_t g_rate_last_ms;
static volatile uint64_t g_rate_passed;
static volatile uint32_t g_rate_dropped;

void dataserver_rate_set(unsigned mbit)
{
    g_rate_tokens = (uint64_t)mbit * 12500u;
    g_rate_last_ms = ds_ms();
    g_rate_mbit = mbit;
}

int dataserver_rate_allow(unsigned len)
{
    uint32_t mbit = g_rate_mbit;
    uint64_t now, burst;

    if (mbit == 0) {
        g_rate_passed += len;
        return 1;
    }
    now = ds_ms();
    burst = (uint64_t)mbit * 12500u;
    if (burst < 16384u)
        burst = 16384u;
    if (now != g_rate_last_ms) {
        g_rate_tokens += (now - g_rate_last_ms) * mbit * 125u;
        if (g_rate_tokens > burst)
            g_rate_tokens = burst;
        g_rate_last_ms = now;
    }
    if (g_rate_tokens >= len) {
        g_rate_tokens -= len;
        g_rate_passed += len;
        return 1;
    }
    g_rate_dropped++;
    return 0;
}

void dataserver_default_config(dataserver_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->port = 9000;
    cfg->thread_pool_size = 2;
    cfg->queue_size = 16;
    cfg->block_size = 4096;
    cfg->root = "/data/adas";
    cfg->thread_stack = 8192;
    cfg->http_port = 0;
    cfg->http_threads = 2;
    cfg->http_log_level = 1;
    cfg->http_zones = NULL;
    cfg->adas_addr = NULL;
    cfg->adas_port = 0;
    cfg->relay_upload_max = 0;
    cfg->relay_auth = 0;
    cfg->relay_upload_hash = 0;
    cfg->upgrade_commit_path = NULL;
    cfg->tcp_relay_rules = NULL;
    cfg->tcp_relay_max = 4;
    cfg->tcp_relay_idle_s = 60;
    cfg->tcp_relay_door_s = 120;
    cfg->portmap_tcp_max = 4;
    cfg->http_auth_user = "admin";
    cfg->http_auth_realm = "d211-relay";
}

static int create_listen(int port)
{
    struct sockaddr_in address;
    int opt = 1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((uint16_t)port);
    if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(fd, 3) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

#ifdef DATASERVER_HTTP
#define DSH_PATH_MAX   384
#define DSH_MAX_DEPTH  8
#define DSH_CHUNK      1024

static struct mg_context *g_http;
static int g_http_files;
static unsigned g_http_fail;

#define HLOG_PER_SEC   10
#define HLOG_LINE_MAX  200

static int g_hlog_level = 1;
static int g_hlog_ready;
static pthread_mutex_t g_hlog_lock;
static uint64_t g_hlog_sec = (uint64_t)-1;
static unsigned g_hlog_count;
static unsigned g_hlog_dropped;

static void hlog_out(int error, const char *line)
{
#if defined(DATASERVER_RTTHREAD) && defined(RT_USING_ULOG)
    if (error)
        ulog_e("dataserver", "%s", line);
    else
        ulog_i("dataserver", "%s", line);
#else
    (void)error;
    ds_log("%s", line);
#endif
}

/* One line per call, at most HLOG_PER_SEC a second. What was left out is
 * counted and reported with the first line of the next second. The text is
 * copied printable only, so a request cannot forge a log line. */
static void hlog_emit(int error, const char *msg)
{
    char line[HLOG_LINE_MAX + 1];
    uint64_t sec = ds_ms() / 1000u;
    unsigned dropped = 0;
    size_t n = 0;
    int pass;

    if (!g_hlog_ready)
        return;
    pthread_mutex_lock(&g_hlog_lock);
    if (sec != g_hlog_sec) {
        g_hlog_sec = sec;
        g_hlog_count = 0;
        dropped = g_hlog_dropped;
        g_hlog_dropped = 0;
    }
    pass = g_hlog_count < HLOG_PER_SEC;
    if (pass)
        g_hlog_count++;
    else
        g_hlog_dropped++;
    pthread_mutex_unlock(&g_hlog_lock);
    if (dropped > 0) {
        snprintf(line, sizeof(line), "http: %u log lines suppressed", dropped);
        hlog_out(0, line);
    }
    if (!pass || msg == NULL)
        return;
    snprintf(line, sizeof(line), "http: ");
    n = strlen(line);
    for (; *msg != '\0' && n < HLOG_LINE_MAX; msg++)
        line[n++] = ((unsigned char)*msg >= 0x20 && (unsigned char)*msg < 0x7f) ? *msg : '?';
    line[n] = '\0';
    hlog_out(error, line);
}

/* Errors of the web server. Returning 1 tells it not to print the line itself. */
static int hlog_message(const struct mg_connection *conn, const char *msg)
{
    (void)conn;
    if (g_hlog_level >= 1)
        hlog_emit(1, msg);
    return 1;
}

/* Access lines. The query string is cut out, the Authorization header is not
 * part of the line, so neither can leak a secret. */
static int hlog_access(const struct mg_connection *conn, const char *msg)
{
    char buf[HLOG_LINE_MAX + 1];
    char *q, *e;

    (void)conn;
    if (g_hlog_level < 2)
        return 1;
    snprintf(buf, sizeof(buf), "%s", msg);
    q = strchr(buf, '?');
    e = strstr(buf, " HTTP/");
    if (q != NULL && e != NULL && q < e) {
        memmove(q + 1, e, strlen(e) + 1);
        q[0] = '?';
    }
    hlog_emit(0, buf);
    return 1;
}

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

static int http_utf8_ok(const unsigned char *s)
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

static int http_name_ok(const char *name)
{
    const unsigned char *p;

    if (!*name || !strcmp(name, ".") || !strcmp(name, ".."))
        return 0;
    for (p = (const unsigned char *)name; *p; p++)
        if (*p < 0x20 || *p == 0x7f || *p == '\\' || *p == '/')
            return 0;
    return http_utf8_ok((const unsigned char *)name);
}

static int http_rel_ok(const char *rel)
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
        if (!http_name_ok(seg))
            return 0;
        p += n;
        while (*p == '/')
            p++;
    }
    return 1;
}

static int http_join(char *out, size_t cap, const char *rel)
{
    size_t rl = strlen(S.root), n;

    while (*rel == '/')
        rel++;
    n = strlen(rel);
    while (n > 0 && rel[n - 1] == '/')
        n--;
    if (rl + 1 + n >= cap)
        return -1;
    memcpy(out, S.root, rl);
    if (n) {
        out[rl] = '/';
        memcpy(out + rl + 1, rel, n);
        rl += 1 + n;
    }
    out[rl] = '\0';
    return (int)rl;
}

static void http_walk(jout_t *j, char *path, size_t plen, size_t rel_off, int depth)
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
        if (!http_name_ok(e->d_name) || plen + 1 + nl >= DSH_PATH_MAX) {
            j->skipped++;
            continue;
        }
        path[plen] = '/';
        memcpy(path + plen + 1, e->d_name, nl + 1);
        if (stat(path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (depth + 1 < DSH_MAX_DEPTH)
                    http_walk(j, path, plen + 1 + nl, rel_off, depth + 1);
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

static int http_reply(struct mg_connection *conn, int code, const char *msg)
{
    mg_send_http_error(conn, code, "%s", msg);
    return code;
}

static int http_is_get(const struct mg_request_info *ri)
{
    return !strcmp(ri->request_method, "GET");
}

/* ---- zones ------------------------------------------------------------------
 * A client is in the LAN zone (the Ethernet subnet), in the AP zone (the
 * hotspot subnet: PC2) or in neither. The management routes are for the LAN
 * zone only; the AP zone gets /adas/ and nothing else. With http_zones unset
 * (the host tests) everybody counts as LAN. */
enum { ZONE_OTHER = 0, ZONE_LAN = 1, ZONE_AP = 2 };

static int ip4_parse(const char *s, uint32_t *out);
static int g_zones_on;
static uint32_t g_lan_net, g_lan_mask, g_ap_net, g_ap_msk;
static char g_adas_addr[16];
static int g_adas_port;
static long long g_relay_upload_max;
static int g_relay_auth;
static int g_relay_upload_hash;
static char g_commit_path[100];

static int zone_of_ip(uint32_t a)
{
    if (!g_zones_on)
        return ZONE_LAN;
    if ((a & g_lan_mask) == g_lan_net)
        return ZONE_LAN;
    if ((a & g_ap_msk) == g_ap_net)
        return ZONE_AP;
    return ZONE_OTHER;
}

static int http_zone(const struct mg_request_info *ri)
{
    uint32_t a;

    if (!g_zones_on)
        return ZONE_LAN;
    if (ri == NULL || ip4_parse(ri->remote_addr, &a) != 0)
        return ZONE_OTHER;
    return zone_of_ip(a);
}

/* for the statistics port, which has no HTTP in front of it */
int dataserver_zone_is_lan(uint32_t ip)
{
    return !g_zones_on || (ip & g_lan_mask) == g_lan_net;
}

static int http_lan_only(struct mg_connection *conn)
{
    if (http_zone(mg_get_request_info(conn)) == ZONE_LAN)
        return 1;
    http_reply(conn, 403, "reachable from the Ethernet side only");
    return 0;
}

static const char g_page[] =
    "<!doctype html>\n"
    "<html lang=\"zh\"><head><meta charset=\"utf-8\">\n"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
    "<title>D211 中转板</title>\n"
    "<style>\n"
    ":root{color-scheme:light dark;--b:#8b949e55;--ok:#1a7f37;--bad:#cf222e}\n"
    "body{font:14px/1.5 system-ui,sans-serif;margin:0 auto;padding:16px;max-width:980px}\n"
    "h1{font-size:18px;margin:0 0 10px}h2{font-size:15px;margin:22px 0 8px}\n"
    "table{border-collapse:collapse;width:100%}\n"
    "th,td{border:1px solid var(--b);padding:3px 8px;text-align:right}\n"
    "th:first-child,td:first-child{text-align:left}\n"
    ".bar{display:flex;gap:18px;flex-wrap:wrap}\n"
    ".pill{padding:1px 9px;border-radius:10px;border:1px solid var(--b);font-size:12px;font-weight:400}\n"
    ".ok{color:var(--ok)}.bad{color:var(--bad)}\n"
    "label{display:block;margin:8px 0 2px}\n"
    "input{font:inherit;padding:4px 6px;width:100%;max-width:340px;box-sizing:border-box}\n"
    "button{font:inherit;padding:4px 14px;margin:10px 10px 0 0}\n"
    "#msg{margin:10px 0;min-height:1.5em}\n"
    "</style></head><body>\n"
    "<h1>D211 中转板 <span id=\"conn\" class=\"pill bad\">未连接</span></h1>\n"
    "<div class=\"bar\">\n"
    "<span>运行时间 <b id=\"up\">-</b></span>\n"
    "<span>CPU <b id=\"cpu\">-</b></span>\n"
    "<span>转发 <b id=\"fwd\">-</b></span>\n"
    "<span>限速 <b id=\"lim\">-</b></span>\n"
    "</div>\n"
    "<h2>网卡</h2>\n"
    "<table id=\"ifs\"><thead><tr><th>名称</th><th>地址</th><th>接收 Mbit/s</th><th>发送 Mbit/s</th><th>接收 包/s</th><th>发送 包/s</th><th>接收丢包</th><th>发送错误</th></tr></thead><tbody></tbody></table>\n"
    "<h2>lwIP 缓冲与丢包</h2>\n"
    "<table id=\"lw\"><tbody></tbody></table>\n"
    "<h2>设置</h2>\n"
    "<div>\n"
    "<label for=\"ssid\">热点名称</label><input id=\"ssid\" maxlength=\"32\">\n"
    "<label for=\"password\">热点密码(不修改请留空)</label><input id=\"password\" type=\"password\" autocomplete=\"new-password\" maxlength=\"63\">\n"
    "<label for=\"channel\">热点信道(0 为默认)</label><input id=\"channel\" inputmode=\"numeric\" maxlength=\"3\">\n"
    "<label for=\"rate_mbit\">转发限速 Mbit/s(0 为不限)</label><input id=\"rate_mbit\" inputmode=\"numeric\" maxlength=\"4\">\n"
    "<label for=\"eth_ip\">以太网地址</label><input id=\"eth_ip\" maxlength=\"15\">\n"
    "<label for=\"eth_mask\">以太网掩码</label><input id=\"eth_mask\" maxlength=\"15\">\n"
    "<label for=\"adas_addr\">ADAS 模块地址(以太网网段内,留空为关闭中转)</label><input id=\"adas_addr\" maxlength=\"15\">\n"
    "<label for=\"adas_port\">ADAS 模块端口(0 为关闭中转)</label><input id=\"adas_port\" inputmode=\"numeric\" maxlength=\"5\">\n"
    "<div>热点网段 <b id=\"ap\">-</b>(固定)</div>\n"
    "<button id=\"save\">保存</button><button id=\"reb\" style=\"display:none\">重启使其生效</button>\n"
    "</div>\n"
    "<div id=\"msg\"></div>\n"
    "<h2>修改登录密码</h2>\n"
    "<div><label for=\"newpw\">新密码(8 到 63 个字符)</label><input id=\"newpw\" type=\"password\" autocomplete=\"new-password\" maxlength=\"63\">\n"
    "<button id=\"chpw\">修改</button></div>\n"
    "<script>\n"
    "(function(){\n"
    "function $(i){return document.getElementById(i)}\n"
    "function delta(a,b){var v=b-a;return v<0?v+4294967296:v}\n"
    "function fmt(n){return n.toFixed(n<10?2:1)}\n"
    "function uptime(ms){var s=Math.floor(ms/1000),h=Math.floor(s/3600),m=Math.floor(s%3600/60);s%=60;return h+':'+(m<10?'0':'')+m+':'+(s<10?'0':'')+s}\n"
    "function find(l,n){for(var i=0;i<l.length;i++)if(l[i].name===n)return l[i];return null}\n"
    "function rates(a,b){\n"
    "var dt=(b.t-a.t)/1000,out={ifs:{},fwd:null},i,x,y;\n"
    "if(!(dt>0))return null;\n"
    "for(i=0;i<b.netmon.ifs.length;i++){\n"
    "y=b.netmon.ifs[i];x=find(a.netmon.ifs,y.name);if(!x)continue;\n"
    "out.ifs[y.name]={rx:delta(x.rx_bytes,y.rx_bytes)*8/dt/1e6,tx:delta(x.tx_bytes,y.tx_bytes)*8/dt/1e6,rxp:delta(x.rx_pkts,y.rx_pkts)/dt,txp:delta(x.tx_pkts,y.tx_pkts)/dt}}\n"
    "if(a.netmon.ip_forwarded>=0&&b.netmon.ip_forwarded>=0)out.fwd=delta(a.netmon.ip_forwarded,b.netmon.ip_forwarded)/dt;\n"
    "return out}\n"
    "function cell(tr,v){var td=document.createElement('td');td.textContent=String(v);tr.appendChild(td)}\n"
    "function clear(tb){while(tb.firstChild)tb.removeChild(tb.firstChild)}\n"
    "var prev=null;\n"
    "function lwip(n){\n"
    "var tb=$('lw').tBodies[0],l=n.lwip,rows,i,tr;\n"
    "clear(tb);\n"
    "if(!l||!l.stats){tr=document.createElement('tr');cell(tr,'固件未开启 lwIP 统计');tb.appendChild(tr);return}\n"
    "rows=[['IP 丢弃',l.ip_drop],['路由失败',l.ip_rterr],['校验错误',l.ip_chkerr],['长度错误',l.ip_lenerr],['IP 内存不足',l.ip_memerr],\n"
    "['链路丢弃',l.link_drop],['链路内存不足',l.link_memerr],['pbuf 失败',l.pbuf_err],\n"
    "['pbuf 已用 / 峰值 / 总数',l.pbuf_used+' / '+l.pbuf_max+' / '+l.limits.pbuf_pool],\n"
    "['入包消息 失败',l.inpkt_err],['入包消息 已用 / 峰值 / 总数',l.inpkt_used+' / '+l.inpkt_max+' / '+l.limits.inpkt_pool]];\n"
    "for(i=0;i<rows.length;i++){tr=document.createElement('tr');cell(tr,rows[i][0]);cell(tr,rows[i][1]);tb.appendChild(tr)}}\n"
    "function render(f){\n"
    "var n=f.netmon,r=prev?rates(prev,f):null,tb=$('ifs').tBodies[0],i,y,q,tr;\n"
    "$('up').textContent=uptime(n.uptime_ms);\n"
    "$('cpu').textContent=f.cpu<0?'-':f.cpu+'%';\n"
    "$('fwd').textContent=r&&r.fwd!==null?fmt(r.fwd)+' 包/s':'-';\n"
    "clear(tb);\n"
    "for(i=0;i<n.ifs.length;i++){\n"
    "y=n.ifs[i];q=r&&r.ifs[y.name];tr=document.createElement('tr');\n"
    "cell(tr,y.name+(y.up?'':'(未连接)'));cell(tr,y.ip);\n"
    "cell(tr,q?fmt(q.rx):'-');cell(tr,q?fmt(q.tx):'-');\n"
    "cell(tr,q?Math.round(q.rxp):'-');cell(tr,q?Math.round(q.txp):'-');\n"
    "cell(tr,y.rx_drop);cell(tr,y.tx_err);tb.appendChild(tr)}\n"
    "lwip(n);prev=f}\n"
    "function conn(ok){var e=$('conn');e.textContent=ok?'实时':'未连接';e.className='pill '+(ok?'ok':'bad')}\n"
    "function live(){\n"
    "var ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws/netmon');\n"
    "ws.onopen=function(){prev=null;conn(true)};\n"
    "ws.onmessage=function(e){try{render(JSON.parse(e.data))}catch(x){}};\n"
    "ws.onclose=function(){conn(false);setTimeout(live,2000)};\n"
    "ws.onerror=function(){ws.close()}}\n"
    "function show(m,bad){var e=$('msg');e.textContent=m;e.className=bad?'bad':'ok'}\n"
    "function api(method,path,body){\n"
    "return fetch(path,{method:method,credentials:'same-origin',headers:body?{'Content-Type':'application/json'}:{},body:body?JSON.stringify(body):undefined})\n"
    ".then(function(r){return r.text().then(function(t){var j=null;try{j=JSON.parse(t)}catch(x){}return{status:r.status,json:j}})})}\n"
    "var F=['ssid','channel','rate_mbit','eth_ip','eth_mask','adas_addr','adas_port'];\n"
    "function fill(c){F.forEach(function(k){$(k).value=c[k]});$('ap').textContent=c.ap_ip;$('reb').style.display=c.reboot_required?'':'none'}\n"
    "function load(){api('GET','/api/config').then(function(r){if(r.status===200)fill(r.json);else show('读取设置失败('+r.status+')',true)})}\n"
    "function save(){\n"
    "var b={};F.forEach(function(k){b[k]=$(k).value});if($('password').value)b.password=$('password').value;\n"
    "api('POST','/api/config',b).then(function(r){\n"
    "if(r.status!==200){show('保存失败('+r.status+'),设置没有改变',true);return}\n"
    "$('password').value='';fill(r.json);\n"
    "show(r.json.reboot_required?'已保存,热点、以太网和 ADAS 模块的修改需要重启后生效':'已保存,已生效',false)})}\n"
    "function reboot(){if(!confirm('确定重启吗?'))return;api('POST','/api/reboot',{}).then(function(r){show(r.status===200?'正在重启…':'重启失败('+r.status+')',r.status!==200)})}\n"
    "function chpw(){api('POST','/api/password',{password:$('newpw').value}).then(function(r){$('newpw').value='';show(r.status===200?'登录密码已修改,下次访问请使用新密码':'修改失败('+r.status+'),密码需要 8 到 63 个可打印字符且不含冒号',r.status!==200)})}\n"
    "function stats(){fetch('/api/stats',{credentials:'same-origin'}).then(function(r){return r.json()}).then(function(j){\n"
    "var q=j.rate;$('lim').textContent=q.limit_mbit?q.limit_mbit+' Mbit/s(已丢 '+q.dropped_packets+' 包)':'不限'}).catch(function(){})}\n"
    "window.relay={rates:rates,fmt:fmt,uptime:uptime,delta:delta};\n"
    "if(window.__relay_test)return;\n"
    "$('save').onclick=save;$('reb').onclick=reboot;$('chpw').onclick=chpw;\n"
    "live();load();stats();setInterval(stats,2000)\n"
    "})();\n"
    "</script></body></html>\n";

static int http_h_page(struct mg_connection *conn, void *cbdata)
{
    size_t n = sizeof(g_page) - 1;

    (void)cbdata;
    if (g_adas_port > 0 && http_zone(mg_get_request_info(conn)) == ZONE_AP) {
        mg_printf(conn, "HTTP/1.1 302 Found\r\nLocation: /adas/\r\nContent-Length: 0\r\nCache-Control: no-store\r\n\r\n");
        return 302;
    }
    if (!http_lan_only(conn))
        return 403;
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
              "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
              "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
              "style-src 'unsafe-inline'; connect-src 'self' ws:; base-uri 'none'; "
              "form-action 'none'; frame-ancestors 'none'\r\n"
              "Content-Length: %u\r\n\r\n", (unsigned)n);
    mg_write(conn, g_page, n);
    return 200;
}

static int http_h_index(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    static const char with_files[] =
        "{\"service\":\"dataserver\",\"mode\":\"files\",\"list\":\"/api/list?dir=\","
        "\"files\":\"/files/\",\"stats\":\"/api/stats\",\"netmon\":\"/api/netmon\",\"auth\":\"/api/auth\",\"password\":\"/api/password\",\"config\":\"/api/config\",\"reboot\":\"/api/reboot\",\"live\":\"/ws/netmon\"}";
    static const char relay[] =
        "{\"service\":\"dataserver\",\"mode\":\"relay\","
        "\"stats\":\"/api/stats\",\"netmon\":\"/api/netmon\",\"auth\":\"/api/auth\",\"password\":\"/api/password\",\"config\":\"/api/config\",\"reboot\":\"/api/reboot\",\"live\":\"/ws/netmon\"}";
    const char *body = g_http_files ? with_files : relay;
    int len = (int)strlen(body);

    (void)cbdata;
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n%s",
              len, body);
    return 200;
}

static int http_h_list(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    const struct mg_request_info *ri = mg_get_request_info(conn);
    char dir[DSH_PATH_MAX], path[DSH_PATH_MAX];
    struct stat st;
    jout_t j;
    int plen, r;

    (void)cbdata;
    if (!http_is_get(ri))
        return http_reply(conn, 405, "GET only");
    dir[0] = '\0';
    if (ri->query_string) {
        r = mg_get_var(ri->query_string, strlen(ri->query_string), "dir", dir, sizeof(dir));
        if (r == -2)
            return http_reply(conn, 400, "dir too long");
        if (r < 0)
            dir[0] = '\0';
    }
    if (!http_rel_ok(dir))
        return http_reply(conn, 400, "bad dir");
    plen = http_join(path, sizeof(path), dir);
    if (plen < 0)
        return http_reply(conn, 400, "dir too long");
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return http_reply(conn, 404, "no such directory");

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
    http_walk(&j, path, (size_t)plen, strlen(S.root) + 1, 0);
    jout_printf(&j, "],\"skipped\":%d}", j.skipped);
    jout_flush(&j);
    mg_send_chunk(conn, "", 0);
    return 200;
}

static int http_range(const char *h, long long size, long long *s, long long *e)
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

static int http_span(struct mg_connection *conn, const char *path, long long s, long long e,
                     long long size, int partial)
{
    char buf[2048];
    long long left = e - s + 1;
    FILE *f = fopen(path, "rb");

    if (!f)
        return http_reply(conn, 404, "not found");
    if (fseek(f, (long)s, SEEK_SET) != 0) {
        fclose(f);
        return http_reply(conn, 500, "seek failed");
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

static int http_h_files(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    const struct mg_request_info *ri = mg_get_request_info(conn);
    static const char prefix[] = "/files/";
    char path[DSH_PATH_MAX];
    const char *rel;
    struct stat st;

    (void)cbdata;
    if (strcmp(ri->request_method, "GET") && strcmp(ri->request_method, "HEAD"))
        return http_reply(conn, 405, "GET or HEAD only");
    if (strncmp(ri->local_uri, prefix, sizeof(prefix) - 1))
        return http_reply(conn, 404, "not found");
    rel = ri->local_uri + sizeof(prefix) - 1;
    if (!*rel || !http_rel_ok(rel) || http_join(path, sizeof(path), rel) < 0)
        return http_reply(conn, 404, "not found");
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return http_reply(conn, 404, "not found");
    if (!strcmp(ri->request_method, "GET") && mg_get_header(conn, "Range")) {
        long long size = (long long)st.st_size, s = 0, e = 0;
        int pr = mg_get_header(conn, "If-Range") ? 0
                 : http_range(mg_get_header(conn, "Range"), size, &s, &e);

        if (pr < 0) {
            mg_printf(conn,
                      "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */%lld\r\n"
                      "Content-Length: 0\r\n\r\n", size);
            return 416;
        }
        if (pr > 0)
            return http_span(conn, path, s, e, size, 1);
        return http_span(conn, path, 0, size - 1, size, 0);
    }
    mg_send_mime_file2(conn, path, NULL, "X-Content-Type-Options: nosniff\r\n");
    return 200;
}

static int http_h_stats(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    char web[1536], out[1920];
    dataserver_stats_t st;
    int n, m;

    (void)cbdata;
    n = mg_get_context_info(g_http, web, sizeof(web));
    if (n <= 0 || n >= (int)sizeof(web))
        return http_reply(conn, 500, "stats unavailable");
    dataserver_get_stats(&st);
    m = snprintf(out, sizeof(out),
                 "{\"dataserver\":{\"connections\":%u,\"directories_sent\":%u,\"files_sent\":%u,"
                 "\"rejected\":%u,\"queued\":%u,\"bytes_sent\":%llu},\"http\":%s,"
                 "\"rate\":{\"limit_mbit\":%u,\"passed_bytes\":%llu,\"dropped_packets\":%u}}",
                 (unsigned)st.connections, (unsigned)st.requests_done, (unsigned)st.files_sent,
                 (unsigned)st.rejected, (unsigned)st.queued, (unsigned long long)st.bytes_sent, web,
                 (unsigned)g_rate_mbit, (unsigned long long)g_rate_passed, (unsigned)g_rate_dropped);
    if (m <= 0 || m >= (int)sizeof(out))
        return http_reply(conn, 500, "stats unavailable");
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n", m);
    mg_write(conn, out, (size_t)m);
    return 200;
}

static int http_h_netmon(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    char json[DSSTAT_JSON_MAX];
    int n;

    (void)cbdata;
    n = dsstat_snapshot(json, sizeof(json));
    if (n <= 0 || n >= (int)sizeof(json))
        return http_reply(conn, 500, "netmon unavailable");
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n", n);
    mg_write(conn, json, (size_t)n);
    return 200;
}

static char g_auth_file[96];
static char g_auth_user[32];
static char g_auth_realm[32];
static int g_auth_ready;
static unsigned g_auth_fail;
static uint64_t g_auth_block_until;

static uint64_t ds_cycles(void)
{
#if defined(DATASERVER_RTTHREAD) && defined(__riscv)
    unsigned long c;

    __asm__ volatile("csrr %0, mcycle" : "=r"(c));
    return (uint64_t)c;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
#endif
}

static void ds_random_text(char *out, size_t n)
{
    static const char alpha[] = "abcdefghjkmnpqrstuvwxyz23456789";
    static uint64_t counter;
    uint64_t s = 0x9e3779b97f4a7c15ull;
    size_t i;

    s ^= ds_cycles();
    s *= 0xbf58476d1ce4e5b9ull;
    s ^= ds_ms() << 17;
    s ^= (uint64_t)(uintptr_t)&s;
    s ^= ++counter << 7;
    for (i = 0; i + 1 < n; i++) {
        s ^= s >> 30;
        s *= 0xbf58476d1ce4e5b9ull;
        s ^= s >> 27;
        s *= 0x94d049bb133111ebull;
        s ^= s >> 31;
        out[i] = alpha[(s >> 33) % (sizeof(alpha) - 1)];
    }
    out[i] = '\0';
}

static int ds_auth_setup(const dataserver_config_t *cfg)
{
    char pass[40];
    FILE *f;
    int generated;

    g_auth_ready = 0;
    if (cfg->http_auth_file == NULL || cfg->http_auth_file[0] == '\0' ||
        cfg->http_auth_user == NULL || cfg->http_auth_realm == NULL ||
        strlen(cfg->http_auth_file) >= sizeof(g_auth_file) ||
        strlen(cfg->http_auth_user) >= sizeof(g_auth_user) ||
        strlen(cfg->http_auth_realm) >= sizeof(g_auth_realm)) {
        ds_log("web login is not configured, protected routes stay closed");
        return -1;
    }
    strcpy(g_auth_file, cfg->http_auth_file);
    strcpy(g_auth_user, cfg->http_auth_user);
    strcpy(g_auth_realm, cfg->http_auth_realm);
    f = fopen(g_auth_file, "r");
    if (f != NULL) {
        fclose(f);
        g_auth_ready = 1;
        return 0;
    }
    generated = (cfg->http_auth_password == NULL || cfg->http_auth_password[0] == '\0');
    if (generated)
        ds_random_text(pass, 13);
    else
        snprintf(pass, sizeof(pass), "%s", cfg->http_auth_password);
    if (mg_modify_passwords_file(g_auth_file, g_auth_realm, g_auth_user, pass) != 1) {
        ds_log("cannot create %s, protected routes stay closed", g_auth_file);
        return -1;
    }
    if (generated)
        ds_log("web user '%s' created, password: %s (change it: POST /api/password or 'dataserver passwd')",
               g_auth_user, pass);
    else
        ds_log("web user '%s' created", g_auth_user);
    g_auth_ready = 1;
    return 0;
}

int dataserver_set_password(const char *pass)
{
    size_t i, n;

    if (!g_auth_ready || pass == NULL)
        return -1;
    n = strlen(pass);
    if (n < 8 || n > 63)
        return -1;
    for (i = 0; i < n; i++) {
        if ((unsigned char)pass[i] < 0x21 || (unsigned char)pass[i] > 0x7e || pass[i] == ':')
            return -1;
    }
    return mg_modify_passwords_file(g_auth_file, g_auth_realm, g_auth_user, pass) == 1 ? 0 : -1;
}

static int http_require_auth(struct mg_connection *conn)
{
    uint64_t now = ds_ms(), until;

    if (!g_auth_ready) {
        http_reply(conn, 503, "login is not configured");
        return 0;
    }
    /* several threads of the web server log in at once: the counter and the end of the lock are read and written atomically */
    until = __atomic_load_n(&g_auth_block_until, __ATOMIC_RELAXED);
    if (until > now) {
        mg_printf(conn,
                  "HTTP/1.1 429 Too Many Requests\r\nRetry-After: %d\r\n"
                  "Content-Length: 0\r\nConnection: close\r\n\r\n",
                  (int)((until - now + 999) / 1000));
        return 0;
    }
    if (mg_get_header(conn, "Authorization") == NULL) {
        mg_send_digest_access_authentication_request(conn, g_auth_realm);
        return 0;
    }
    if (mg_check_digest_access_authentication(conn, g_auth_realm, g_auth_file) > 0) {
        __atomic_store_n(&g_auth_fail, 0, __ATOMIC_RELAXED);
        return 1;
    }
    if (__atomic_add_fetch(&g_auth_fail, 1, __ATOMIC_RELAXED) >= 5) {
        __atomic_store_n(&g_auth_fail, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&g_auth_block_until, now + 30000u, __ATOMIC_RELAXED);
    }
    mg_send_digest_access_authentication_request(conn, g_auth_realm);
    return 0;
}

#define JKV_MAX DS_JKV_MAX

typedef ds_jkv_t jkv_t;

static void json_skip(const char **p, const char *e)
{
    while (*p < e && (**p == ' ' || **p == '\t' || **p == '\r' || **p == '\n'))
        (*p)++;
}

static int json_string(const char **p, const char *e, char *out, size_t cap)
{
    size_t n = 0;

    if (*p >= e || **p != '"')
        return -1;
    (*p)++;
    while (*p < e && **p != '"') {
        unsigned char c = (unsigned char)**p;

        if (c < 0x20)
            return -1;
        if (c == '\\') {
            (*p)++;
            if (*p >= e)
                return -1;
            c = (unsigned char)**p;
            if (c != '"' && c != '\\' && c != '/')
                return -1;
        }
        if (n + 1 >= cap)
            return -1;
        out[n++] = (char)c;
        (*p)++;
    }
    if (*p >= e)
        return -1;
    (*p)++;
    out[n] = '\0';
    return 0;
}

static int json_object(const char *s, size_t len, jkv_t *kv, int max)
{
    const char *p = s, *e = s + len;
    int n = 0, i;

    json_skip(&p, e);
    if (p >= e || *p != '{')
        return -1;
    p++;
    json_skip(&p, e);
    if (p < e && *p == '}') {
        p++;
        json_skip(&p, e);
        return p == e ? 0 : -1;
    }
    for (;;) {
        size_t k = 0;

        if (n >= max)
            return -1;
        json_skip(&p, e);
        if (json_string(&p, e, kv[n].key, sizeof(kv[n].key)) != 0)
            return -1;
        for (i = 0; i < n; i++) {
            if (strcmp(kv[i].key, kv[n].key) == 0)
                return -1;
        }
        json_skip(&p, e);
        if (p >= e || *p != ':')
            return -1;
        p++;
        json_skip(&p, e);
        if (p < e && *p == '"') {
            if (json_string(&p, e, kv[n].val, sizeof(kv[n].val)) != 0)
                return -1;
        } else if ((size_t)(e - p) >= 4 && strncmp(p, "true", 4) == 0) {
            strcpy(kv[n].val, "1");
            p += 4;
        } else if ((size_t)(e - p) >= 5 && strncmp(p, "false", 5) == 0) {
            strcpy(kv[n].val, "0");
            p += 5;
        } else {
            if (p < e && *p == '-')
                kv[n].val[k++] = *p++;
            while (p < e && *p >= '0' && *p <= '9' && k + 1 < sizeof(kv[n].val))
                kv[n].val[k++] = *p++;
            if (k == 0 || (k == 1 && kv[n].val[0] == '-'))
                return -1;
            kv[n].val[k] = '\0';
        }
        n++;
        json_skip(&p, e);
        if (p < e && *p == ',') {
            p++;
            continue;
        }
        if (p < e && *p == '}') {
            p++;
            break;
        }
        return -1;
    }
    json_skip(&p, e);
    return p == e ? n : -1;
}

static const char *json_find(const jkv_t *kv, int n, const char *key)
{
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(kv[i].key, key) == 0)
            return kv[i].val;
    }
    return NULL;
}

static int http_send_json(struct mg_connection *conn, const char *json)
{
    int n = (int)strlen(json);

    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n%s", n, json);
    return 200;
}

static int http_json_body(struct mg_connection *conn, char *buf, size_t cap)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    const char *ct = mg_get_header(conn, "Content-Type");
    long long len = ri->content_length;
    size_t got = 0;

    if (ct == NULL || strncmp(ct, "application/json", 16) != 0)
        return -415;
    if (len < 0 || len >= (long long)cap)
        return -400;
    while (got < (size_t)len) {
        int k = mg_read(conn, buf + got, (size_t)len - got);

        if (k <= 0)
            return -400;
        got += (size_t)k;
    }
    buf[got] = '\0';
    return (int)got;
}

/* what the JSON interface of the router modules (ds_http_api.h) takes from here */
int ds_http_guard(struct mg_connection *conn)
{
    if (!http_lan_only(conn))
        return 403;
    if (!http_require_auth(conn))
        return 401;
    return 0;
}

static const char *http_reason(int code)
{
    switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Entity";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 507: return "Insufficient Storage";
    default: return "Error";
    }
}

int ds_http_json(struct mg_connection *conn, int code, const char *json)
{
    int n = (int)strlen(json);

    mg_printf(conn,
              "HTTP/1.1 %d %s\r\nContent-Type: application/json\r\n"
              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n%s", code, http_reason(code), n, json);
    return code;
}

int ds_http_error(struct mg_connection *conn, int code, const char *msg)
{
    char json[200], esc[140];
    size_t i, k = 0;

    for (i = 0; msg[i] != '\0' && k + 7 < sizeof(esc); i++) {
        unsigned char c = (unsigned char)msg[i];

        if (c == '"' || c == '\\') {
            esc[k++] = '\\';
            esc[k++] = (char)c;
        } else if (c >= 0x20) {
            esc[k++] = (char)c;
        }
    }
    esc[k] = '\0';
    snprintf(json, sizeof(json), "{\"error\":\"%s\"}", esc);
    return ds_http_json(conn, code, json);
}

int ds_http_read_json(struct mg_connection *conn, ds_jkv_t *kv, int max)
{
    char body[1025];
    int n = http_json_body(conn, body, sizeof(body));

    if (n < 0)
        return n;
    n = json_object(body, (size_t)n, kv, max);
    return n < 0 ? -400 : n;
}

const char *ds_json_get(const ds_jkv_t *kv, int n, const char *key)
{
    return json_find(kv, n, key);
}

static dataserver_relay_config_t g_rcfg;
static dataserver_relay_config_t g_rcfg_boot;
static char g_rcfg_file[96];
static char g_ap_ip[16];
static char g_ap_mask[16];
static void (*g_reboot)(void);
static volatile int g_rcfg_state;
static int g_rcfg_valid;
static pthread_mutex_t g_rcfg_lock;

static int ip4_parse(const char *s, uint32_t *out)
{
    uint32_t v = 0;
    int part;

    for (part = 0; part < 4; part++) {
        unsigned o = 0;
        int digits = 0;

        while (*s >= '0' && *s <= '9') {
            o = o * 10u + (unsigned)(*s - '0');
            digits++;
            if (digits > 3 || o > 255u)
                return -1;
            s++;
        }
        if (digits == 0 || (digits > 1 && s[-digits] == '0'))
            return -1;
        v = (v << 8) | o;
        if (part < 3) {
            if (*s != '.')
                return -1;
            s++;
        }
    }
    if (*s != '\0')
        return -1;
    *out = v;
    return 0;
}

static int cfg_ssid_ok(const char *s)
{
    size_t n = strlen(s), i;

    if (n < 1 || n > 32 || s[0] == ' ' || s[n - 1] == ' ')
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];

        if (c < 0x20 || c > 0x7e || c == '"' || c == '\\')
            return 0;
    }
    return 1;
}

static int cfg_wpa_ok(const char *s)
{
    size_t n = strlen(s), i;

    if (n < 8 || n > 63)
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];

        if (c < 0x21 || c > 0x7e || c == '"' || c == '\\')
            return 0;
    }
    return 1;
}

/* the channels the driver of the hotspot starts (wlan_ap_channel.h): 0 = its default, which is 2.4 GHz */
static int cfg_channel_ok(long ch)
{
    if (ch == 0 || (ch >= 1 && ch <= 13))
        return 1;
    switch (ch) {
    case 36: case 40: case 44: case 48:
    case 149: case 153: case 157: case 161: case 165:
        return 1;
    default:
        return 0;
    }
}

static int cfg_number(const char *s, long lo, long hi, long *out)
{
    long v = 0;
    int digits = 0;

    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        if (++digits > 5)
            return -1;
        s++;
    }
    if (digits == 0 || *s != '\0' || v < lo || v > hi)
        return -1;
    *out = v;
    return 0;
}

static int cfg_net_ok(const char *ip_s, const char *mask_s)
{
    uint32_t ip, m, aip, am;

    if (ip4_parse(ip_s, &ip) != 0 || ip4_parse(mask_s, &m) != 0)
        return 0;
    if (m < 0xFF000000u || m > 0xFFFFFFFCu || (~m & (~m + 1u)) != 0)
        return 0;
    if ((ip >> 24) == 0 || (ip >> 24) == 127 || (ip >> 24) >= 224)
        return 0;
    if ((ip & ~m) == 0 || (ip & ~m) == ~m)
        return 0;
    if (ip4_parse(g_ap_ip, &aip) == 0 && ip4_parse(g_ap_mask, &am) == 0) {
        if ((ip & am) == (aip & am) || (aip & m) == (ip & m))
            return 0;
    }
    return 1;
}

/* the ADAS module sits on the cable: an address of the subnet of e0, not e0 itself, not the network or broadcast address */
static int cfg_adas_ok(const char *addr_s, const char *ip_s, const char *mask_s)
{
    uint32_t a, ip, m;

    if (ip4_parse(addr_s, &a) != 0 || ip4_parse(ip_s, &ip) != 0 || ip4_parse(mask_s, &m) != 0)
        return 0;
    if ((a & m) != (ip & m) || a == ip)
        return 0;
    if ((a & ~m) == 0 || (a & ~m) == ~m)
        return 0;
    return 1;
}

/* strict: a request of the web page or the console (the module address must be usable on the cable);
 * not strict: the file of the settings, whose values were checked when they were written */
static int rcfg_parse(const char *body, size_t n, dataserver_relay_config_t *c, int strict)
{
    dataserver_relay_config_t t = *c;
    jkv_t kv[JKV_MAX];
    int cnt = json_object(body, n, kv, JKV_MAX), i;
    int adas_touched = 0;
    long v;

    if (cnt < 0)
        return -1;
    for (i = 0; i < cnt; i++) {
        const char *k = kv[i].key, *s = kv[i].val;

        if (strcmp(k, "ssid") == 0) {
            if (!cfg_ssid_ok(s))
                return -1;
            strcpy(t.ssid, s);
        } else if (strcmp(k, "password") == 0) {
            if (!cfg_wpa_ok(s))
                return -1;
            strcpy(t.password, s);
        } else if (strcmp(k, "channel") == 0) {
            if (cfg_number(s, 0, 165, &v) != 0 || !cfg_channel_ok(v))
                return -1;
            t.channel = (int)v;
        } else if (strcmp(k, "rate_mbit") == 0) {
            if (cfg_number(s, 0, 1000, &v) != 0)
                return -1;
            t.rate_mbit = (unsigned)v;
        } else if (strcmp(k, "eth_ip") == 0) {
            if (strlen(s) >= sizeof(t.eth_ip))
                return -1;
            strcpy(t.eth_ip, s);
        } else if (strcmp(k, "eth_mask") == 0) {
            if (strlen(s) >= sizeof(t.eth_mask))
                return -1;
            strcpy(t.eth_mask, s);
        } else if (strcmp(k, "adas_addr") == 0) {
            uint32_t a;

            if (strlen(s) >= sizeof(t.adas_addr) || (s[0] != '\0' && ip4_parse(s, &a) != 0))
                return -1;
            strcpy(t.adas_addr, s);
            adas_touched = 1;
        } else if (strcmp(k, "adas_port") == 0) {
            if (cfg_number(s, 0, 65535, &v) != 0)
                return -1;
            t.adas_port = (int)v;
            adas_touched = 1;
        } else {
            return -1;
        }
    }
    if (!cfg_net_ok(t.eth_ip, t.eth_mask))
        return -1;
    if (strict && adas_touched && t.adas_addr[0] != '\0' && !cfg_adas_ok(t.adas_addr, t.eth_ip, t.eth_mask))
        return -1;
    *c = t;
    return 0;
}

static int rcfg_json(const dataserver_relay_config_t *c, char *buf, size_t cap)
{
    return snprintf(buf, cap,
                    "{\"ssid\":\"%s\",\"password\":\"%s\",\"channel\":%d,\"rate_mbit\":%u,"
                    "\"eth_ip\":\"%s\",\"eth_mask\":\"%s\",\"adas_addr\":\"%s\",\"adas_port\":%d}",
                    c->ssid, c->password, c->channel, c->rate_mbit, c->eth_ip, c->eth_mask, c->adas_addr, c->adas_port);
}

static int rcfg_read_file(const char *path, dataserver_relay_config_t *c)
{
    char buf[512];
    FILE *f = fopen(path, "r");
    size_t n;

    if (f == NULL)
        return 1;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    if (n == 0 || n >= sizeof(buf) - 1)
        return -1;
    buf[n] = '\0';
    return rcfg_parse(buf, n, c, 0) == 0 ? 0 : -1;
}

static int rcfg_save(const dataserver_relay_config_t *c)
{
    char buf[512], tmp[110];
    FILE *f;
    int n;

    if (g_rcfg_file[0] == '\0')
        return 0;
    n = rcfg_json(c, buf, sizeof(buf));
    if (n <= 0 || n >= (int)sizeof(buf))
        return -1;
    snprintf(tmp, sizeof(tmp), "%s.tmp", g_rcfg_file);
    f = fopen(tmp, "w");
    if (f == NULL)
        return -1;
    if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    remove(g_rcfg_file);
    return rename(tmp, g_rcfg_file) == 0 ? 0 : -1;
}

int dataserver_relay_config_init(const dataserver_config_t *cfg)
{
    dataserver_relay_config_t c = cfg->relay;
    char tmp[110], bad[110];
    int loaded = 0, generated = 0, promote = 0, r;

    if (!__sync_bool_compare_and_swap(&g_rcfg_state, 0, 1)) {
        while (g_rcfg_state != 2)
            ds_sleep_ms(10);
        return g_rcfg_valid ? 0 : -1;
    }
    pthread_mutex_init(&g_rcfg_lock, NULL);
    snprintf(g_ap_ip, sizeof(g_ap_ip), "%s", cfg->relay_ap_ip != NULL ? cfg->relay_ap_ip : "192.168.169.1");
    snprintf(g_ap_mask, sizeof(g_ap_mask), "%s", cfg->relay_ap_mask != NULL ? cfg->relay_ap_mask : "255.255.255.0");
    g_reboot = cfg->http_reboot;
    g_rcfg_file[0] = '\0';
    if (cfg->http_config_file != NULL && cfg->http_config_file[0] != '\0' &&
        strlen(cfg->http_config_file) < 90)
        strcpy(g_rcfg_file, cfg->http_config_file);

    if (!cfg_ssid_ok(c.ssid))
        snprintf(c.ssid, sizeof(c.ssid), "ADAS_D211");
    if (!cfg_channel_ok(c.channel))
        c.channel = 0;
    if (c.rate_mbit > 1000)
        c.rate_mbit = 0;
    if (!cfg_net_ok(c.eth_ip, c.eth_mask)) {
        snprintf(c.eth_ip, sizeof(c.eth_ip), "192.168.1.1");
        snprintf(c.eth_mask, sizeof(c.eth_mask), "255.255.255.0");
    }
    if (c.password[0] != '\0' && !cfg_wpa_ok(c.password))
        c.password[0] = '\0';
    /* the module address of the build is only where a board that was never set starts; the settings win */
    c.adas_addr[0] = '\0';
    c.adas_port = 0;
    if (cfg->adas_addr != NULL && cfg->adas_addr[0] != '\0' && strlen(cfg->adas_addr) < sizeof(c.adas_addr)) {
        uint32_t a;

        if (ip4_parse(cfg->adas_addr, &a) == 0)
            strcpy(c.adas_addr, cfg->adas_addr);
    }
    if (cfg->adas_port > 0 && cfg->adas_port < 65536)
        c.adas_port = cfg->adas_port;

    if (g_rcfg_file[0] != '\0') {
        snprintf(tmp, sizeof(tmp), "%s.tmp", g_rcfg_file);
        r = rcfg_read_file(g_rcfg_file, &c);
        if (r == 0) {
            loaded = 1;
        } else if (r < 0) {
            snprintf(bad, sizeof(bad), "%s.bad", g_rcfg_file);
            remove(bad);
            rename(g_rcfg_file, bad);
            ds_log("%s is not valid, kept as %s, using defaults", g_rcfg_file, bad);
        } else if (rcfg_read_file(tmp, &c) == 0) {
            loaded = 1;
            promote = 1;
            ds_log("restored the settings from %s", tmp);
        }
    }
    if (c.password[0] == '\0') {
        ds_random_text(c.password, 13);
        generated = 1;
    }
    if (g_rcfg_file[0] != '\0' && (!loaded || generated || promote)) {
        if (rcfg_save(&c) != 0)
            ds_log("cannot write %s, the settings will not persist", g_rcfg_file);
    }
    if (generated)
        ds_log("hotspot password generated: %s (change it: POST /api/config)", c.password);
    g_rcfg = c;
    g_rcfg_boot = c;
    g_rcfg_valid = 1;
    dataserver_rate_set(c.rate_mbit);
    g_rcfg_state = 2;
    return 0;
}

int dataserver_relay_config_get(dataserver_relay_config_t *out)
{
    if (g_rcfg_state != 2 || !g_rcfg_valid)
        return -1;
    pthread_mutex_lock(&g_rcfg_lock);
    *out = g_rcfg;
    pthread_mutex_unlock(&g_rcfg_lock);
    return 0;
}

/* Hotspot password from the serial console: -1 if it is not a valid WPA2
 * passphrase (8..63 printable characters, no quote or backslash), -2 if the
 * settings are not available or cannot be written. The hotspot takes it at the
 * next start, like every other hotspot setting. */
int dataserver_set_ap_password(const char *pass)
{
    dataserver_relay_config_t c;
    int r = 0;

    if (pass == NULL || !cfg_wpa_ok(pass))
        return -1;
    if (g_rcfg_state != 2 || !g_rcfg_valid)
        return -2;
    pthread_mutex_lock(&g_rcfg_lock);
    c = g_rcfg;
    strcpy(c.password, pass);
    if (rcfg_save(&c) != 0)
        r = -2;
    else
        g_rcfg = c;
    pthread_mutex_unlock(&g_rcfg_lock);
    return r;
}

int dataserver_set_adas(const char *addr, int port)
{
    dataserver_relay_config_t c;
    int r = 0;

    if (addr == NULL || port < -1 || port > 65535)
        return -1;
    if (g_rcfg_state != 2 || !g_rcfg_valid)
        return -2;
    pthread_mutex_lock(&g_rcfg_lock);
    c = g_rcfg;
    if (addr[0] == '\0' || strcmp(addr, "off") == 0) {
        c.adas_addr[0] = '\0';
    } else if (strlen(addr) < sizeof(c.adas_addr) && cfg_adas_ok(addr, c.eth_ip, c.eth_mask)) {
        strcpy(c.adas_addr, addr);
        if (port >= 0)
            c.adas_port = port;
    } else {
        r = -1;
    }
    if (r == 0) {
        if (rcfg_save(&c) != 0)
            r = -2;
        else
            g_rcfg = c;
    }
    pthread_mutex_unlock(&g_rcfg_lock);
    return r;
}

/* Hotspot channel from the serial console: -1 if the driver does not start it, -2 if the settings are not available
 * or cannot be written. Applies at the next start of the hotspot, like every other hotspot setting. */
int dataserver_set_ap_channel(int channel)
{
    dataserver_relay_config_t c;
    int r = 0;

    if (!cfg_channel_ok(channel))
        return -1;
    if (g_rcfg_state != 2 || !g_rcfg_valid)
        return -2;
    pthread_mutex_lock(&g_rcfg_lock);
    c = g_rcfg;
    c.channel = channel;
    if (rcfg_save(&c) != 0)
        r = -2;
    else
        g_rcfg = c;
    pthread_mutex_unlock(&g_rcfg_lock);
    return r;
}

static int http_h_config(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    const struct mg_request_info *ri = mg_get_request_info(conn);
    dataserver_relay_config_t c, boot;
    char body[512], out[512];
    int n, restart;

    (void)cbdata;
    if (!http_require_auth(conn))
        return 401;
    if (g_rcfg_state != 2 || !g_rcfg_valid)
        return http_reply(conn, 503, "configuration unavailable");
    if (strcmp(ri->request_method, "GET") == 0) {
        pthread_mutex_lock(&g_rcfg_lock);
        c = g_rcfg;
        boot = g_rcfg_boot;
        pthread_mutex_unlock(&g_rcfg_lock);
    } else if (strcmp(ri->request_method, "POST") == 0) {
        n = http_json_body(conn, body, sizeof(body));
        if (n < 0)
            return http_reply(conn, -n, n == -415 ? "send application/json" : "bad request");
        pthread_mutex_lock(&g_rcfg_lock);
        c = g_rcfg;
        if (rcfg_parse(body, (size_t)n, &c, 1) != 0) {
            pthread_mutex_unlock(&g_rcfg_lock);
            return http_reply(conn, 400,
                              "rejected: ssid, password, channel, rate_mbit, eth_ip, eth_mask, adas_addr (an address of the subnet of e0, or empty), adas_port, nothing is changed");
        }
        if (rcfg_save(&c) != 0) {
            pthread_mutex_unlock(&g_rcfg_lock);
            return http_reply(conn, 500, "cannot save the settings");
        }
        g_rcfg = c;
        boot = g_rcfg_boot;
        pthread_mutex_unlock(&g_rcfg_lock);
        dataserver_rate_set(c.rate_mbit);
    } else {
        return http_reply(conn, 405, "GET or POST");
    }
    restart = strcmp(c.ssid, boot.ssid) != 0 || strcmp(c.password, boot.password) != 0 ||
              c.channel != boot.channel || strcmp(c.eth_ip, boot.eth_ip) != 0 ||
              strcmp(c.eth_mask, boot.eth_mask) != 0 || strcmp(c.adas_addr, boot.adas_addr) != 0 ||
              c.adas_port != boot.adas_port;
    snprintf(out, sizeof(out),
             "{\"ssid\":\"%s\",\"channel\":%d,\"rate_mbit\":%u,\"eth_ip\":\"%s\",\"eth_mask\":\"%s\","
             "\"adas_addr\":\"%s\",\"adas_port\":%d,"
             "\"ap_ip\":\"%s\",\"password_set\":true,\"reboot_required\":%s}",
             c.ssid, c.channel, c.rate_mbit, c.eth_ip, c.eth_mask, c.adas_addr, c.adas_port, g_ap_ip,
             restart ? "true" : "false");
    return http_send_json(conn, out);
}

static int http_h_reboot(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    const struct mg_request_info *ri = mg_get_request_info(conn);

    (void)cbdata;
    if (!http_require_auth(conn))
        return 401;
    if (strcmp(ri->request_method, "POST") != 0)
        return http_reply(conn, 405, "POST only");
    if (g_reboot == NULL)
        return http_reply(conn, 501, "reboot is not available");
    http_send_json(conn, "{\"ok\":true}");
    g_reboot();
    return 200;
}

static int http_h_auth(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    char out[64];

    (void)cbdata;
    if (!http_require_auth(conn))
        return 401;
    snprintf(out, sizeof(out), "{\"user\":\"%s\"}", g_auth_user);
    return http_send_json(conn, out);
}

static int http_h_password(struct mg_connection *conn, void *cbdata)
{
    if (!http_lan_only(conn))
        return 403;
    const struct mg_request_info *ri = mg_get_request_info(conn);
    char body[256];
    jkv_t kv[JKV_MAX];
    const char *pw;
    int n, cnt;

    (void)cbdata;
    if (!http_require_auth(conn))
        return 401;
    if (strcmp(ri->request_method, "POST") != 0)
        return http_reply(conn, 405, "POST only");
    n = http_json_body(conn, body, sizeof(body));
    if (n < 0)
        return http_reply(conn, -n, n == -415 ? "send application/json" : "bad request");
    cnt = json_object(body, (size_t)n, kv, JKV_MAX);
    pw = cnt < 0 ? NULL : json_find(kv, cnt, "password");
    if (pw == NULL)
        return http_reply(conn, 400, "body must be {\"password\":\"...\"}");
    if (dataserver_set_password(pw) != 0)
        return http_reply(conn, 400, "password must be 8..63 printable characters without ':'");
    return http_send_json(conn, "{\"ok\":true}");
}

#define WS_MAX 3

static struct mg_connection *g_ws[WS_MAX];
static int g_ws_max;
static pthread_mutex_t g_ws_lock;
static int g_ws_thread_on;

static int ds_cpu_percent(void)
{
#ifdef LPKG_USING_CPU_USAGE
    return (int)(cpu_load_average() + 0.5f);
#else
    return -1;
#endif
}

static int ws_snapshot(char *buf, size_t cap)
{
    char nm[DSSTAT_JSON_MAX];
    int n = dsstat_snapshot(nm, sizeof(nm));

    if (n <= 0 || n >= (int)sizeof(nm))
        return -1;
    n = snprintf(buf, cap, "{\"t\":%llu,\"cpu\":%d,\"netmon\":%s}",
                 (unsigned long long)ds_ms(), ds_cpu_percent(), nm);
    return (n > 0 && n < (int)cap) ? n : -1;
}

static void ws_write(struct mg_connection *conn, const char *json, int n)
{
    mg_lock_connection(conn);
    (void)mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_TEXT, json, (size_t)n);
    mg_unlock_connection(conn);
}

static int ws_origin_ok(const struct mg_connection *conn)
{
    const char *origin = mg_get_header(conn, "Origin");
    const char *host = mg_get_header(conn, "Host");
    const char *p;
    size_t n;

    if (origin == NULL)
        return 1;
    if (host == NULL)
        return 0;
    p = strstr(origin, "://");
    if (p == NULL)
        return 0;
    p += 3;
    n = strlen(host);
    return strncmp(p, host, n) == 0 && p[n] == '\0';
}

static int ws_connect(const struct mg_connection *conn, void *cbdata)
{
    if (http_zone(mg_get_request_info(conn)) != ZONE_LAN)
        return 1;
    int i, used = 0;

    (void)cbdata;
    if (!ws_origin_ok(conn))
        return 1;
    pthread_mutex_lock(&g_ws_lock);
    for (i = 0; i < g_ws_max; i++) {
        if (g_ws[i] != NULL)
            used++;
    }
    pthread_mutex_unlock(&g_ws_lock);
    return used >= g_ws_max ? 1 : 0;
}

static void ws_ready(struct mg_connection *conn, void *cbdata)
{
    char json[3072];
    int i, n;

    (void)cbdata;
    pthread_mutex_lock(&g_ws_lock);
    for (i = 0; i < g_ws_max; i++) {
        if (g_ws[i] == NULL) {
            g_ws[i] = conn;
            break;
        }
    }
    pthread_mutex_unlock(&g_ws_lock);
    if (i == g_ws_max) {
        (void)mg_websocket_write(conn, MG_WEBSOCKET_OPCODE_CONNECTION_CLOSE, "", 0);
        return;
    }
    n = ws_snapshot(json, sizeof(json));
    if (n > 0)
        ws_write(conn, json, n);
}

static int ws_data(struct mg_connection *conn, int bits, char *data, size_t len, void *cbdata)
{
    (void)conn;
    (void)data;
    (void)len;
    (void)cbdata;
    return (bits & 0xf) == MG_WEBSOCKET_OPCODE_CONNECTION_CLOSE ? 0 : 1;
}

static void ws_close(const struct mg_connection *conn, void *cbdata)
{
    int i;

    (void)cbdata;
    pthread_mutex_lock(&g_ws_lock);
    for (i = 0; i < g_ws_max; i++) {
        if (g_ws[i] == conn)
            g_ws[i] = NULL;
    }
    pthread_mutex_unlock(&g_ws_lock);
}

static void *ws_pusher(void *arg)
{
    char json[3072];
    int i, n, any;

    (void)arg;
    for (;;) {
        ds_sleep_ms(1000);
        pthread_mutex_lock(&g_ws_lock);
        any = 0;
        for (i = 0; i < g_ws_max; i++) {
            if (g_ws[i] != NULL)
                any = 1;
        }
        if (any) {
            n = ws_snapshot(json, sizeof(json));
            for (i = 0; n > 0 && i < g_ws_max; i++) {
                if (g_ws[i] != NULL)
                    ws_write(g_ws[i], json, n);
            }
        }
        pthread_mutex_unlock(&g_ws_lock);
    }
    return NULL;
}

static void ws_start(int threads)
{
    pthread_attr_t attr;
    pthread_t t;

    g_ws_max = threads > 1 ? threads - 1 : 0;
    if (g_ws_max > WS_MAX)
        g_ws_max = WS_MAX;
    pthread_mutex_init(&g_ws_lock, NULL);
    if (g_ws_max == 0 || g_ws_thread_on)
        return;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 12288);
    if (pthread_create(&t, &attr, ws_pusher, NULL) == 0) {
        pthread_detach(t);
        g_ws_thread_on = 1;
    }
    pthread_attr_destroy(&attr);
}


/* ---- SHA-256 (FIPS 180-4): the integrity check of an upload --------------------
 * The body goes on to the module while it arrives and is never kept, so the board
 * cannot hold it back until the hash is known. It adds up the hash on the way,
 * compares it with the one the phone announced, and only a body that fits can be
 * committed afterwards (POST /adas/_upgrade/commit). What the module does with it
 * before the commit, and its signature check and rollback, are the module's. */
typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t n;
} sha256_t;

static const uint32_t k256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define SHA_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(sha256_t *c, const uint8_t *p)
{
    uint32_t w[64], a, b, d, e, f, g, h, cc, t1, t2;
    int i;

    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) |
               (uint32_t)p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = SHA_ROR(w[i - 15], 7) ^ SHA_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = SHA_ROR(w[i - 2], 17) ^ SHA_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);

        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
    e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (SHA_ROR(e, 6) ^ SHA_ROR(e, 11) ^ SHA_ROR(e, 25)) + ((e & f) ^ (~e & g)) + k256[i] + w[i];
        t2 = (SHA_ROR(a, 2) ^ SHA_ROR(a, 13) ^ SHA_ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

static void sha256_init(sha256_t *c)
{
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    memcpy(c->h, iv, sizeof(iv));
    c->len = 0;
    c->n = 0;
}

static void sha256_update(sha256_t *c, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;

    c->len += n;
    while (n > 0) {
        size_t k = 64 - c->n;

        if (k > n)
            k = n;
        memcpy(c->buf + c->n, p, k);
        c->n += k;
        p += k;
        n -= k;
        if (c->n == 64) {
            sha256_block(c, c->buf);
            c->n = 0;
        }
    }
}

static void sha256_final(sha256_t *c, uint8_t out[32])
{
    uint64_t bits = c->len * 8u;
    uint8_t pad = 0x80, zero = 0, lenb[8];
    int i;

    sha256_update(c, &pad, 1);
    while (c->n != 56)
        sha256_update(c, &zero, 1);
    for (i = 0; i < 8; i++)
        lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_update(c, lenb, 8);
    for (i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(c->h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(c->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(c->h[i] >> 8);
        out[4 * i + 3] = (uint8_t)c->h[i];
    }
}

static void sha256_hex(const uint8_t d[32], char out[65])
{
    static const char hx[] = "0123456789abcdef";
    int i;

    for (i = 0; i < 32; i++) {
        out[2 * i] = hx[d[i] >> 4];
        out[2 * i + 1] = hx[d[i] & 15];
    }
    out[64] = '\0';
}

/* exactly 64 hex digits, no blanks around: 0 on success */
static int sha256_parse(const char *s, uint8_t out[32])
{
    int i;

    if (s == NULL || strlen(s) != 64)
        return -1;
    for (i = 0; i < 64; i++) {
        char ch = s[i];
        int v;

        if (ch >= '0' && ch <= '9')
            v = ch - '0';
        else if (ch >= 'a' && ch <= 'f')
            v = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F')
            v = ch - 'A' + 10;
        else
            return -1;
        if (i % 2 == 0)
            out[i / 2] = (uint8_t)(v << 4);
        else
            out[i / 2] = (uint8_t)(out[i / 2] | v);
    }
    return 0;
}

/* the last upload whose hash fitted: the only thing a commit can refer to */
#define ADAS_COMMIT_NAME "_upgrade/commit"
#define ADAS_STATUS_NAME "_upgrade/status"
#define ADAS_COMMIT_TTL_MS (600u * 1000u)
static struct {
    int valid;
    uint8_t sha[32];
    long long bytes;
    uint64_t at_ms;
} g_up;
static unsigned g_up_ok, g_up_bad, g_up_commits;

/* ---- /adas/: the relay between the phones on the hotspot and the ADAS module -----
 * A phone cannot reach the ADAS module: the board does not route between the two
 * subnets. It asks the board for /adas/PATH, the board opens a TCP connection to the
 * module (one fixed address and port, plain HTTP), and hands the answer on while it
 * arrives. GET and HEAD fetch, PUT and POST upload (a firmware file, for instance);
 * nothing is stored on the board. */
#define ADAS_PREFIX "/adas/"
#define RELAY_MAX_STREAMS 2
#define RELAY_HEAD_MAX 4096
#define RELAY_CHUNK 4096
#define RELAY_ENC 1300
#define RELAY_REQ 1800
#define RELAY_OUT 1600

static pthread_mutex_t g_relay_lock = PTHREAD_MUTEX_INITIALIZER; /* the forwards of the port maps may already run when the web server is started */
static int g_relay_active;
static int g_relay_uploading;

static int relay_path_ok(const char *p);
static void tcp_relay_start(const dataserver_config_t *cfg);

static void relay_init(const dataserver_config_t *cfg)
{
    uint32_t a;
    dataserver_relay_config_t rc;
    const char *adas_a = cfg->adas_addr;
    int adas_p = cfg->adas_port;

    /* the module address is a setting of the board (stored with the others, changed at run time and kept over
     * a new firmware); what the build says is only where a board that was never set starts */
    (void)dataserver_relay_config_init(cfg);
    if (dataserver_relay_config_get(&rc) == 0) {
        adas_a = rc.adas_addr;
        adas_p = rc.adas_port;
    }

    g_relay_active = 0;
    g_relay_uploading = 0;
    g_adas_port = 0;
    g_relay_upload_max = cfg->relay_upload_max > 0 ? cfg->relay_upload_max : 0;
    g_relay_auth = cfg->relay_auth != 0;
    g_relay_upload_hash = cfg->relay_upload_hash != 0;
    {
        const char *cp = cfg->upgrade_commit_path != NULL ? cfg->upgrade_commit_path : "upgrade/commit";

        while (*cp == '/')
            cp++;
        if (*cp == '\0' || strlen(cp) >= sizeof(g_commit_path) || !relay_path_ok(cp)) {
            ds_log("relay: upgrade commit path '%s' cannot be used, taking upgrade/commit", cp);
            cp = "upgrade/commit";
        }
        strcpy(g_commit_path, cp);
    }
    memset(&g_up, 0, sizeof(g_up));
    g_up_ok = g_up_bad = g_up_commits = 0;
    g_adas_addr[0] = '\0';
    if (adas_a != NULL && strlen(adas_a) < sizeof(g_adas_addr) && ip4_parse(adas_a, &a) == 0) {
        strcpy(g_adas_addr, adas_a);
        if (adas_p > 0 && adas_p < 65536)
            g_adas_port = adas_p;
    }
    tcp_relay_start(cfg);
}

static int cidr_parse(const char *s, uint32_t *net, uint32_t *mask)
{
    char ip[16];
    const char *slash = strchr(s, '/');
    size_t n;
    uint32_t a;
    int len;

    if (slash == NULL || slash[1] < '0' || slash[1] > '9')
        return -1;
    n = (size_t)(slash - s);
    if (n == 0 || n >= sizeof(ip))
        return -1;
    memcpy(ip, s, n);
    ip[n] = '\0';
    len = atoi(slash + 1);
    if (ip4_parse(ip, &a) != 0 || len < 0 || len > 32)
        return -1;
    *mask = len == 0 ? 0u : 0xFFFFFFFFu << (32 - len);
    *net = a & *mask;
    return 0;
}

/* spec: "auto" = the Ethernet subnet of the boot settings and the hotspot
 * subnet; or "LAN_CIDR,AP_CIDR" (the host tests). If it cannot be read nothing
 * is in a zone, so the management routes stay closed. */
static void zones_init_inner(const char *spec)
{
    uint32_t ia, im, pa, pm;
    char lan[24];
    const char *comma;
    int ok = 0;

    g_zones_on = 0;
    if (spec == NULL || spec[0] == '\0')
        return;
    g_lan_net = 0;
    g_lan_mask = 0xFFFFFFFFu;
    g_ap_net = 0;
    g_ap_msk = 0xFFFFFFFFu;
    if (strcmp(spec, "auto") == 0) {
        const char *ip = "192.168.1.1", *mask = "255.255.255.0";

        if (g_rcfg_valid) {
            ip = g_rcfg_boot.eth_ip;
            mask = g_rcfg_boot.eth_mask;
        }
        if (ip4_parse(ip, &ia) == 0 && ip4_parse(mask, &im) == 0 && ip4_parse(g_ap_ip, &pa) == 0 &&
            ip4_parse(g_ap_mask, &pm) == 0) {
            g_lan_mask = im;
            g_lan_net = ia & im;
            g_ap_msk = pm;
            g_ap_net = pa & pm;
            ok = 1;
        }
    } else if ((comma = strchr(spec, ',')) != NULL && (size_t)(comma - spec) < sizeof(lan)) {
        memcpy(lan, spec, (size_t)(comma - spec));
        lan[comma - spec] = '\0';
        ok = cidr_parse(lan, &g_lan_net, &g_lan_mask) == 0 && cidr_parse(comma + 1, &g_ap_net, &g_ap_msk) == 0;
    }
    if (!ok) {
        ds_log("zones: cannot read '%s', the management routes stay closed", spec);
        g_lan_net = 0;
        g_lan_mask = 0xFFFFFFFFu;
        g_ap_net = 0;
        g_ap_msk = 0xFFFFFFFFu;
    }
    g_zones_on = 1;
}

static int g_zones_ready;

/* The forwards of the port maps listen from the moment e0 has its address, which can be before the web server has read the zones: until it has,
 * they turn everybody away (a zone that is not known is no zone to let in). */
static void zones_init(const char *spec)
{
    zones_init_inner(spec);
    __atomic_store_n(&g_zones_ready, 1, __ATOMIC_RELEASE);
}

static int zones_known(void)
{
    return __atomic_load_n(&g_zones_ready, __ATOMIC_ACQUIRE);
}

/* NAME as the client sent it (already decoded): no control characters, no
 * backslash, no empty or ".." segment, and no leading '/'. */
static int relay_path_ok(const char *p)
{
    const char *s = p;
    size_t i, n = strlen(p);

    if (n > 400 || p[0] == '/')
        return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];

        if (c < 0x20 || c == 0x7f || c == '\\')
            return 0;
    }
    while (*s != '\0') {
        const char *e = strchr(s, '/');
        size_t l = e != NULL ? (size_t)(e - s) : strlen(s);

        if (l == 2 && s[0] == '.' && s[1] == '.')
            return 0;
        if (l == 0 && e != NULL)
            return 0;
        s = e != NULL ? e + 1 : s + l;
    }
    return 1;
}

static int relay_encode(const char *in, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;

    for (; *in != '\0'; in++) {
        unsigned char c = (unsigned char)*in;

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~' || c == '/') {
            if (o + 2 > cap)
                return -1;
            out[o++] = (char)c;
        } else {
            if (o + 4 > cap)
                return -1;
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = '\0';
    return (int)o;
}

/* TCP connect to the ADAS module with a time limit, then 15 s for every read and write */
/* io_tmo_s: seconds every read and write on the module connection may take */
/* a TCP connection to this address (host byte order) and port: 4 s to connect, io_tmo_s for every read and write after that */
static int relay_connect_a(uint32_t a, int port, int io_tmo_s)
{
    struct sockaddr_in sa;
    struct timeval tv;
    fd_set wf;
    int fd, fl, err = 0;
    socklen_t el = sizeof(err);

    if (port <= 0)
        return -1;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
        close(fd);
        return -1;
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = htonl(a);
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return -1;
        }
        FD_ZERO(&wf);
        FD_SET(fd, &wf);
        tv.tv_sec = 4;
        tv.tv_usec = 0;
        if (select(fd + 1, NULL, &wf, NULL, &tv) <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) < 0 ||
            err != 0) {
            close(fd);
            return -1;
        }
    }
    (void)fcntl(fd, F_SETFL, fl);
    tv.tv_sec = io_tmo_s;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return fd;
}

static int relay_connect_port(int port, int io_tmo_s)
{
    uint32_t a;

    if (ip4_parse(g_adas_addr, &a) != 0)
        return -1;
    return relay_connect_a(a, port, io_tmo_s);
}

static int relay_connect(int io_tmo_s)
{
    return relay_connect_port(g_adas_port, io_tmo_s);
}

static int relay_send_all(int fd, const char *buf, size_t n)
{
    while (n > 0) {
        int k = (int)send(fd, buf, n, 0);

        if (k <= 0)
            return -1;
        buf += k;
        n -= (size_t)k;
    }
    return 0;
}

static int ci_prefix(const char *line, const char *name)
{
    for (; *name != '\0'; name++, line++) {
        char c = *line;

        if (c >= 'A' && c <= 'Z')
            c = (char)(c + 32);
        if (c != *name)
            return 0;
    }
    return 1;
}

static const char *relay_reason(int code)
{
    switch (code) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 301: return "Moved Permanently";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 416: return "Range Not Satisfiable";
    case 422: return "Unprocessable Entity";
    default: return "Error";
    }
}

static int relay_range_ok(const char *r)
{
    size_t n = strlen(r), i;

    if (n < 7 || n > 100 || strncmp(r, "bytes=", 6) != 0)
        return 0;
    for (i = 6; i < n; i++) {
        if (!((r[i] >= '0' && r[i] <= '9') || r[i] == '-' || r[i] == ',' || r[i] == ' '))
            return 0;
    }
    return 1;
}

static int relay_code_ok(int c)
{
    return c == 200 || c == 201 || c == 202 || c == 204 || c == 206 || c == 301 || c == 304 || c == 400 || c == 404 ||
           c == 409 || c == 413 || c == 415 || c == 416 || c == 422;
}

static int relay_ct_ok(const char *v)
{
    size_t i, n;

    if (v == NULL)
        return 0;
    n = strlen(v);
    if (n == 0 || n > 100)
        return 0;
    for (i = 0; i < n; i++) {
        if ((unsigned char)v[i] < 0x20 || (unsigned char)v[i] > 0x7e)
            return 0;
    }
    return 1;
}

/* ---- a TCP relay that does not look into what it carries (Modbus/TCP and the like) ---------
 * For each rule "LPORT>MPORT" the board listens on LPORT. A phone on the hotspot connects to it, the board
 * connects to the ADAS module at MPORT (the address of the module is the one of the relay above) and hands
 * the bytes on, both ways, as they are. Nothing is stored. Because it looks at nothing, three things stand
 * in front of it:
 *  - the zone: only the hotspot side is let in (everybody, if the zones are off); the rest is closed at once;
 *  - the door: a phone has to log in first (POST /adas/_tcp/door, the digest login), which opens the door for
 *    its address for tcp_relay_door_s seconds; a connection that finds the door shut is closed at once;
 *    one that is already through stays through;
 *  - the limits: tcp_relay_max connections at a time, and one that carries nothing for tcp_relay_idle_s
 *    seconds is closed.
 * When one side closes, the other side gets what is still on its way and is then shut for writing. */
#define TCP_RULES_MAX 4
#define TCP_DOORS_MAX 8
#define TCP_BUF 1460
#define TCP_DOOR_NAME "_tcp/door"
#define TCP_STATUS_NAME "_tcp/status"

typedef struct {
    int lport, mport, fd;
} tcp_rule_t;
typedef struct {
    uint32_t ip;
    uint64_t until_ms;
} tcp_door_t;
typedef struct {
    int c, mport;
    uint32_t dst; /* a forward (port map): the address of the other end, network byte order; 0 = the ADAS module */
} tcp_job_t;

static tcp_rule_t g_tcp_rule[TCP_RULES_MAX];
static int g_tcp_nrules, g_tcp_started;
static tcp_door_t g_tcp_door[TCP_DOORS_MAX];
static int g_tcp_active, g_tcp_max = 4, g_tcp_idle_s = 60, g_tcp_door_s = 120;

static int tcp_idle_s(void)
{
    return __atomic_load_n(&g_tcp_idle_s, __ATOMIC_RELAXED);
}
static unsigned g_tcp_accepted, g_tcp_no_door, g_tcp_refused_zone, g_tcp_busy, g_tcp_module_down;
static unsigned long long g_tcp_up, g_tcp_down;
static int g_fwd_active, g_fwd_max = 4;
static unsigned g_fwd_unreachable;

/* "502>502,8502>502": 0 = rules read, -1 = they cannot be read (then nothing is opened) */
static int tcp_rules_parse(const char *s, int http_port, int file_port)
{
    int n = 0, i;

    g_tcp_nrules = 0;
    while (s != NULL && *s != '\0') {
        char *e;
        long l, m;

        while (*s == ' ' || *s == ',')
            s++;
        if (*s == '\0')
            break;
        l = strtol(s, &e, 10);
        if (e == s || *e != '>')
            return -1;
        s = e + 1;
        m = strtol(s, &e, 10);
        if (e == s || (*e != ',' && *e != ' ' && *e != '\0'))
            return -1;
        s = e;
        if (l < 1 || l > 65535 || m < 1 || m > 65535 || l == http_port || l == file_port || n >= TCP_RULES_MAX)
            return -1;
        for (i = 0; i < n; i++) {
            if (g_tcp_rule[i].lport == l)
                return -1;
        }
        g_tcp_rule[n].lport = (int)l;
        g_tcp_rule[n].mport = (int)m;
        g_tcp_rule[n].fd = -1;
        n++;
    }
    g_tcp_nrules = n;
    return n;
}

static int tcp_door_is_open(uint32_t ip, uint64_t now)
{
    int i;

    for (i = 0; i < TCP_DOORS_MAX; i++) {
        if (g_tcp_door[i].until_ms > now && g_tcp_door[i].ip == ip)
            return 1;
    }
    return 0;
}

/* opens (or keeps open) the door for this address: 1, or 0 if all doors are taken by others */
static int tcp_door_open(uint32_t ip)
{
    uint64_t now = ds_ms();
    int i, slot = -1;

    pthread_mutex_lock(&g_relay_lock);
    for (i = 0; i < TCP_DOORS_MAX; i++) {
        if (g_tcp_door[i].until_ms > now && g_tcp_door[i].ip == ip) {
            slot = i;
            break;
        }
        if (slot < 0 && g_tcp_door[i].until_ms <= now)
            slot = i;
    }
    if (slot >= 0) {
        g_tcp_door[slot].ip = ip;
        g_tcp_door[slot].until_ms = now + (uint64_t)g_tcp_door_s * 1000u;
    }
    pthread_mutex_unlock(&g_relay_lock);
    return slot >= 0;
}

static void *tcp_pump(void *arg)
{
    tcp_job_t job = *(tcp_job_t *)arg;
    int c = job.c, m, c_open = 1, m_open = 1;
    unsigned long long up = 0, down = 0;
    uint64_t last = ds_ms();
    struct timeval tv;
    char *buf;

    free(arg);
    m = job.dst != 0 ? relay_connect_a(ntohl(job.dst), job.mport, tcp_idle_s()) : relay_connect_port(job.mport, tcp_idle_s());
    buf = m >= 0 ? (char *)malloc(TCP_BUF) : NULL;
    if (m < 0) {
        pthread_mutex_lock(&g_relay_lock);
        if (job.dst != 0)
            g_fwd_unreachable++;
        else
            g_tcp_module_down++;
        pthread_mutex_unlock(&g_relay_lock);
    }
    tv.tv_sec = tcp_idle_s();
    tv.tv_usec = 0;
    setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    while (buf != NULL && (c_open || m_open)) {
        fd_set rf;
        int mx = -1, r, k;

        FD_ZERO(&rf);
        if (c_open) {
            FD_SET(c, &rf);
            mx = c;
        }
        if (m_open) {
            FD_SET(m, &rf);
            if (m > mx)
                mx = m;
        }
        tv.tv_sec = 1;
        tv.tv_usec = 0;
        r = select(mx + 1, &rf, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0) {
            if (ds_ms() - last > (uint64_t)tcp_idle_s() * 1000u)
                break;
            continue;
        }
        if (c_open && FD_ISSET(c, &rf)) {
            k = (int)recv(c, buf, TCP_BUF, 0);
            if (k <= 0) {
                c_open = 0;
                shutdown(m, SHUT_WR);
            } else {
                if (relay_send_all(m, buf, (size_t)k) != 0)
                    break;
                up += (unsigned)k;
                last = ds_ms();
            }
        }
        if (m_open && FD_ISSET(m, &rf)) {
            k = (int)recv(m, buf, TCP_BUF, 0);
            if (k <= 0) {
                m_open = 0;
                shutdown(c, SHUT_WR);
            } else {
                if (relay_send_all(c, buf, (size_t)k) != 0)
                    break;
                down += (unsigned)k;
                last = ds_ms();
            }
        }
    }
    free(buf);
    if (m >= 0)
        close(m);
    close(c);
    pthread_mutex_lock(&g_relay_lock);
    if (job.dst != 0) {
        g_fwd_active--;
    } else {
        g_tcp_up += up;
        g_tcp_down += down;
        g_tcp_active--;
    }
    pthread_mutex_unlock(&g_relay_lock);
    return NULL;
}

static void tcp_admit(int c, uint32_t ip, int idx)
{
    uint64_t now = ds_ms();
    int why = 0;
    tcp_job_t *job;
    pthread_attr_t attr;
    pthread_t t;

    pthread_mutex_lock(&g_relay_lock);
    if (!zones_known() || (g_zones_on && zone_of_ip(ip) != ZONE_AP)) {
        g_tcp_refused_zone++;
        why = 1;
    } else if (!tcp_door_is_open(ip, now)) {
        g_tcp_no_door++;
        why = 2;
    } else if (g_tcp_active >= g_tcp_max) {
        g_tcp_busy++;
        why = 3;
    } else {
        g_tcp_active++;
        g_tcp_accepted++;
    }
    pthread_mutex_unlock(&g_relay_lock);
    if (why != 0) {
        close(c);
        return;
    }
    job = (tcp_job_t *)malloc(sizeof(*job));
    if (job != NULL) {
        job->c = c;
        job->mport = g_tcp_rule[idx].mport;
        job->dst = 0;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 10240);
        if (pthread_create(&t, &attr, tcp_pump, job) == 0) {
            pthread_detach(t);
            pthread_attr_destroy(&attr);
            return;
        }
        pthread_attr_destroy(&attr);
        free(job);
    }
    close(c);
    pthread_mutex_lock(&g_relay_lock);
    g_tcp_active--;
    pthread_mutex_unlock(&g_relay_lock);
}

static void *tcp_acceptor(void *arg)
{
    int idx = (int)(intptr_t)arg;

    for (;;) {
        struct sockaddr_in pa;
        socklen_t l = sizeof(pa);
        int c = accept(g_tcp_rule[idx].fd, (struct sockaddr *)&pa, &l);

        if (c < 0) {
            if (errno != EINTR)
                ds_sleep_ms(100);
            continue;
        }
        tcp_admit(c, ntohl(pa.sin_addr.s_addr), idx);
    }
    return NULL;
}

static void tcp_relay_start(const dataserver_config_t *cfg)
{
    int i, ok = 0;

    if (g_tcp_started)
        return;
    g_tcp_max = cfg->tcp_relay_max > 0 ? (cfg->tcp_relay_max > 8 ? 8 : cfg->tcp_relay_max) : 4;
    __atomic_store_n(&g_tcp_idle_s, cfg->tcp_relay_idle_s > 0 ? cfg->tcp_relay_idle_s : 60, __ATOMIC_RELAXED);
    __atomic_store_n(&g_fwd_max, cfg->portmap_tcp_max > 0 ? (cfg->portmap_tcp_max > 8 ? 8 : cfg->portmap_tcp_max) : 4, __ATOMIC_RELAXED);
    g_tcp_door_s = cfg->tcp_relay_door_s > 0 ? cfg->tcp_relay_door_s : 120;
    if (cfg->tcp_relay_rules == NULL || cfg->tcp_relay_rules[0] == '\0')
        return;
    if (g_adas_addr[0] == '\0') {
        ds_log("tcp relay: there is no ADAS module address, the relay stays off");
        return;
    }
    if (tcp_rules_parse(cfg->tcp_relay_rules, cfg->http_port, cfg->port) < 0) {
        ds_log("tcp relay: the rules '%s' cannot be read, the relay stays off", cfg->tcp_relay_rules);
        g_tcp_nrules = 0;
        return;
    }
    for (i = 0; i < g_tcp_nrules; i++) {
        pthread_attr_t attr;
        pthread_t t;

        g_tcp_rule[i].fd = create_listen(g_tcp_rule[i].lport);
        if (g_tcp_rule[i].fd < 0) {
            ds_log("tcp relay: port %d cannot be opened", g_tcp_rule[i].lport);
            g_tcp_rule[i].lport = 0;
            continue;
        }
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 8192);
        if (pthread_create(&t, &attr, tcp_acceptor, (void *)(intptr_t)i) == 0) {
            pthread_detach(t);
            ok++;
        } else {
            close(g_tcp_rule[i].fd);
            g_tcp_rule[i].lport = 0;
        }
        pthread_attr_destroy(&attr);
    }
    g_tcp_started = ok > 0;
    if (!g_tcp_started)
        g_tcp_nrules = 0;
    else
        ds_log("tcp relay: %d port(s) to %s, %d connections, %d s idle, door open %d s", ok, g_adas_addr, g_tcp_max,
               g_tcp_idle_s, g_tcp_door_s);
}

/* ---- port maps as TCP forwards ---------------------------------------------------------------------------------------
 * A port map of the router console ("portmap add TCP 8080 192.168.169.5 80") asks for what a NAT engine does: a connection to a port of
 * the uplink is passed on to a client of the hotspot. The lwIP of this SDK has no such engine, so the gateway does it the way it does the
 * TCP relay above: it listens on the address of e0, connects to the client and hands the bytes on both ways as they are, storing nothing.
 * Only the Ethernet side is let in (everybody if the zones are off), at most g_fwd_max connections at a time, a connection that carries
 * nothing is closed after g_tcp_idle_s. UDP has no counterpart here. The router modules reach this through ip_portmap_add (ds_compat.c). */
#define FWD_MAX 8

typedef struct {
    int fd;
    uint32_t dst; /* network byte order */
    uint16_t port, dport;
    unsigned accepted, refused;
} fwd_t;

static fwd_t g_fwd[FWD_MAX];
static pthread_mutex_t g_fwd_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_fwd_started, g_fwd_ready;

static void fwd_ready_locked(void)
{
    int i;

    if (g_fwd_ready)
        return;
    for (i = 0; i < FWD_MAX; i++)
        g_fwd[i].fd = -1;
    g_fwd_ready = 1;
}

static int fwd_listen(uint32_t bind_nbo, int port)
{
    struct sockaddr_in a;
    int opt = 1, fl, fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return -1;
    if (fd >= FD_SETSIZE) {
        close(fd);
        return -1;
    }
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
        close(fd);
        return -1;
    }
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = bind_nbo;
    a.sin_port = htons((uint16_t)port);
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0 || listen(fd, 3) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void fwd_admit(int c, uint32_t ip, int slot, uint32_t dst, uint16_t dport)
{
    int why = 0;
    tcp_job_t *job;
    pthread_attr_t attr;
    pthread_t t;

    pthread_mutex_lock(&g_relay_lock);
    if (!zones_known() || (g_zones_on && zone_of_ip(ip) != ZONE_LAN))
        why = 1;
    else if (g_fwd_active >= __atomic_load_n(&g_fwd_max, __ATOMIC_RELAXED))
        why = 2;
    else
        g_fwd_active++;
    pthread_mutex_unlock(&g_relay_lock);
    pthread_mutex_lock(&g_fwd_lock);
    if (why != 0)
        g_fwd[slot].refused++;
    else
        g_fwd[slot].accepted++;
    pthread_mutex_unlock(&g_fwd_lock);
    if (why != 0) {
        close(c);
        return;
    }
    job = (tcp_job_t *)malloc(sizeof(*job));
    if (job != NULL) {
        job->c = c;
        job->mport = dport;
        job->dst = dst;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 10240);
        if (pthread_create(&t, &attr, tcp_pump, job) == 0) {
            pthread_detach(t);
            pthread_attr_destroy(&attr);
            return;
        }
        pthread_attr_destroy(&attr);
        free(job);
    }
    close(c);
    pthread_mutex_lock(&g_relay_lock);
    g_fwd_active--;
    pthread_mutex_unlock(&g_relay_lock);
}

/* one thread for all listeners: the table changes while it runs, so it looks at it again every 200 ms */
static void *fwd_acceptor(void *arg)
{
    (void)arg;
    for (;;) {
        fd_set rf;
        struct timeval tv;
        int mx = -1, i;

        FD_ZERO(&rf);
        pthread_mutex_lock(&g_fwd_lock);
        for (i = 0; i < FWD_MAX; i++) {
            if (g_fwd[i].fd >= 0) {
                FD_SET(g_fwd[i].fd, &rf);
                if (g_fwd[i].fd > mx)
                    mx = g_fwd[i].fd;
            }
        }
        pthread_mutex_unlock(&g_fwd_lock);
        if (mx < 0) {
            ds_sleep_ms(200);
            continue;
        }
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        if (select(mx + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        for (i = 0; i < FWD_MAX; i++) {
            struct sockaddr_in pa;
            socklen_t l = sizeof(pa);
            uint32_t dst;
            uint16_t dport;
            int c;

            pthread_mutex_lock(&g_fwd_lock);
            if (g_fwd[i].fd < 0 || !FD_ISSET(g_fwd[i].fd, &rf)) {
                pthread_mutex_unlock(&g_fwd_lock);
                continue;
            }
            c = accept(g_fwd[i].fd, (struct sockaddr *)&pa, &l);
            dst = g_fwd[i].dst;
            dport = g_fwd[i].dport;
            pthread_mutex_unlock(&g_fwd_lock);
            if (c >= 0)
                fwd_admit(c, ntohl(pa.sin_addr.s_addr), i, dst, dport);
        }
    }
    return NULL;
}

/* 1 = the board listens on bind:port (bind 0 = every address) and passes what comes on to dst:dport; 0 = it does not */
int ds_tcpfwd_add(uint32_t bind, uint16_t port, uint32_t dst, uint16_t dport)
{
    int i, slot = -1, fd;

    pthread_mutex_lock(&g_fwd_lock);
    fwd_ready_locked();
    for (i = 0; i < FWD_MAX; i++) {
        if (g_fwd[i].fd >= 0 && g_fwd[i].port == port) {
            close(g_fwd[i].fd); /* the same port again: the new map replaces the old */
            g_fwd[i].fd = -1;
            slot = i;
            break;
        }
    }
    for (i = 0; slot < 0 && i < FWD_MAX; i++) {
        if (g_fwd[i].fd < 0)
            slot = i;
    }
    if (slot < 0) {
        pthread_mutex_unlock(&g_fwd_lock);
        ds_log("port map: all %d places for forwards are taken", FWD_MAX);
        return 0;
    }
    fd = fwd_listen(bind, port);
    if (fd < 0) {
        pthread_mutex_unlock(&g_fwd_lock);
        ds_log("port map: cannot listen on port %u (taken, or the address is not here)", (unsigned)port);
        return 0;
    }
    g_fwd[slot].fd = fd;
    g_fwd[slot].dst = dst;
    g_fwd[slot].port = port;
    g_fwd[slot].dport = dport;
    g_fwd[slot].accepted = g_fwd[slot].refused = 0;
    if (!g_fwd_started) {
        pthread_attr_t attr;
        pthread_t t;

        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 8192);
        if (pthread_create(&t, &attr, fwd_acceptor, NULL) == 0) {
            pthread_detach(t);
            g_fwd_started = 1;
        }
        pthread_attr_destroy(&attr);
        if (!g_fwd_started) {
            close(fd);
            g_fwd[slot].fd = -1;
            pthread_mutex_unlock(&g_fwd_lock);
            return 0;
        }
    }
    pthread_mutex_unlock(&g_fwd_lock);
    return 1;
}

int ds_tcpfwd_remove(uint16_t port)
{
    int i, done = 0;

    pthread_mutex_lock(&g_fwd_lock);
    fwd_ready_locked();
    for (i = 0; i < FWD_MAX; i++) {
        if (g_fwd[i].fd >= 0 && g_fwd[i].port == port) {
            close(g_fwd[i].fd);
            g_fwd[i].fd = -1;
            done = 1;
        }
    }
    pthread_mutex_unlock(&g_fwd_lock);
    return done;
}

/* 1 if this port is being forwarded, with the connections taken and the ones turned away */
int ds_tcpfwd_info(uint16_t port, unsigned *accepted, unsigned *refused)
{
    int i, found = 0;

    pthread_mutex_lock(&g_fwd_lock);
    fwd_ready_locked();
    for (i = 0; i < FWD_MAX; i++) {
        if (g_fwd[i].fd >= 0 && g_fwd[i].port == port) {
            found = 1;
            if (accepted != NULL)
                *accepted = g_fwd[i].accepted;
            if (refused != NULL)
                *refused = g_fwd[i].refused;
        }
    }
    pthread_mutex_unlock(&g_fwd_lock);
    return found;
}

/* POST /adas/_tcp/door: the login opens the door of the TCP relay for the address of the phone */
static int __attribute__((noinline)) relay_tcp_door(struct mg_connection *conn, const struct mg_request_info *ri)
{
    char json[160];
    uint32_t ip;
    int n, i;

    if (g_tcp_nrules <= 0)
        return http_reply(conn, 404, "the TCP relay is not configured");
    if (strcmp(ri->request_method, "POST") != 0)
        return http_reply(conn, 405, "POST");
    if (!http_require_auth(conn))
        return 401;
    if (ri->content_length > 0)
        return http_reply(conn, 400, "a door request has no body");
    if (ip4_parse(ri->remote_addr, &ip) != 0 || !tcp_door_open(ip))
        return http_reply(conn, 503, "no door is free, try again in a moment");
    n = snprintf(json, sizeof(json), "{\"open_for_s\":%d,\"ports\":[", g_tcp_door_s);
    for (i = 0; i < g_tcp_nrules && n < (int)sizeof(json) - 12; i++)
        n += snprintf(json + n, sizeof(json) - (size_t)n, "%s%d", i > 0 ? "," : "", g_tcp_rule[i].lport);
    n += snprintf(json + n, sizeof(json) - (size_t)n, "]}");
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\n"
              "Content-Length: %d\r\n\r\n%s", n, json);
    return 200;
}

/* GET /adas/_tcp/status */
static int __attribute__((noinline)) relay_tcp_status(struct mg_connection *conn, const struct mg_request_info *ri)
{
    char json[620];
    uint64_t now = ds_ms();
    uint32_t ip = 0;
    int n, i, doors = 0, active, mine = 0;
    unsigned acc, nodoor, zone, busy, down_m;
    unsigned long long up, down;

    if (g_tcp_nrules <= 0)
        return http_reply(conn, 404, "the TCP relay is not configured");
    if (!http_require_auth(conn))
        return 401;
    (void)ip4_parse(ri->remote_addr, &ip);
    pthread_mutex_lock(&g_relay_lock);
    for (i = 0; i < TCP_DOORS_MAX; i++) {
        if (g_tcp_door[i].until_ms > now) {
            doors++;
            if (g_tcp_door[i].ip == ip)
                mine = (int)((g_tcp_door[i].until_ms - now) / 1000u) + 1;
        }
    }
    active = g_tcp_active;
    acc = g_tcp_accepted;
    nodoor = g_tcp_no_door;
    zone = g_tcp_refused_zone;
    busy = g_tcp_busy;
    down_m = g_tcp_module_down;
    up = g_tcp_up;
    down = g_tcp_down;
    pthread_mutex_unlock(&g_relay_lock);
    n = snprintf(json, sizeof(json), "{\"rules\":[");
    for (i = 0; i < g_tcp_nrules && n < 200; i++)
        n += snprintf(json + n, sizeof(json) - (size_t)n, "%s{\"listen\":%d,\"module\":%d}", i > 0 ? "," : "",
                      g_tcp_rule[i].lport, g_tcp_rule[i].mport);
    n += snprintf(json + n, sizeof(json) - (size_t)n,
                  "],\"max\":%d,\"idle_s\":%d,\"door_s\":%d,\"your_door_s\":%d,\"doors_open\":%d,\"active\":%d,"
                  "\"accepted\":%u,\"refused_no_door\":%u,\"refused_zone\":%u,\"refused_busy\":%u,"
                  "\"module_unreachable\":%u,\"bytes_to_module\":%llu,\"bytes_to_phone\":%llu}",
                  g_tcp_max, g_tcp_idle_s, g_tcp_door_s, mine, doors, active, acc, nodoor, zone, busy, down_m, up, down);
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\n"
              "Content-Length: %d\r\n\r\n%s", n, json);
    return 200;
}

/* GET /adas/_upgrade/status: what a commit could refer to right now. The board answers it
 * itself, the module is not asked. */
static int __attribute__((noinline)) relay_up_status(struct mg_connection *conn)
{
    char json[420], hex[65];
    int verified, n;
    long long bytes, age_s = 0;
    unsigned ok, bad, commits;
    uint64_t now = ds_ms();

    pthread_mutex_lock(&g_relay_lock);
    verified = g_up.valid && now - g_up.at_ms <= ADAS_COMMIT_TTL_MS;
    sha256_hex(g_up.sha, hex);
    bytes = g_up.bytes;
    if (g_up.valid)
        age_s = (long long)((now - g_up.at_ms) / 1000u);
    ok = g_up_ok;
    bad = g_up_bad;
    commits = g_up_commits;
    pthread_mutex_unlock(&g_relay_lock);
    n = snprintf(json, sizeof(json),
                 "{\"verified\":%s,\"sha256\":%s%s%s,\"bytes\":%lld,\"age_s\":%lld,\"valid_for_s\":%u,"
                 "\"hash_required\":%s,\"uploads_ok\":%u,\"uploads_hash_mismatch\":%u,\"commits\":%u}",
                 verified ? "true" : "false", verified ? "\"" : "", verified ? hex : "null", verified ? "\"" : "",
                 verified ? bytes : 0, verified ? age_s : 0, (unsigned)(ADAS_COMMIT_TTL_MS / 1000u),
                 g_relay_upload_hash ? "true" : "false", ok, bad, commits);
    mg_printf(conn,
              "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\n"
              "Content-Length: %d\r\n\r\n%s", n, json);
    return 200;
}

static int http_h_adas_redirect(struct mg_connection *conn, void *cbdata)
{
    (void)cbdata;
    if (http_zone(mg_get_request_info(conn)) == ZONE_OTHER)
        return http_reply(conn, 403, "not for this network");
    mg_printf(conn, "HTTP/1.1 301 Moved Permanently\r\nLocation: /adas/\r\nContent-Length: 0\r\n\r\n");
    return 301;
}

/* The upload slot is given back before any answer goes to the phone: a phone that has its answer starts
 * the next request at once (the commit follows the upload), and that must not meet "busy". */
static void relay_upload_release(int *uploading)
{
    if (*uploading) {
        pthread_mutex_lock(&g_relay_lock);
        g_relay_uploading = 0;
        pthread_mutex_unlock(&g_relay_lock);
        *uploading = 0;
    }
}

static int http_h_adas(struct mg_connection *conn, void *cbdata)
{
    const struct mg_request_info *ri = mg_get_request_info(conn);
    const char *path = ri->local_uri + strlen(ADAS_PREFIX);
    const char *range;
    char *mem = NULL, *mem2 = NULL, *enc = NULL, *req = NULL, *out = NULL, *hb = NULL, *cb = NULL;
    int head_only, fd = -1, code = 502, n, got_cl = 0, active = 0, upload = 0, uploading = 0;
    int commit = 0, hashed = 0, status = 0;
    uint8_t want[32];
    sha256_t *sc = NULL; /* on the heap: a worker thread has 64 KB of stack */
    long long cl = -1, sent = 0;
    size_t have = 0, head_len = 0, off, pos, i;

    (void)cbdata;
    if (http_zone(ri) == ZONE_OTHER)
        return http_reply(conn, 403, "not for this network");
    if (strcmp(path, TCP_DOOR_NAME) == 0)
        return relay_tcp_door(conn, ri);
    if (strcmp(path, TCP_STATUS_NAME) == 0 && strcmp(ri->request_method, "GET") == 0)
        return relay_tcp_status(conn, ri);
    upload = strcmp(ri->request_method, "PUT") == 0 || strcmp(ri->request_method, "POST") == 0;
    if (!upload && strcmp(ri->request_method, "GET") != 0 && strcmp(ri->request_method, "HEAD") != 0)
        return http_reply(conn, 405, "GET or HEAD");
    if (upload && g_relay_upload_max <= 0)
        return http_reply(conn, 405, "GET or HEAD");
    if (g_adas_port <= 0)
        return http_reply(conn, 404, "the ADAS relay is not configured");
    commit = upload && strcmp(path, ADAS_COMMIT_NAME) == 0;
    status = !upload && strcmp(path, ADAS_STATUS_NAME) == 0;
    if (commit && strcmp(ri->request_method, "POST") != 0)
        return http_reply(conn, 405, "POST");
    /* an upload can change what the module runs: it always needs the login */
    if ((g_relay_auth || upload || status) && !http_require_auth(conn))
        return 401;
    if (status)
        return relay_up_status(conn);
    if (!relay_path_ok(path))
        return http_reply(conn, 400, "bad path");
    if (upload) {
        const char *hh = mg_get_header(conn, "X-Content-SHA256");

        if (commit) {
            if (ri->content_length != 0)
                return http_reply(conn, 400, "a commit has no body");
        } else {
            if (ri->content_length < 0)
                return http_reply(conn, 411, "Content-Length is needed");
            if (ri->content_length > g_relay_upload_max)
                return http_reply(conn, 413, "larger than the upload limit");
        }
        if (hh != NULL) {
            if (sha256_parse(hh, want) != 0)
                return http_reply(conn, 400, "X-Content-SHA256 must be 64 hex digits");
            hashed = 1;
        } else if (commit || g_relay_upload_hash) {
            return http_reply(conn, 428, "X-Content-SHA256 is needed");
        }
        if (commit) {
            int fits;

            pthread_mutex_lock(&g_relay_lock);
            fits = g_up.valid && memcmp(g_up.sha, want, sizeof(want)) == 0 && ds_ms() - g_up.at_ms <= ADAS_COMMIT_TTL_MS;
            pthread_mutex_unlock(&g_relay_lock);
            if (!fits)
                return http_reply(conn, 409, "no checked upload with this SHA-256, or it is too old: upload again");
            path = g_commit_path;
        }
    }
    head_only = strcmp(ri->request_method, "HEAD") == 0;
    pthread_mutex_lock(&g_relay_lock);
    if (g_relay_active < RELAY_MAX_STREAMS && !(upload && g_relay_uploading)) {
        g_relay_active++;
        if (upload) {
            g_relay_uploading = 1;
            uploading = 1;
            if (!commit)
                g_up.valid = 0; /* what was checked before cannot be committed any more */
        }
        active = 1;
    }
    pthread_mutex_unlock(&g_relay_lock);
    if (!active)
        return http_reply(conn, 503, "busy, try again in a moment");

    /* the buffers are on the heap: a worker thread has 64 KB of stack, and
     * handle_request and an error reply already use about 25 KB of it */
    mem = (char *)malloc(RELAY_ENC + RELAY_OUT);
    mem2 = (char *)malloc(RELAY_REQ + RELAY_HEAD_MAX + 1 + RELAY_CHUNK);
    if (mem != NULL && mem2 != NULL) {
        enc = mem;
        out = enc + RELAY_ENC;
        req = mem2;
        hb = req + RELAY_REQ;
        cb = hb + RELAY_HEAD_MAX + 1;
    }
    if (mem == NULL || mem2 == NULL) {
        relay_upload_release(&uploading);
        code = http_reply(conn, 503, "out of memory");
        goto done;
    }
    enc[0] = '/';
    if (relay_encode(path, enc + 1, RELAY_ENC - 1) < 0) {
        relay_upload_release(&uploading);
        code = http_reply(conn, 400, "path too long");
        goto done;
    }
    range = mg_get_header(conn, "Range");
    if (upload) {
        const char *ct = mg_get_header(conn, "Content-Type");
        int ct_ok = relay_ct_ok(ct);

        if (hashed)
            sha256_hex(want, hb); /* hb is not in use before the module answers */
        n = snprintf(req, RELAY_REQ,
                     "%s %s HTTP/1.0\r\nHost: adas\r\nConnection: close\r\nContent-Length: %lld\r\n%s%s%s%s%s%s\r\n",
                     ri->request_method, enc, (long long)ri->content_length, hashed ? "X-Content-SHA256: " : "",
                     hashed ? hb : "", hashed ? "\r\n" : "", ct_ok ? "Content-Type: " : "", ct_ok ? ct : "",
                     ct_ok ? "\r\n" : "");
    } else {
        n = snprintf(req, RELAY_REQ, "%s %s HTTP/1.0\r\nHost: adas\r\nConnection: close\r\n%s%s%s\r\n",
                     head_only ? "HEAD" : "GET", enc, range != NULL && relay_range_ok(range) ? "Range: " : "",
                     range != NULL && relay_range_ok(range) ? range : "",
                     range != NULL && relay_range_ok(range) ? "\r\n" : "");
    }
    fd = relay_connect(upload ? 60 : 15);
    if (fd < 0 || n <= 0 || n >= RELAY_REQ || relay_send_all(fd, req, (size_t)n) != 0) {
        relay_upload_release(&uploading);
        code = http_reply(conn, 502, "ADAS module is not reachable");
        goto done;
    }
    if (upload) {
        /* the body goes on while it arrives; nothing of it is kept here */
        long long left = ri->content_length;

        if (hashed && !commit) {
            sc = (sha256_t *)malloc(sizeof(*sc));
            if (sc == NULL) {
                relay_upload_release(&uploading);
                code = http_reply(conn, 503, "out of memory");
                goto done;
            }
            sha256_init(sc);
        }
        while (left > 0) {
            int want = left > RELAY_CHUNK ? RELAY_CHUNK : (int)left;
            int k = mg_read(conn, cb, (size_t)want);

            if (k <= 0) {
                relay_upload_release(&uploading);
                code = http_reply(conn, 400, "upload interrupted");
                goto done;
            }
            if (relay_send_all(fd, cb, (size_t)k) != 0) {
                relay_upload_release(&uploading);
                code = http_reply(conn, 502, "ADAS module stopped reading");
                goto done;
            }
            if (sc != NULL)
                sha256_update(sc, cb, (size_t)k);
            left -= k;
        }
        if (sc != NULL) {
            uint8_t got[32];

            sha256_final(sc, got);
            if (memcmp(got, want, sizeof(got)) != 0) {
                pthread_mutex_lock(&g_relay_lock);
                g_up_bad++;
                pthread_mutex_unlock(&g_relay_lock);
                relay_upload_release(&uploading);
                code = http_reply(conn, 422, "SHA-256 of the body is not the one announced: do not commit");
                goto done;
            }
        }
    }
    for (;;) {
        int k;

        if (have + 1 >= RELAY_HEAD_MAX) {
            relay_upload_release(&uploading);
            code = http_reply(conn, 502, "bad answer from the ADAS module");
            goto done;
        }
        k = (int)recv(fd, hb + have, RELAY_HEAD_MAX - 1 - have, 0);
        if (k <= 0) {
            relay_upload_release(&uploading);
            code = http_reply(conn, 502, "ADAS module closed the connection");
            goto done;
        }
        have += (size_t)k;
        hb[have] = '\0';
        {
            char *e = strstr(hb, "\r\n\r\n");

            if (e != NULL) {
                head_len = (size_t)(e - hb) + 4;
                break;
            }
        }
    }
    if (strncmp(hb, "HTTP/1.", 7) != 0 || hb[8] != ' ') {
        relay_upload_release(&uploading);
        code = http_reply(conn, 502, "bad answer from the ADAS module");
        goto done;
    }
    code = atoi(hb + 9);
    if (!relay_code_ok(code)) {
        relay_upload_release(&uploading);
        code = http_reply(conn, 502, "ADAS module refused");
        goto done;
    }
    if (upload && code >= 200 && code < 300) {
        pthread_mutex_lock(&g_relay_lock);
        if (commit) {
            g_up.valid = 0; /* one commit per checked upload */
            g_up_commits++;
        } else if (hashed) {
            g_up.valid = 1;
            memcpy(g_up.sha, want, sizeof(want));
            g_up.bytes = ri->content_length;
            g_up.at_ms = ds_ms();
            g_up_ok++;
        }
        pthread_mutex_unlock(&g_relay_lock);
    }
    /* the module has answered: the next upload, or the commit, may start while the answer is passed on */
    relay_upload_release(&uploading);
    /* our own header: only what the app needs, taken from the module's */
    off = (size_t)snprintf(out, RELAY_OUT, "HTTP/1.1 %d %s\r\n", code, relay_reason(code));
    pos = 0;
    while (hb[pos] != '\0' && hb[pos] != '\r')
        pos++;
    pos += 2;
    while (pos < head_len - 2) {
        char *line = hb + pos, *eol = strstr(line, "\r\n"), *val;
        int keep = 0;

        if (eol == NULL)
            break;
        *eol = '\0';
        pos = (size_t)(eol - hb) + 2;
        val = strchr(line, ':');
        if (val == NULL)
            continue;
        val++;
        while (*val == ' ' || *val == '\t')
            val++;
        for (i = 0; val[i] != '\0'; i++) {
            if ((unsigned char)val[i] < 0x20 && val[i] != '\t') {
                val = NULL;
                break;
            }
        }
        if (val == NULL)
            continue;
        if (ci_prefix(line, "content-length:")) {
            cl = atoll(val);
            got_cl = 1;
            keep = 1;
        } else if (ci_prefix(line, "content-type:") || ci_prefix(line, "content-range:") ||
                   ci_prefix(line, "accept-ranges:") || ci_prefix(line, "last-modified:") || ci_prefix(line, "etag:")) {
            keep = 1;
        } else if (code == 301 && ci_prefix(line, "location:") && val[0] == '/') {
            int w = snprintf(out + off, RELAY_OUT - off, "Location: /adas%s\r\n", val);

            if (w > 0 && off + (size_t)w < RELAY_OUT - 200)
                off += (size_t)w;
            continue;
        }
        if (keep) {
            size_t l = strlen(line);

            if (off + l + 2 < RELAY_OUT - 200) {
                memcpy(out + off, line, l);
                off += l;
                out[off++] = '\r';
                out[off++] = '\n';
            }
        }
    }
    off += (size_t)snprintf(out + off, RELAY_OUT - off,
                            "Connection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                            "Content-Security-Policy: sandbox; default-src 'none'; style-src 'unsafe-inline'; "
                            "img-src 'self'; media-src 'self'\r\n\r\n");
    if (mg_write(conn, out, off) <= 0)
        goto done;
    if (!head_only && code != 304 && code != 204) {
        size_t body = have - head_len;

        if (body > 0) {
            if (got_cl && (long long)body > cl)
                body = (size_t)cl;
            if (mg_write(conn, hb + head_len, body) <= 0)
                goto done;
            sent = (long long)body;
        }
        while (!got_cl || sent < cl) {
            size_t want = RELAY_CHUNK;
            int k;

            if (got_cl && cl - sent < (long long)want)
                want = (size_t)(cl - sent);
            k = (int)recv(fd, cb, want, 0);
            if (k <= 0)
                break;
            if (mg_write(conn, cb, (size_t)k) <= 0)
                break;
            sent += k;
        }
    }
done:
    if (fd >= 0)
        close(fd);
    free(mem);
    free(mem2);
    free(sc);
    pthread_mutex_lock(&g_relay_lock);
    g_relay_active--;
    if (uploading)
        g_relay_uploading = 0;
    pthread_mutex_unlock(&g_relay_lock);
    return code;
}

static int http_start(const dataserver_config_t *cfg, int files)
{
    char port[16], thr[16];
    int threads = cfg->http_threads;
    struct mg_init_data init;
    struct mg_error_data err;
    char errtext[96];
    const char *opts[24];
    struct mg_callbacks cb;
    int n = 0;

    if (g_http)
        return 0;
    g_hlog_level = cfg->http_log_level;
    if (!g_hlog_ready) {
        pthread_mutex_init(&g_hlog_lock, NULL);
        g_hlog_ready = 1;
    }
    if (threads < 1)
        threads = 1;
    if (threads > 8)
        threads = 8;
    snprintf(port, sizeof(port), "%d", cfg->http_port);
    snprintf(thr, sizeof(thr), "%d", threads);
    opts[n++] = "listening_ports";
    opts[n++] = port;
    opts[n++] = "num_threads";
    opts[n++] = thr;
    opts[n++] = "enable_keep_alive";
    opts[n++] = "yes";
    opts[n++] = "request_timeout_ms";
    opts[n++] = "30000";
    opts[n++] = "static_file_max_age";
    opts[n++] = "0";
    opts[n++] = "websocket_timeout_ms";
    opts[n++] = "5000";
    opts[n++] = "extra_mime_types";
    opts[n++] = ".bin=application/octet-stream,.log=text/plain,.json=application/json,"
                ".jpg=image/jpeg,.png=image/png,.mp4=video/mp4,.h264=video/h264,.h265=video/h265";
    if (cfg->http_acl != NULL && cfg->http_acl[0] != '\0') {
        opts[n++] = "access_control_list";
        opts[n++] = cfg->http_acl;
    }
    (void)ds_auth_setup(cfg);
    (void)dataserver_relay_config_init(cfg);
    relay_init(cfg); /* after the settings: the address of the ADAS module is one of them */
    zones_init(cfg->http_zones);
    if (g_auth_ready) {
        opts[n++] = "authentication_domain";
        opts[n++] = g_auth_realm;
    }
    opts[n] = NULL;
    memset(&init, 0, sizeof(init));
    memset(&err, 0, sizeof(err));
    errtext[0] = '\0';
    memset(&cb, 0, sizeof(cb));
    cb.log_message = hlog_message;
    cb.log_access = hlog_access;
    init.callbacks = &cb;
    init.configuration_options = opts;
    err.text = errtext;
    err.text_buffer_size = sizeof(errtext);
    mg_init_library(0);
    g_http = mg_start2(&init, &err);
    if (!g_http) {
        if ((g_http_fail++ % 10) == 0)
            ds_log("http not started: %s (code %u/%u)", errtext, err.code, err.code_sub);
        mg_exit_library();
        return -1;
    }
    g_http_files = files;
    mg_set_request_handler(g_http, "/$", http_h_page, NULL);
    mg_set_request_handler(g_http, "/api$", http_h_index, NULL);
    mg_set_request_handler(g_http, "/api/stats$", http_h_stats, NULL);
    mg_set_request_handler(g_http, "/api/netmon$", http_h_netmon, NULL);
    mg_set_request_handler(g_http, "/api/auth$", http_h_auth, NULL);
    mg_set_request_handler(g_http, "/api/password$", http_h_password, NULL);
    mg_set_request_handler(g_http, "/api/config$", http_h_config, NULL);
    mg_set_request_handler(g_http, "/api/reboot$", http_h_reboot, NULL);
#ifdef DATASERVER_NETKIT
    ds_api_register(g_http);
#endif
#ifdef DATASERVER_NETKIT_UNLICENSED
    ds_api_fw_register(g_http);
#endif
    ws_start(threads);
    if (g_ws_max > 0)
        mg_set_websocket_handler(g_http, "/ws/netmon$", ws_connect, ws_ready, ws_data, ws_close, NULL);
    if (files) {
        mg_set_request_handler(g_http, "/api/list$", http_h_list, NULL);
        mg_set_request_handler(g_http, "/files/", http_h_files, NULL);
    }
    if (g_adas_port > 0) {
        mg_set_request_handler(g_http, "/adas$", http_h_adas_redirect, NULL);
        mg_set_request_handler(g_http, ADAS_PREFIX, http_h_adas, NULL);
    }
    ds_log("http port %d, %d threads, %s", cfg->http_port, threads,
           files ? "files and counters" : (g_adas_port > 0 ? "relay to the ADAS module and counters" : "counters only"));
    return 0;
}

typedef struct {
    const dataserver_config_t *cfg;
    int                        files;
} http_boot_t;

static void *http_thread(void *arg)
{
    const http_boot_t *b = (const http_boot_t *)arg;

    return (void *)(intptr_t)http_start(b->cfg, b->files);
}

int dataserver_http_start(const dataserver_config_t *cfg, int files)
{
    http_boot_t boot;
    pthread_attr_t attr;
    pthread_t t;
    void *res = (void *)(intptr_t)-1;
    size_t stack = 16384;

    boot.cfg = cfg;
    boot.files = files;
#ifndef DATASERVER_RTTHREAD
    stack = 512 * 1024;
#endif
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack);
    if (pthread_create(&t, &attr, http_thread, &boot) == 0)
        pthread_join(t, &res);
    pthread_attr_destroy(&attr);
    return (int)(intptr_t)res;
}
#endif

int dataserver_http_running(void)
{
#ifdef DATASERVER_HTTP
    return g_http != NULL;
#else
    return 0;
#endif
}

#ifndef DATASERVER_HTTP
int dataserver_zone_is_lan(uint32_t ip)
{
    (void)ip;
    return 1;
}

int dataserver_set_password(const char *pass)
{
    (void)pass;
    return -1;
}

int dataserver_relay_config_init(const dataserver_config_t *cfg)
{
    (void)cfg;
    return -1;
}

int dataserver_relay_config_get(dataserver_relay_config_t *out)
{
    (void)out;
    return -1;
}

int dataserver_set_adas(const char *addr, int port)
{
    (void)addr;
    (void)port;
    return -2;
}

int dataserver_set_ap_channel(int channel)
{
    (void)channel;
    return -2;
}
#endif

int dataserver_start(const dataserver_config_t *cfg)
{
    pthread_t t;
    size_t rl;
    int i;

    if (S.running)
        return -1;
    if (!g_inited) {
        pthread_mutex_init(&S.q_lock, NULL);
        pthread_mutex_init(&S.vec_lock, NULL);
        pthread_mutex_init(&S.st_lock, NULL);
        pthread_cond_init(&S.emp, NULL);
        pthread_cond_init(&S.f, NULL);
        g_inited = 1;
    }
    S.cfg = *cfg;
    if (S.cfg.thread_pool_size < 1)
        S.cfg.thread_pool_size = 1;
    if (S.cfg.queue_size < 1)
        S.cfg.queue_size = 1;
    if (S.cfg.block_size < 16)
        S.cfg.block_size = 16;

    rl = strlen(cfg->root);
    while (rl > 1 && cfg->root[rl - 1] == '/')
        rl--;
    if (rl == 0 || rl >= sizeof(S.root))
        return -1;
    memcpy(S.root, cfg->root, rl);
    S.root[rl] = '\0';
    mkdir(S.root, 0755);

    for (i = 0; i < MAX_CONNS; i++)
        S.conns[i].sock = -1;
    memset(&S.file_q, 0, sizeof(S.file_q));
    S.file_q.capacityq = S.cfg.queue_size;
    S.busy = (int *)malloc(sizeof(int) * (size_t)S.cfg.thread_pool_size);
    if (!S.busy)
        return -1;
    for (i = 0; i < S.cfg.thread_pool_size; i++)
        S.busy[i] = -1;

    S.server_fd = create_listen(S.cfg.port);
    if (S.server_fd < 0) {
        ds_log("cannot listen on port %d (errno %d)", S.cfg.port, errno);
        free(S.busy);
        return -1;
    }
    S.running = 1;
    for (i = 0; i < S.cfg.thread_pool_size; i++) {
        if (start_thread(&t, thread_func_worker, (void *)(intptr_t)i, 1) != 0) {
            ds_log("cannot create worker %d", i);
            break;
        }
    }
    if (i == 0 || start_thread(&t, thread_func_accept, NULL, 1) != 0) {
        ds_log("cannot start threads");
        return -1;
    }
    ds_log("port %d, %d workers, queue %d, block %d, root %s",
           S.cfg.port, i, S.cfg.queue_size, S.cfg.block_size, S.root);
#ifdef DATASERVER_HTTP
    if (S.cfg.http_port > 0 && dataserver_http_start(&S.cfg, 1) != 0)
        ds_log("http port %d not started", S.cfg.http_port);
#endif
    return 0;
}

int dataserver_running(void)
{
    return S.running;
}

void dataserver_get_stats(dataserver_stats_t *out)
{
    if (!g_inited) {
        memset(out, 0, sizeof(*out));
        return;
    }
    pthread_mutex_lock(&S.st_lock);
    *out = S.stats;
    pthread_mutex_unlock(&S.st_lock);
    pthread_mutex_lock(&S.q_lock);
    out->queued = (uint32_t)S.file_q.sizeq;
    pthread_mutex_unlock(&S.q_lock);
}
