/* ds_argtable.h: the part of argtable3 that the console of esp32_nat_router uses, for the commands that read
 * their words with argtable (the set_* ones): arg_str0/1/n, arg_int0/1/n, arg_lit0/1/n, arg_end, arg_parse and
 * arg_print_errors. Not argtable3, written for this package; the layout of the structures is what the callers
 * touch (count, sval, ival, and the table as an array of pointers that ends with an arg_end). */
#ifndef DS_ARGTABLE_H
#define DS_ARGTABLE_H

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

struct arg_hdr {
    char flag;
    const char *shortopts;
    const char *longopts;
    const char *datatype;
    const char *glossary;
    int mincount;
    int maxcount;
};

struct arg_lit {
    struct arg_hdr hdr;
    int count;
};

struct arg_int {
    struct arg_hdr hdr;
    int count;
    int *ival;
};

struct arg_str {
    struct arg_hdr hdr;
    int count;
    const char **sval;
};

struct arg_end {
    struct arg_hdr hdr;
    int count;
    int *error;           /* ARG_E_... of each fault */
    void **parent;        /* the entry it is about */
    const char **argv;    /* the word it is about */
    int maxcount;
};

enum { ARG_E_MISSING = 1, ARG_E_EXCESS = 2, ARG_E_BADINT = 3, ARG_E_BADOPT = 4, ARG_E_NOVALUE = 5 };

struct arg_lit *arg_lit0(const char *shortopts, const char *longopts, const char *glossary);
struct arg_lit *arg_lit1(const char *shortopts, const char *longopts, const char *glossary);
struct arg_lit *arg_litn(const char *shortopts, const char *longopts, int mincount, int maxcount, const char *glossary);
struct arg_int *arg_int0(const char *shortopts, const char *longopts, const char *datatype, const char *glossary);
struct arg_int *arg_int1(const char *shortopts, const char *longopts, const char *datatype, const char *glossary);
struct arg_int *arg_intn(const char *shortopts, const char *longopts, const char *datatype, int mincount, int maxcount,
                         const char *glossary);
struct arg_str *arg_str0(const char *shortopts, const char *longopts, const char *datatype, const char *glossary);
struct arg_str *arg_str1(const char *shortopts, const char *longopts, const char *datatype, const char *glossary);
struct arg_str *arg_strn(const char *shortopts, const char *longopts, const char *datatype, int mincount, int maxcount,
                         const char *glossary);
struct arg_end *arg_end(int maxerrors);

/* the number of faults; 0 = the words fit the table. The words are argv[1..]: argv[0] is the name of the command. */
int arg_parse(int argc, char **argv, void **argtable);
void arg_print_errors(FILE *fp, struct arg_end *end, const char *progname);
/* the names and the glossary of the entries, one per line */
void arg_print_glossary(FILE *fp, void **argtable, const char *format);
void arg_freetable(void **argtable, size_t n);

#ifdef __cplusplus
}
#endif

#endif
