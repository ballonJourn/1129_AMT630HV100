/* ds_compat.c: the ESP-IDF calls that the files taken over from esp32_nat_router make, on pthreads, a file and
 * the drivers of RT-Thread. See ds_compat.h. Not from the original repository. */
#include "ds_compat.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef DATASERVER_RTTHREAD
#include <rtthread.h>
#include <rtdevice.h>
#ifdef RT_USING_NETDEV
#include <lwip/ip_addr.h> /* netdev.h uses ip_addr_t and does not include it */
#include <netdev.h>
#endif
#ifdef RT_USING_WIFI
#include <wlan_mgnt.h>
#endif
#include <lwip/opt.h>
#if LWIP_TCPIP_CORE_LOCKING
#include <lwip/tcpip.h>
#endif
#define DS_PRINT rt_kprintf
#else
#define DS_PRINT printf
#endif

/* ================================================================ errors, time, restart */
const char *esp_err_to_name(esp_err_t e)
{
    switch (e) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_NO_MEM: return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_INVALID_SIZE: return "ESP_ERR_INVALID_SIZE";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_NOT_SUPPORTED: return "ESP_ERR_NOT_SUPPORTED";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    case ESP_ERR_NVS_NOT_FOUND: return "ESP_ERR_NVS_NOT_FOUND";
    case ESP_ERR_NVS_INVALID_LENGTH: return "ESP_ERR_NVS_INVALID_LENGTH";
    case ESP_ERR_NVS_TYPE_MISMATCH: return "ESP_ERR_NVS_TYPE_MISMATCH";
    default: return "error";
    }
}

static uint64_t now_ms(void)
{
#ifdef DATASERVER_RTTHREAD
    return (uint64_t)rt_tick_get() * 1000u / RT_TICK_PER_SECOND;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

int64_t esp_timer_get_time(void)
{
#ifdef DATASERVER_RTTHREAD
    return (int64_t)((uint64_t)rt_tick_get() * 1000000u / RT_TICK_PER_SECOND);
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
#endif
}

void esp_restart(void)
{
#ifdef DATASERVER_RTTHREAD
    rt_hw_cpu_reset();
    for (;;) {
    }
#else
    exit(0);
#endif
}

/* ================================================================ log */
static vprintf_like_t g_log_vprintf;

static int default_vprintf(const char *fmt, va_list ap)
{
    char line[400];
    int n = vsnprintf(line, sizeof(line), fmt, ap);

    DS_PRINT("%s", line);
    return n;
}

/* the hook is changed while tasks log (syslog puts itself in when it is enabled): read and written atomically */
vprintf_like_t esp_log_set_vprintf(vprintf_like_t func)
{
    vprintf_like_t old = __atomic_exchange_n(&g_log_vprintf, func != NULL ? func : default_vprintf, __ATOMIC_ACQ_REL);

    return old != NULL ? old : default_vprintf;
}

static int call_vprintf(const char *fmt, ...)
{
    va_list ap;
    int r;

    va_start(ap, fmt);
    {
        vprintf_like_t hook = __atomic_load_n(&g_log_vprintf, __ATOMIC_ACQUIRE);

        r = (hook != NULL ? hook : default_vprintf)(fmt, ap);
    }
    va_end(ap);
    return r;
}

#define DS_LOG_TAGS 24

static esp_log_level_t g_log_default = ESP_LOG_INFO;
static struct {
    char tag[24];
    esp_log_level_t level;
} g_log_tag[DS_LOG_TAGS];
static int g_log_ntag;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

void esp_log_level_set(const char *tag, esp_log_level_t level)
{
    int i;

    if (tag == NULL || level > ESP_LOG_VERBOSE)
        return;
    pthread_mutex_lock(&g_log_lock);
    if (strcmp(tag, "*") == 0) {
        g_log_default = level;
        g_log_ntag = 0; /* as in ESP-IDF: setting all tags drops the levels of single tags */
    } else {
        for (i = 0; i < g_log_ntag && strcmp(g_log_tag[i].tag, tag) != 0; i++) {
        }
        if (i < DS_LOG_TAGS) {
            snprintf(g_log_tag[i].tag, sizeof(g_log_tag[i].tag), "%s", tag);
            g_log_tag[i].level = level;
            if (i == g_log_ntag)
                g_log_ntag++;
        }
    }
    pthread_mutex_unlock(&g_log_lock);
}

esp_log_level_t esp_log_level_get(const char *tag)
{
    esp_log_level_t l;
    int i;

    pthread_mutex_lock(&g_log_lock);
    l = g_log_default;
    for (i = 0; tag != NULL && i < g_log_ntag; i++) {
        if (strcmp(g_log_tag[i].tag, tag) == 0)
            l = g_log_tag[i].level;
    }
    pthread_mutex_unlock(&g_log_lock);
    return l;
}

static esp_log_level_t level_of(char c)
{
    switch (c) {
    case 'E': return ESP_LOG_ERROR;
    case 'W': return ESP_LOG_WARN;
    case 'I': return ESP_LOG_INFO;
    case 'D': return ESP_LOG_DEBUG;
    default: return ESP_LOG_VERBOSE;
    }
}

void ds_log_write(char level, const char *tag, const char *fmt, ...)
{
    char line[360];
    int n;
    va_list ap;

    if (level_of(level) > esp_log_level_get(tag))
        return;
    n = snprintf(line, sizeof(line), "%c (%u) %s: ", level, (unsigned)(esp_timer_get_time() / 1000), tag);
    if (n < 0 || n >= (int)sizeof(line) - 2)
        return;
    va_start(ap, fmt);
    n += vsnprintf(line + n, sizeof(line) - (size_t)n - 2, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(line) - 2)
        n = (int)sizeof(line) - 2;
    line[n] = '\n';
    line[n + 1] = '\0';
    call_vprintf("%s", line);
}

/* ================================================================ semaphores, queues, tasks */
struct ds_sem {
    pthread_mutex_t m;
    pthread_cond_t c;
    int count;
};

static SemaphoreHandle_t sem_new(int count)
{
    struct ds_sem *s = (struct ds_sem *)calloc(1, sizeof(*s));

    if (s == NULL)
        return NULL;
    pthread_mutex_init(&s->m, NULL);
    pthread_cond_init(&s->c, NULL);
    s->count = count;
    return s;
}

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    return sem_new(1);
}

SemaphoreHandle_t xSemaphoreCreateBinary(void)
{
    return sem_new(0);
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks)
{
    uint64_t end = now_ms() + ticks;
    BaseType_t ok = pdTRUE;

    if (s == NULL)
        return pdFALSE;
    pthread_mutex_lock(&s->m);
    while (s->count == 0) {
        if (ticks == portMAX_DELAY) {
            pthread_cond_wait(&s->c, &s->m);
        } else if (ticks == 0 || now_ms() >= end) {
            ok = pdFALSE;
            break;
        } else {
            pthread_mutex_unlock(&s->m);
            usleep(1000);
            pthread_mutex_lock(&s->m);
        }
    }
    if (ok == pdTRUE)
        s->count = 0;
    pthread_mutex_unlock(&s->m);
    return ok;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    if (s == NULL)
        return pdFALSE;
    pthread_mutex_lock(&s->m);
    s->count = 1;
    pthread_cond_signal(&s->c);
    pthread_mutex_unlock(&s->m);
    return pdTRUE;
}

void vSemaphoreDelete(SemaphoreHandle_t s)
{
    if (s == NULL)
        return;
    pthread_cond_destroy(&s->c);
    pthread_mutex_destroy(&s->m);
    free(s);
}

struct ds_queue {
    pthread_mutex_t m;
    pthread_cond_t c;
    UBaseType_t item, len, count, head, tail;
    uint8_t *buf;
};

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size)
{
    struct ds_queue *q;

    if (length == 0 || item_size == 0)
        return NULL;
    q = (struct ds_queue *)calloc(1, sizeof(*q));
    if (q == NULL)
        return NULL;
    q->buf = (uint8_t *)malloc((size_t)length * item_size);
    if (q->buf == NULL) {
        free(q);
        return NULL;
    }
    pthread_mutex_init(&q->m, NULL);
    pthread_cond_init(&q->c, NULL);
    q->item = item_size;
    q->len = length;
    return q;
}

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks)
{
    uint64_t end = now_ms() + ticks;
    BaseType_t ok = pdTRUE;

    if (q == NULL || item == NULL)
        return pdFALSE;
    pthread_mutex_lock(&q->m);
    while (q->count == q->len) {
        if (ticks == portMAX_DELAY) {
            pthread_cond_wait(&q->c, &q->m);
        } else if (ticks == 0 || now_ms() >= end) {
            ok = errQUEUE_FULL;
            break;
        } else {
            pthread_mutex_unlock(&q->m);
            usleep(1000);
            pthread_mutex_lock(&q->m);
        }
    }
    if (ok == pdTRUE) {
        memcpy(q->buf + (size_t)q->tail * q->item, item, q->item);
        q->tail = (q->tail + 1) % q->len;
        q->count++;
        pthread_cond_broadcast(&q->c);
    }
    pthread_mutex_unlock(&q->m);
    return ok;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks)
{
    uint64_t end = now_ms() + ticks;
    BaseType_t ok = pdTRUE;

    if (q == NULL || item == NULL)
        return pdFALSE;
    pthread_mutex_lock(&q->m);
    while (q->count == 0) {
        if (ticks == portMAX_DELAY) {
            pthread_cond_wait(&q->c, &q->m);
        } else if (ticks == 0 || now_ms() >= end) {
            ok = pdFALSE;
            break;
        } else {
            pthread_mutex_unlock(&q->m);
            usleep(1000);
            pthread_mutex_lock(&q->m);
        }
    }
    if (ok == pdTRUE) {
        memcpy(item, q->buf + (size_t)q->head * q->item, q->item);
        q->head = (q->head + 1) % q->len;
        q->count--;
        pthread_cond_broadcast(&q->c);
    }
    pthread_mutex_unlock(&q->m);
    return ok;
}

UBaseType_t uxQueueMessagesWaiting(QueueHandle_t q)
{
    UBaseType_t n;

    if (q == NULL)
        return 0;
    pthread_mutex_lock(&q->m);
    n = q->count;
    pthread_mutex_unlock(&q->m);
    return n;
}

void vQueueDelete(QueueHandle_t q)
{
    if (q == NULL)
        return;
    pthread_cond_destroy(&q->c);
    pthread_mutex_destroy(&q->m);
    free(q->buf);
    free(q);
}

struct ds_task {
    pthread_t t;
};

struct task_boot {
    TaskFunction_t fn;
    void *arg;
};

static void *task_main(void *a)
{
    struct task_boot b = *(struct task_boot *)a;

    free(a);
    b.fn(b.arg);
    return NULL;
}

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack_bytes, void *arg, UBaseType_t prio,
                       TaskHandle_t *out)
{
    struct task_boot *b = (struct task_boot *)malloc(sizeof(*b));
    struct ds_task *t = (struct ds_task *)calloc(1, sizeof(*t));
    pthread_attr_t attr;

    (void)name;
    (void)prio;
    if (b == NULL || t == NULL) {
        free(b);
        free(t);
        return pdFAIL;
    }
    b->fn = fn;
    b->arg = arg;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack_bytes < 8192 ? 8192 : stack_bytes);
    /* as in FreeRTOS the handle is valid when the task starts: a task that ends at once and clears the variable
     * that holds it must not find it filled again afterwards */
    if (out != NULL)
        __atomic_store_n(out, t, __ATOMIC_RELEASE);
    if (pthread_create(&t->t, &attr, task_main, b) != 0) {
        if (out != NULL)
            __atomic_store_n(out, NULL, __ATOMIC_RELEASE);
        pthread_attr_destroy(&attr);
        free(b);
        free(t);
        return pdFAIL;
    }
    pthread_detach(t->t);
    pthread_attr_destroy(&attr);
    if (out == NULL)
        free(t);
    return pdPASS;
}

void vTaskDelete(TaskHandle_t t)
{
    if (t == NULL) {
        pthread_exit(NULL);
    } else {
        pthread_cancel(t->t);
        free(t);
    }
}

void vTaskDelay(TickType_t ticks)
{
    usleep((useconds_t)ticks * 1000u);
}

TickType_t xTaskGetTickCount(void)
{
    return (TickType_t)now_ms();
}

/* ================================================================ nvs: a file */
#ifndef DS_NVS_FILE
#ifdef DATASERVER_RTTHREAD
#define DS_NVS_FILE "/temp/nvs.dat"
#endif
#endif

enum { NT_U8 = 1, NT_U16, NT_U32, NT_I32, NT_STR, NT_BLOB };

typedef struct {
    char ns[16], key[16];
    uint8_t type;
    size_t len;
    uint8_t *data;
} nvs_ent_t;

static pthread_mutex_t g_nvs_lock = PTHREAD_MUTEX_INITIALIZER;
static nvs_ent_t *g_ent;
static size_t g_nent;
static int g_nvs_loaded;
static struct {
    char ns[16];
    int mode, used;
} g_h[8];

static const char *nvs_path(void)
{
#ifdef DS_NVS_FILE
    return DS_NVS_FILE;
#else
    const char *e = getenv("DS_NVS_FILE");

    return e != NULL && e[0] != '\0' ? e : "/tmp/ds_nvs.dat";
#endif
}

static void nvs_clear_locked(void)
{
    size_t i;

    for (i = 0; i < g_nent; i++)
        free(g_ent[i].data);
    free(g_ent);
    g_ent = NULL;
    g_nent = 0;
}

static nvs_ent_t *nvs_find_locked(const char *ns, const char *key)
{
    size_t i;

    for (i = 0; i < g_nent; i++) {
        if (strcmp(g_ent[i].ns, ns) == 0 && strcmp(g_ent[i].key, key) == 0)
            return &g_ent[i];
    }
    return NULL;
}

static nvs_ent_t *nvs_put_locked(const char *ns, const char *key, uint8_t type, const void *data, size_t len)
{
    nvs_ent_t *e = nvs_find_locked(ns, key);
    uint8_t *copy = (uint8_t *)malloc(len > 0 ? len : 1);

    if (copy == NULL)
        return NULL;
    if (len > 0)
        memcpy(copy, data, len);
    if (e == NULL) {
        nvs_ent_t *n = (nvs_ent_t *)realloc(g_ent, (g_nent + 1) * sizeof(*g_ent));

        if (n == NULL) {
            free(copy);
            return NULL;
        }
        g_ent = n;
        e = &g_ent[g_nent++];
        memset(e, 0, sizeof(*e));
        snprintf(e->ns, sizeof(e->ns), "%s", ns);
        snprintf(e->key, sizeof(e->key), "%s", key);
    } else {
        free(e->data);
    }
    e->type = type;
    e->len = len;
    e->data = copy;
    return e;
}

static void nvs_load_locked(void)
{
    FILE *f;
    uint32_t magic = 0, count = 0, i;

    if (g_nvs_loaded)
        return;
    g_nvs_loaded = 1;
    f = fopen(nvs_path(), "rb");
    if (f == NULL)
        return;
    if (fread(&magic, 4, 1, f) != 1 || magic != 0x564e5344u || fread(&count, 4, 1, f) != 1 || count > 4096) {
        fclose(f);
        return;
    }
    for (i = 0; i < count; i++) {
        char ns[16], key[16];
        uint8_t type;
        uint32_t len;
        uint8_t *buf;

        if (fread(ns, sizeof(ns), 1, f) != 1 || fread(key, sizeof(key), 1, f) != 1 || fread(&type, 1, 1, f) != 1 ||
            fread(&len, 4, 1, f) != 1 || len > 65536)
            break;
        ns[15] = key[15] = '\0';
        buf = (uint8_t *)malloc(len > 0 ? len : 1);
        if (buf == NULL || (len > 0 && fread(buf, len, 1, f) != 1)) {
            free(buf);
            break;
        }
        nvs_put_locked(ns, key, type, buf, len);
        free(buf);
    }
    fclose(f);
}

static esp_err_t nvs_save_locked(void)
{
    char tmp[96];
    FILE *f;
    uint32_t magic = 0x564e5344u, count = (uint32_t)g_nent;
    size_t i;
    int ok = 1;

    snprintf(tmp, sizeof(tmp), "%s.tmp", nvs_path());
    f = fopen(tmp, "wb");
    if (f == NULL)
        return ESP_FAIL;
    ok = fwrite(&magic, 4, 1, f) == 1 && fwrite(&count, 4, 1, f) == 1;
    for (i = 0; ok && i < g_nent; i++) {
        uint32_t len = (uint32_t)g_ent[i].len;

        ok = fwrite(g_ent[i].ns, 16, 1, f) == 1 && fwrite(g_ent[i].key, 16, 1, f) == 1 &&
             fwrite(&g_ent[i].type, 1, 1, f) == 1 && fwrite(&len, 4, 1, f) == 1 &&
             (len == 0 || fwrite(g_ent[i].data, len, 1, f) == 1);
    }
    if (fclose(f) != 0)
        ok = 0;
    if (!ok || rename(tmp, nvs_path()) != 0) {
        remove(tmp);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t nvs_flash_init(void)
{
    pthread_mutex_lock(&g_nvs_lock);
    nvs_load_locked();
    pthread_mutex_unlock(&g_nvs_lock);
    return ESP_OK;
}

esp_err_t nvs_flash_erase(void)
{
    pthread_mutex_lock(&g_nvs_lock);
    nvs_clear_locked();
    g_nvs_loaded = 1;
    remove(nvs_path());
    pthread_mutex_unlock(&g_nvs_lock);
    return ESP_OK;
}

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *out)
{
    int i;

    if (ns == NULL || out == NULL || ns[0] == '\0' || strlen(ns) > 15)
        return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_nvs_lock);
    nvs_load_locked();
    for (i = 0; i < 8; i++) {
        if (!g_h[i].used) {
            g_h[i].used = 1;
            g_h[i].mode = mode;
            snprintf(g_h[i].ns, sizeof(g_h[i].ns), "%s", ns);
            *out = (nvs_handle_t)(i + 1);
            pthread_mutex_unlock(&g_nvs_lock);
            return ESP_OK;
        }
    }
    pthread_mutex_unlock(&g_nvs_lock);
    return ESP_ERR_NO_MEM;
}

void nvs_close(nvs_handle_t h)
{
    if (h < 1 || h > 8)
        return;
    pthread_mutex_lock(&g_nvs_lock);
    g_h[h - 1].used = 0;
    pthread_mutex_unlock(&g_nvs_lock);
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    esp_err_t r;

    if (h < 1 || h > 8 || !g_h[h - 1].used)
        return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_nvs_lock);
    r = nvs_save_locked();
    pthread_mutex_unlock(&g_nvs_lock);
    return r;
}

/* the generic get and set, under the lock; the handle gives the name space */
static esp_err_t nvs_get_raw(nvs_handle_t h, const char *key, uint8_t type, void *out, size_t *len, int text)
{
    nvs_ent_t *e;
    esp_err_t r = ESP_OK;

    if (h < 1 || h > 8 || !g_h[h - 1].used || key == NULL || len == NULL)
        return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_nvs_lock);
    e = nvs_find_locked(g_h[h - 1].ns, key);
    if (e == NULL) {
        r = ESP_ERR_NVS_NOT_FOUND;
    } else if (e->type != type) {
        r = ESP_ERR_NVS_TYPE_MISMATCH;
    } else if (out == NULL) {
        *len = e->len;
    } else if (*len < e->len) {
        *len = e->len;
        r = ESP_ERR_NVS_INVALID_LENGTH;
    } else {
        memcpy(out, e->data, e->len);
        *len = e->len;
    }
    pthread_mutex_unlock(&g_nvs_lock);
    (void)text;
    return r;
}

static esp_err_t nvs_set_raw(nvs_handle_t h, const char *key, uint8_t type, const void *v, size_t len)
{
    esp_err_t r = ESP_OK;

    if (h < 1 || h > 8 || !g_h[h - 1].used || key == NULL || key[0] == '\0' || strlen(key) > 15 || (len > 0 && v == NULL))
        return ESP_ERR_INVALID_ARG;
    if (g_h[h - 1].mode != NVS_READWRITE)
        return ESP_ERR_NOT_SUPPORTED;
    pthread_mutex_lock(&g_nvs_lock);
    if (nvs_put_locked(g_h[h - 1].ns, key, type, v, len) == NULL)
        r = ESP_ERR_NO_MEM;
    pthread_mutex_unlock(&g_nvs_lock);
    return r;
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    nvs_ent_t *e;
    esp_err_t r = ESP_OK;

    if (h < 1 || h > 8 || !g_h[h - 1].used || key == NULL)
        return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_nvs_lock);
    e = nvs_find_locked(g_h[h - 1].ns, key);
    if (e == NULL) {
        r = ESP_ERR_NVS_NOT_FOUND;
    } else {
        free(e->data);
        *e = g_ent[g_nent - 1];
        g_nent--;
    }
    pthread_mutex_unlock(&g_nvs_lock);
    return r;
}

esp_err_t nvs_erase_all(nvs_handle_t h)
{
    size_t i = 0;

    if (h < 1 || h > 8 || !g_h[h - 1].used)
        return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_nvs_lock);
    while (i < g_nent) {
        if (strcmp(g_ent[i].ns, g_h[h - 1].ns) == 0) {
            free(g_ent[i].data);
            g_ent[i] = g_ent[g_nent - 1];
            g_nent--;
        } else {
            i++;
        }
    }
    pthread_mutex_unlock(&g_nvs_lock);
    return ESP_OK;
}

esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *out, size_t *len)
{
    return nvs_get_raw(h, key, NT_STR, out, len, 1);
}

esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *value)
{
    return value == NULL ? ESP_ERR_INVALID_ARG : nvs_set_raw(h, key, NT_STR, value, strlen(value) + 1);
}

esp_err_t nvs_get_blob(nvs_handle_t h, const char *key, void *out, size_t *len)
{
    return nvs_get_raw(h, key, NT_BLOB, out, len, 0);
}

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len)
{
    return nvs_set_raw(h, key, NT_BLOB, value, len);
}

#define NVS_INT(NAME, CT, NT)                                                       \
    esp_err_t nvs_get_##NAME(nvs_handle_t h, const char *key, CT *out)              \
    {                                                                               \
        size_t l = sizeof(CT);                                                      \
        return out == NULL ? ESP_ERR_INVALID_ARG : nvs_get_raw(h, key, NT, out, &l, 0); \
    }                                                                               \
    esp_err_t nvs_set_##NAME(nvs_handle_t h, const char *key, CT v)                 \
    {                                                                               \
        return nvs_set_raw(h, key, NT, &v, sizeof(v));                              \
    }
NVS_INT(u8, uint8_t, NT_U8)
NVS_INT(u16, uint16_t, NT_U16)
NVS_INT(u32, uint32_t, NT_U32)
NVS_INT(i32, int32_t, NT_I32)

/* ================================================================ small things of the C library of ESP-IDF */
size_t ds_strlcpy(char *dst, const char *src, size_t size)
{
    size_t n = strlen(src);

    if (size > 0) {
        size_t c = n < size - 1 ? n : size - 1;

        memcpy(dst, src, c);
        dst[c] = '\0';
    }
    return n;
}

uint32_t esp_ip4addr_aton(const char *addr)
{
    unsigned v[4];
    int i;
    const char *p = addr;
    uint8_t b[4];
    uint32_t r;

    if (addr == NULL)
        return 0xffffffffu;
    for (i = 0; i < 4; i++) {
        char *end;
        unsigned long x;

        if (*p < '0' || *p > '9')
            return 0xffffffffu;
        x = strtoul(p, &end, 10);
        if (end - p > 3 || x > 255)
            return 0xffffffffu;
        v[i] = (unsigned)x;
        p = end;
        if (i < 3) {
            if (*p != '.')
                return 0xffffffffu;
            p++;
        }
    }
    if (*p != '\0')
        return 0xffffffffu;
    for (i = 0; i < 4; i++)
        b[i] = (uint8_t)v[i];
    memcpy(&r, b, 4); /* the bytes in the order of the text: network byte order on any chip */
    return r;
}

/* ================================================================ chip, flash, heap */
void esp_chip_info(esp_chip_info_t *info)
{
    if (info == NULL)
        return;
    memset(info, 0, sizeof(*info));
    info->model = CHIP_D211;
    info->features = CHIP_FEATURE_WIFI_BGN;
    info->cores = 1;
}

esp_err_t esp_flash_get_size(void *chip, uint32_t *size)
{
    (void)chip;
    if (size != NULL)
        *size = 0;
    return ESP_ERR_NOT_SUPPORTED;
}

const char *esp_get_idf_version(void)
{
    return "RT-Thread";
}

esp_err_t esp_wifi_restore(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

uint32_t heap_caps_get_minimum_free_size(uint32_t caps)
{
    (void)caps;
#ifdef DATASERVER_RTTHREAD
    {
        rt_size_t total = 0, used = 0, max_used = 0;

        rt_memory_info(&total, &used, &max_used);
        return (uint32_t)(total > max_used ? total - max_used : 0);
    }
#else
    return 0;
#endif
}

/* ================================================================ heap, lwIP core */
uint32_t esp_get_free_heap_size(void)
{
#ifdef DATASERVER_RTTHREAD
    rt_size_t total = 0, used = 0, max_used = 0;

    rt_memory_info(&total, &used, &max_used);
    return (uint32_t)(total > used ? total - used : 0);
#else
    return 0;
#endif
}

esp_err_t esp_netif_tcpip_exec(esp_netif_callback_fn fn, void *ctx)
{
    esp_err_t r;

    if (fn == NULL)
        return ESP_ERR_INVALID_ARG;
#if defined(DATASERVER_RTTHREAD) && LWIP_TCPIP_CORE_LOCKING
    LOCK_TCPIP_CORE();
    r = fn(ctx);
    UNLOCK_TCPIP_CORE();
#else
    r = fn(ctx);
#endif
    return r;
}

/* ================================================================ NAPT and Wi-Fi of a station: not here */
/* the forwards of the web server of the gateway (dataserver.c); weak: the benches of the modules do not link it */
extern int ds_tcpfwd_add(uint32_t bind, uint16_t port, uint32_t dst, uint16_t dport) __attribute__((weak));
extern int ds_tcpfwd_remove(uint16_t port) __attribute__((weak));
extern int ds_tcpfwd_info(uint16_t port, unsigned *accepted, unsigned *refused) __attribute__((weak));

#define DS_PROTO_TCP 6

int ds_portmap_capable(uint8_t proto)
{
    return proto == DS_PROTO_TCP && ds_tcpfwd_add != NULL;
}

int ds_portmap_forwarded(uint8_t proto, uint16_t mport, unsigned *accepted, unsigned *refused)
{
    return proto == DS_PROTO_TCP && ds_tcpfwd_info != NULL && ds_tcpfwd_info(mport, accepted, refused);
}

uint8_t ip_portmap_add(uint8_t proto, uint32_t maddr, uint16_t mport, uint32_t daddr, uint16_t dport)
{
    if (proto != DS_PROTO_TCP) {
        ESP_LOGE("napt", "UDP port %u is not forwarded: this image has a forwarder for TCP only", (unsigned)mport);
        return 0;
    }
    if (ds_tcpfwd_add == NULL) {
        ESP_LOGE("napt", "TCP port %u is not forwarded: no forwarder in this image", (unsigned)mport);
        return 0;
    }
    if (!ds_tcpfwd_add(maddr, mport, daddr, dport)) {
        ESP_LOGE("napt", "TCP port %u is not forwarded: the board cannot listen on it", (unsigned)mport);
        return 0;
    }
    return 1;
}

uint8_t ip_portmap_remove(uint8_t proto, uint16_t mport)
{
    return proto == DS_PROTO_TCP && ds_tcpfwd_remove != NULL && ds_tcpfwd_remove(mport);
}

void ip_napt_enable(uint32_t addr, int enable)
{
    (void)addr;
    if (enable)
        ESP_LOGE("napt", "NAT is not on: the lwIP of this image has no NAT engine");
}

esp_err_t esp_wifi_get_mode(wifi_mode_t *mode)
{
    if (mode == NULL)
        return ESP_ERR_INVALID_ARG;
    *mode = esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("WIFI_AP_DEF")) != NULL ? WIFI_MODE_AP : WIFI_MODE_NULL;
    return ESP_OK;
}

esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap_info)
{
    (void)ap_info;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block)
{
    (void)config;
    (void)block;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number)
{
    if (number != NULL)
        *number = 0;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records)
{
    (void)ap_records;
    if (number != NULL)
        *number = 0;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_connect(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_disconnect(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_get_max_tx_power(int8_t *power)
{
    (void)power;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_set_max_tx_power(int8_t power)
{
    (void)power;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t esp_wifi_set_country_code(const char *country, bool ieee80211d_enabled)
{
    (void)country;
    (void)ieee80211d_enabled;
    return ESP_ERR_NOT_SUPPORTED;
}

/* ================================================================ random numbers */
#if defined(DATASERVER_RTTHREAD) && defined(DATASERVER_TRNG)
#include "trng.h"
#endif

/* 0 = the bytes are random. Always asks for 16 bytes or more: the health check of the TRNG wants that many. */
static int random_bytes(unsigned char *out, size_t len)
{
#if defined(DATASERVER_RTTHREAD) && defined(DATASERVER_TRNG)
    unsigned char block[32];

    while (len > 0) {
        size_t n = len < sizeof(block) ? len : sizeof(block);

        if (ds_trng_read(block, sizeof(block)) != 0)
            return -1;
        memcpy(out, block, n);
        out += n;
        len -= n;
    }
    memset(block, 0, sizeof(block));
    return 0;
#elif defined(DATASERVER_RTTHREAD)
    (void)out;
    (void)len;
    return -1; /* no TRNG built in: no random numbers */
#else
    FILE *f = fopen("/dev/urandom", "rb");
    int ok;

    if (f == NULL)
        return -1;
    ok = fread(out, 1, len, f) == len;
    fclose(f);
    return ok ? 0 : -1;
#endif
}

void esp_fill_random(void *buf, size_t len)
{
    if (len > 0 && random_bytes((unsigned char *)buf, len) != 0) {
        ESP_LOGE("random", "no true random numbers: stopping (salts and keys must not be made of anything weaker)");
        abort();
    }
}

uint32_t esp_random(void)
{
    uint32_t v;

    esp_fill_random(&v, sizeof(v));
    return v;
}

/* ================================================================ what "show ota" asks */
const esp_partition_t *esp_ota_get_running_partition(void)
{
    return NULL;
}

const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *start)
{
    (void)start;
    return NULL;
}

const esp_partition_t *esp_ota_get_last_invalid_partition(void)
{
    return NULL;
}

esp_err_t esp_ota_get_state_partition(const esp_partition_t *p, esp_ota_img_states_t *state)
{
    (void)p;
    if (state != NULL)
        *state = ESP_OTA_IMG_UNDEFINED;
    return ESP_ERR_NOT_SUPPORTED;
}

const esp_app_desc_t *esp_app_get_description(void)
{
    static esp_app_desc_t d;

    if (d.version[0] == '\0') {
        snprintf(d.version, sizeof(d.version), "d211-adas gateway");
        snprintf(d.date, sizeof(d.date), "%s", __DATE__);
        snprintf(d.time, sizeof(d.time), "%s", __TIME__);
        snprintf(d.idf_ver, sizeof(d.idf_ver), "RT-Thread");
    }
    return &d;
}

/* ================================================================ netif, stations, gpio */
struct esp_netif_obj {
    const char *key, *dev;
    struct netif *test_netif;
};

static struct esp_netif_obj g_nif[] = {
    {"WIFI_AP_DEF", "w0", NULL},
    {"ETH_DEF", "e0", NULL},
};

esp_netif_t *esp_netif_get_handle_from_ifkey(const char *key)
{
    size_t i;

    for (i = 0; key != NULL && i < sizeof(g_nif) / sizeof(g_nif[0]); i++) {
        if (strcmp(g_nif[i].key, key) == 0)
            return &g_nif[i];
    }
    return NULL;
}

struct netif *esp_netif_get_netif_impl(esp_netif_t *h)
{
    if (h == NULL)
        return NULL;
#if defined(DATASERVER_RTTHREAD) && defined(RT_USING_NETDEV)
    {
        struct netdev *nd = netdev_get_by_name(h->dev);

        return nd != NULL ? (struct netif *)nd->user_data : NULL;
    }
#elif defined(DATASERVER_RTTHREAD)
    return NULL;
#else
    return h->test_netif;
#endif
}

void ds_compat_test_set_netif(const char *key, struct netif *n)
{
    esp_netif_t *h = esp_netif_get_handle_from_ifkey(key);

    if (h != NULL)
        h->test_netif = n;
}

static wifi_sta_info_t g_test_sta[ESP_WIFI_MAX_CONN_NUM];
static int g_test_nsta;

void ds_compat_test_set_stations(const wifi_sta_info_t *s, int n)
{
    if (n < 0)
        n = 0;
    if (n > ESP_WIFI_MAX_CONN_NUM)
        n = ESP_WIFI_MAX_CONN_NUM;
    if (n > 0)
        memcpy(g_test_sta, s, (size_t)n * sizeof(*s));
    g_test_nsta = n;
}

esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *list)
{
    if (list == NULL)
        return ESP_ERR_INVALID_ARG;
    memset(list, 0, sizeof(*list));
#if defined(DATASERVER_RTTHREAD) && !defined(RT_USING_WIFI)
    return ESP_ERR_NOT_SUPPORTED;
#elif defined(DATASERVER_RTTHREAD)
    {
        struct rt_wlan_info info[ESP_WIFI_MAX_CONN_NUM];
        int i, n;

        memset(info, 0, sizeof(info));
        n = rt_wlan_ap_get_sta_info(info, ESP_WIFI_MAX_CONN_NUM);
        if (n < 0)
            return ESP_FAIL;
        if (n > ESP_WIFI_MAX_CONN_NUM)
            n = ESP_WIFI_MAX_CONN_NUM;
        for (i = 0; i < n; i++) {
            memcpy(list->sta[i].mac, info[i].bssid, 6);
            list->sta[i].rssi = (int8_t)info[i].rssi;
        }
        list->num = n;
    }
#else
    memcpy(list->sta, g_test_sta, sizeof(g_test_sta));
    list->num = g_test_nsta;
#endif
    return ESP_OK;
}

static int g_gpio_last[64];
static int g_gpio_init;

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    int i;

    if (pin < 0 || pin >= 64)
        return ESP_ERR_INVALID_ARG;
    if (!g_gpio_init) {
        for (i = 0; i < 64; i++)
            g_gpio_last[i] = -1;
        g_gpio_init = 1;
    }
    g_gpio_last[pin] = level != 0;
#if defined(DATASERVER_RTTHREAD) && defined(RT_USING_PIN)
    rt_pin_write(pin, level != 0 ? PIN_HIGH : PIN_LOW);
#endif
    return ESP_OK;
}

int ds_compat_test_gpio_last(gpio_num_t pin)
{
    return pin >= 0 && pin < 64 && g_gpio_init ? g_gpio_last[pin] : -1;
}
