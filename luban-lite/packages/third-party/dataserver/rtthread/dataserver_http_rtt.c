#ifdef DATASERVER_RTTHREAD

#include <rtthread.h>
#include <string.h>
#include "dataserver_http.h"

#ifndef DATASERVER_ROOT
#define DATASERVER_ROOT          "/data/adas"
#endif
#ifndef DATASERVER_HTTP_PORT
#define DATASERVER_HTTP_PORT     8080
#endif
#ifndef DATASERVER_HTTP_THREADS
#define DATASERVER_HTTP_THREADS  2
#endif

static int dataserver_http_start_default(void)
{
    dsh_config_t cfg;

    dsh_default_config(&cfg);
    cfg.port = DATASERVER_HTTP_PORT;
    cfg.threads = DATASERVER_HTTP_THREADS;
    cfg.root = DATASERVER_ROOT;
    return dsh_start(&cfg);
}

#ifdef DATASERVER_AUTOSTART
INIT_APP_EXPORT(dataserver_http_start_default);
#endif

static int dataserver_http(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "start") == 0) {
        if (dsh_running())
            rt_kprintf("dataserver_http: already running\n");
        else if (dataserver_http_start_default() != 0)
            rt_kprintf("dataserver_http: start failed\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "stop") == 0) {
        dsh_stop();
        return 0;
    }
    rt_kprintf("dataserver_http: %s, port %d, root %s, %d threads\n",
               dsh_running() ? "running" : "stopped", DATASERVER_HTTP_PORT,
               DATASERVER_ROOT, DATASERVER_HTTP_THREADS);
    rt_kprintf("usage: dataserver_http [status|start|stop]\n");
    return 0;
}
MSH_CMD_EXPORT(dataserver_http, dataServer HTTP service status/start/stop);

#endif
