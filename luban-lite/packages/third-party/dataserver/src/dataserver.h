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
    char     adas_addr[16]; /* the ADAS module on the cable; empty = relay off */
    int      adas_port;     /* 0 = relay off */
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
    int         relay_upload_hash; /* 1: an upload must carry X-Content-SHA256 and is only committed when the hash fits */
    const char *upgrade_commit_path; /* path on the ADAS module that POST /adas/_upgrade/commit is handed on to */
    const char *tcp_relay_rules;  /* "LPORT>MPORT,...": ports of the board whose bytes go on to the ADAS module as they are; NULL = off */
    int         tcp_relay_max;    /* connections at a time */
    int         tcp_relay_idle_s; /* a connection that carries nothing for this long is closed */
    int         tcp_relay_door_s; /* how long a login keeps the door open for the address of the phone */
    int         portmap_tcp_max;  /* connections at a time through the TCP forwards of the port maps */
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
/* Hotspot channel from the serial console: 0 (the driver default, 2.4 GHz), 1..13, or 36 40 44 48 149 153 157 161 165
 * (5 GHz). -1 if it is none of these, -2 if the settings are not available or cannot be written. */
int  dataserver_set_ap_channel(int channel);
/* Address and port of the ADAS module from the serial console: -1 if the address is not one that can be used (an IPv4
 * address of the Ethernet subnet, not the board itself), -2 if the settings are not available or cannot be written.
 * "" or "off" switch the relay off, port 0 does too, port -1 keeps the stored port. Takes effect at the next start,
 * like the other relay settings. */
int  dataserver_set_adas(const char *addr, int port);
/* 1 if a client with this IPv4 address (host byte order) is on the Ethernet side, or if zones are off */
int  dataserver_zone_is_lan(uint32_t ip);
void dataserver_rate_set(unsigned mbit);
int  dataserver_rate_allow(unsigned len);
void dataserver_get_stats(dataserver_stats_t *out);

#endif
