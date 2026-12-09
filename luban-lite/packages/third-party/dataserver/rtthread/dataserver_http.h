#ifndef DATASERVER_HTTP_H
#define DATASERVER_HTTP_H

typedef struct {
    int         port;
    int         threads;
    const char *root;
} dsh_config_t;

void dsh_default_config(dsh_config_t *cfg);
int  dsh_start(const dsh_config_t *cfg);
void dsh_stop(void);
int  dsh_running(void);

#endif
