#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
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
#include <unistd.h>

#include "dataserver.h"

#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#define ds_log(fmt, ...)  rt_kprintf("[dataServer] " fmt "\n", ##__VA_ARGS__)
#else
#define ds_log(fmt, ...)  fprintf(stderr, "[dataServer] " fmt "\n", ##__VA_ARGS__)
#endif

#ifdef DATASERVER_HTTP
#include "d211adasweb.h"
#include "dsstat.h"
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

static int http_h_index(struct mg_connection *conn, void *cbdata)
{
    static const char with_files[] =
        "{\"service\":\"dataserver\",\"mode\":\"files\",\"list\":\"/api/list?dir=\","
        "\"files\":\"/files/\",\"stats\":\"/api/stats\",\"netmon\":\"/api/netmon\"}";
    static const char relay[] =
        "{\"service\":\"dataserver\",\"mode\":\"relay\","
        "\"stats\":\"/api/stats\",\"netmon\":\"/api/netmon\"}";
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
    char web[1536], out[1792];
    dataserver_stats_t st;
    int n, m;

    (void)cbdata;
    n = mg_get_context_info(g_http, web, sizeof(web));
    if (n <= 0 || n >= (int)sizeof(web))
        return http_reply(conn, 500, "stats unavailable");
    dataserver_get_stats(&st);
    m = snprintf(out, sizeof(out),
                 "{\"dataserver\":{\"connections\":%u,\"directories_sent\":%u,\"files_sent\":%u,"
                 "\"rejected\":%u,\"queued\":%u,\"bytes_sent\":%llu},\"http\":%s}",
                 (unsigned)st.connections, (unsigned)st.requests_done, (unsigned)st.files_sent,
                 (unsigned)st.rejected, (unsigned)st.queued, (unsigned long long)st.bytes_sent, web);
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

static int http_start(const dataserver_config_t *cfg, int files)
{
    char port[16], thr[16];
    int threads = cfg->http_threads;
    struct mg_init_data init;
    struct mg_error_data err;
    char errtext[96];
    const char *opts[24];
    int n = 0;

    if (g_http)
        return 0;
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
    opts[n++] = "extra_mime_types";
    opts[n++] = ".bin=application/octet-stream,.log=text/plain,.json=application/json,"
                ".jpg=image/jpeg,.png=image/png,.mp4=video/mp4,.h264=video/h264,.h265=video/h265";
    if (cfg->http_acl != NULL && cfg->http_acl[0] != '\0') {
        opts[n++] = "access_control_list";
        opts[n++] = cfg->http_acl;
    }
    opts[n] = NULL;
    memset(&init, 0, sizeof(init));
    memset(&err, 0, sizeof(err));
    errtext[0] = '\0';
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
    mg_set_request_handler(g_http, "/$", http_h_index, NULL);
    mg_set_request_handler(g_http, "/api/stats$", http_h_stats, NULL);
    mg_set_request_handler(g_http, "/api/netmon$", http_h_netmon, NULL);
    if (files) {
        mg_set_request_handler(g_http, "/api/list$", http_h_list, NULL);
        mg_set_request_handler(g_http, "/files/", http_h_files, NULL);
    }
    ds_log("http port %d, %d threads, %s", cfg->http_port, threads,
           files ? "files and counters" : "counters only");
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
