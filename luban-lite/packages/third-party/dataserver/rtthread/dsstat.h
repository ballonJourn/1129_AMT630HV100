#ifndef DSSTAT_H
#define DSSTAT_H

#include <stddef.h>
#include <stdint.h>
#include "dataserver.h"
#include "netmon.h"

#define DSSTAT_JSON_MAX  2560

int dsstat_format(char *buf, size_t len, uint64_t uptime_ms,
                  const netmon_if_t *ifs, int nif, int64_t ip_forwarded,
                  int ds_running, const dataserver_stats_t *ds,
                  const netmon_lwip_t *lw);

int dsstat_start(int port, netmon_snapshot_fn ifs, netmon_forwarded_fn fw, netmon_lwip_fn lw);
int dsstat_running(void);
int dsstat_snapshot(char *buf, size_t len);

#endif
