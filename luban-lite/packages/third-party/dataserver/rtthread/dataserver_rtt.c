#ifdef DATASERVER_RTTHREAD

#include <rtthread.h>
#include <string.h>
#include "dataserver.h"
#include "dsstat.h"
#include "netmon.h"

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
#ifndef DATASERVER_HTTP_THREADS
#define DATASERVER_HTTP_THREADS  2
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
    web.http_port = DATASERVER_HTTP_PORT;
    web.http_threads = DATASERVER_HTTP_THREADS;
    web.http_acl = DATASERVER_HTTP_ACL;
    web.http_auth_file = DATASERVER_AUTH_FILE;
    web.http_auth_user = DATASERVER_AUTH_USER;
    web.http_auth_realm = DATASERVER_AUTH_REALM;
    web.http_auth_password = DATASERVER_AUTH_PASSWORD;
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
        cfg.http_port = DATASERVER_HTTP_PORT;
        cfg.http_threads = DATASERVER_HTTP_THREADS;
        cfg.http_acl = DATASERVER_HTTP_ACL;
        cfg.http_auth_file = DATASERVER_AUTH_FILE;
        cfg.http_auth_user = DATASERVER_AUTH_USER;
        cfg.http_auth_realm = DATASERVER_AUTH_REALM;
        cfg.http_auth_password = DATASERVER_AUTH_PASSWORD;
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
    if (argc >= 2 && strcmp(argv[1], "status") != 0) {
        rt_kprintf("usage: dataserver [status|start|passwd NEW]\n");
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
    rt_kprintf("dataserver: file server not built, the board only forwards\n");
#endif
    rt_kprintf("  stats endpoint: %s, port %d\n",
               dsstat_running() ? "running" : "off", DATASERVER_STAT_PORT);
    return 0;
}
MSH_CMD_EXPORT(dataserver, dataServer status/start (stats port, file server if built));

#endif
