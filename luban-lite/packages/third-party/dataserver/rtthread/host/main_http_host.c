#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "dataserver_http.h"

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
    (void)sig;
    stop = 1;
}

int main(int argc, char **argv)
{
    dsh_config_t cfg;

    if (argc < 3) {
        fprintf(stderr, "usage: %s ROOT PORT [THREADS]\n", argv[0]);
        return 2;
    }
    dsh_default_config(&cfg);
    cfg.root = argv[1];
    cfg.port = atoi(argv[2]);
    if (argc > 3)
        cfg.threads = atoi(argv[3]);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    if (dsh_start(&cfg) != 0)
        return 1;
    printf("listening %d\n", cfg.port);
    fflush(stdout);
    while (!stop)
        usleep(100000);
    dsh_stop();
    return 0;
}
