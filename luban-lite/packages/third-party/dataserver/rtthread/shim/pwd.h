#ifndef DATASERVER_SHIM_PWD_H
#define DATASERVER_SHIM_PWD_H

struct passwd {
    char *pw_name;
    int   pw_uid;
    int   pw_gid;
};

struct passwd *getpwnam(const char *name);

#endif
