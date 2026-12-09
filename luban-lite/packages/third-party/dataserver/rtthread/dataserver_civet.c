#ifdef DATASERVER_RTTHREAD
#include <rtconfig.h>
#endif

#ifndef DATASERVER_HTTP_STACK
#define DATASERVER_HTTP_STACK 65536
#endif

#define NO_SSL
#define NO_SSL_DL
#define NO_CGI
#define USE_SERVER_STATS
#define USE_STACK_SIZE DATASERVER_HTTP_STACK
#define MG_BUF_LEN 4096

#include "../src/d211adasweb.c"
