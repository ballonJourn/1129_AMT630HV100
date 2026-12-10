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

static int dataserver_start_default(void)
{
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
    if (!dataserver_http_running())
    {
        dataserver_config_t web;
        int tries;

        memset(&web, 0, sizeof(web));
        web.http_port = DATASERVER_HTTP_PORT;
        web.http_threads = DATASERVER_HTTP_THREADS;
        for (tries = 0; tries < 3; tries++)
        {
            if (dataserver_http_start(&web, 0) == 0)
                break;
            rt_thread_mdelay(500);
        }
        if (tries == 3)
        {
            rt_kprintf("dataserver: http port %d not started\n", DATASERVER_HTTP_PORT);
            return -1;
        }
    }
#endif
    return 0;
}

#ifdef DATASERVER_AUTOSTART
INIT_APP_EXPORT(dataserver_start_default);
#endif

static int dataserver(int argc, char **argv)
{
#ifdef DATASERVER_FILE_SERVER
    dataserver_stats_t st;
#endif

    if (argc >= 2 && strcmp(argv[1], "start") == 0) {
        if (dataserver_service_running())
            rt_kprintf("dataserver: already running\n");
        else if (dataserver_start_default() != 0)
            rt_kprintf("dataserver: start failed\n");
        else
            rt_kprintf("dataserver: started\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "status") != 0) {
        rt_kprintf("usage: dataserver [status|start]\n");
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
