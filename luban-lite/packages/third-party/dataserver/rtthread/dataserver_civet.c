#ifdef DATASERVER_RTTHREAD
#include <rtconfig.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <sys/utsname.h>
#include <pwd.h>

#ifndef R_OK
#define R_OK 4
#endif
#ifndef W_OK
#define W_OK 2
#endif
#ifndef X_OK
#define X_OK 1
#endif
#ifndef F_OK
#define F_OK 0
#endif

extern int fseeko(FILE *stream, off_t offset, int whence);

struct linger {
    int l_onoff;
    int l_linger;
};

static int ds_uname(struct utsname *n)
{
    memset(n, 0, sizeof(*n));
    strcpy(n->sysname, "RT-Thread");
    strcpy(n->nodename, "d211");
    strcpy(n->release, "-");
    strcpy(n->version, "-");
    strcpy(n->machine, "riscv64");
    return 0;
}

static int ds_getnameinfo(const struct sockaddr *sa, socklen_t sl, char *host, unsigned hl,
                          char *serv, unsigned servl, int flags)
{
    const struct sockaddr_in *in = (const struct sockaddr_in *)sa;
    const unsigned char *b = (const unsigned char *)&in->sin_addr;

    (void)sl;
    (void)serv;
    (void)servl;
    (void)flags;
    return snprintf(host, hl, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]) > 0 ? 0 : -1;
}

#define NI_NUMERICHOST 1
#define uname          ds_uname
#define getnameinfo    ds_getnameinfo
#define flockfile(f)   ((void)(f))
#define funlockfile(f) ((void)(f))
#define popen(c, m)    ((FILE *)0)
#define pclose(f)      (-1)
#define setgid(g)      (-1)
#define setuid(u)      (-1)
#define setgroups(n, l) (-1)
#define getpwnam(n)    ((struct passwd *)0)
#define fchmod(f, m)   (0)
#define getuid()       (0)
#define sigaction(s, a, o) (0)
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
