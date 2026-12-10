#ifndef DATASERVER_H
#define DATASERVER_H

#include <stdint.h>
#include <stddef.h>

#define DATASERVER_ROOT_MAX   64
#define DATASERVER_MAX_DEPTH  8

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
void dataserver_rate_set(unsigned mbit);
int  dataserver_rate_allow(unsigned len);
void dataserver_get_stats(dataserver_stats_t *out);

#endif
