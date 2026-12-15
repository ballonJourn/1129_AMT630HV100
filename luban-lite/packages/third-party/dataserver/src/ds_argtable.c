/* ds_argtable.c: see ds_argtable.h. Not from argtable3 and not from esp32_nat_router. */
#include "ds_argtable.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum { K_LIT = 1, K_INT, K_STR, K_END };

/* the kind of an entry is kept in front of its hdr: the callers hold struct pointers, the parser gets void pointers */
static void hdr_init(struct arg_hdr *h, char kind, const char *shortopts, const char *longopts, const char *datatype,
                     const char *glossary, int mincount, int maxcount)
{
    h->flag = kind;
    h->shortopts = shortopts;
    h->longopts = longopts;
    h->datatype = datatype;
    h->glossary = glossary;
    h->mincount = mincount;
    h->maxcount = maxcount;
}

struct arg_lit *arg_litn(const char *s, const char *l, int mincount, int maxcount, const char *glossary)
{
    struct arg_lit *a = (struct arg_lit *)calloc(1, sizeof(*a));

    if (a != NULL)
        hdr_init(&a->hdr, K_LIT, s, l, NULL, glossary, mincount, maxcount);
    return a;
}

struct arg_lit *arg_lit0(const char *s, const char *l, const char *g)
{
    return arg_litn(s, l, 0, 1, g);
}

struct arg_lit *arg_lit1(const char *s, const char *l, const char *g)
{
    return arg_litn(s, l, 1, 1, g);
}

struct arg_int *arg_intn(const char *s, const char *l, const char *datatype, int mincount, int maxcount, const char *glossary)
{
    struct arg_int *a = (struct arg_int *)calloc(1, sizeof(*a));

    if (a == NULL)
        return NULL;
    a->ival = (int *)calloc((size_t)(maxcount > 0 ? maxcount : 1), sizeof(int));
    if (a->ival == NULL) {
        free(a);
        return NULL;
    }
    hdr_init(&a->hdr, K_INT, s, l, datatype, glossary, mincount, maxcount);
    return a;
}

struct arg_int *arg_int0(const char *s, const char *l, const char *d, const char *g)
{
    return arg_intn(s, l, d, 0, 1, g);
}

struct arg_int *arg_int1(const char *s, const char *l, const char *d, const char *g)
{
    return arg_intn(s, l, d, 1, 1, g);
}

struct arg_str *arg_strn(const char *s, const char *l, const char *datatype, int mincount, int maxcount, const char *glossary)
{
    struct arg_str *a = (struct arg_str *)calloc(1, sizeof(*a));

    if (a == NULL)
        return NULL;
    a->sval = (const char **)calloc((size_t)(maxcount > 0 ? maxcount : 1), sizeof(char *));
    if (a->sval == NULL) {
        free(a);
        return NULL;
    }
    hdr_init(&a->hdr, K_STR, s, l, datatype, glossary, mincount, maxcount);
    return a;
}

struct arg_str *arg_str0(const char *s, const char *l, const char *d, const char *g)
{
    return arg_strn(s, l, d, 0, 1, g);
}

struct arg_str *arg_str1(const char *s, const char *l, const char *d, const char *g)
{
    return arg_strn(s, l, d, 1, 1, g);
}

struct arg_end *arg_end(int maxerrors)
{
    struct arg_end *a = (struct arg_end *)calloc(1, sizeof(*a));

    if (a == NULL)
        return NULL;
    if (maxerrors < 1)
        maxerrors = 1;
    a->error = (int *)calloc((size_t)maxerrors, sizeof(int));
    a->parent = (void **)calloc((size_t)maxerrors, sizeof(void *));
    a->argv = (const char **)calloc((size_t)maxerrors, sizeof(char *));
    if (a->error == NULL || a->parent == NULL || a->argv == NULL) {
        free(a->error);
        free(a->parent);
        free(a->argv);
        free(a);
        return NULL;
    }
    a->maxcount = maxerrors;
    hdr_init(&a->hdr, K_END, NULL, NULL, NULL, NULL, 0, 0);
    return a;
}

static struct arg_hdr *H(void *e)
{
    return (struct arg_hdr *)e;
}

static int *count_of(void *e)
{
    /* count follows the hdr in lit, int, str and end alike */
    return (int *)((char *)e + sizeof(struct arg_hdr));
}

static int is_positional(void *e)
{
    return H(e)->shortopts == NULL && H(e)->longopts == NULL;
}

static void fault(struct arg_end *end, int code, void *entry, const char *word)
{
    if (end != NULL && end->count < end->maxcount) {
        end->error[end->count] = code;
        end->parent[end->count] = entry;
        end->argv[end->count] = word;
        end->count++;
    }
}

/* does this entry carry the short option c? */
static int has_short(void *e, char c)
{
    return H(e)->shortopts != NULL && strchr(H(e)->shortopts, c) != NULL;
}

/* does this entry carry the long option of name n (length len)? */
static int has_long(void *e, const char *n, size_t len)
{
    const char *p = H(e)->longopts;

    while (p != NULL && *p != '\0') {
        const char *comma = strchr(p, ',');
        size_t l = comma != NULL ? (size_t)(comma - p) : strlen(p);

        if (l == len && strncmp(p, n, len) == 0)
            return 1;
        p = comma != NULL ? comma + 1 : p + l;
    }
    return 0;
}

static int store(void *e, const char *value, struct arg_end *end, const char *word)
{
    int *cnt = count_of(e);
    struct arg_hdr *h = H(e);

    if (*cnt >= h->maxcount) {
        fault(end, ARG_E_EXCESS, e, word);
        return 1;
    }
    if (h->flag == K_LIT) {
        (*cnt)++;
        return 0;
    }
    if (h->flag == K_STR) {
        ((struct arg_str *)e)->sval[*cnt] = value;
        (*cnt)++;
        return 0;
    }
    {
        char *stop = NULL;
        long v;

        errno = 0;
        v = strtol(value, &stop, 0);
        if (value[0] == '\0' || *stop != '\0' || errno != 0 || v > 2147483647L || v < -2147483647L - 1) {
            (void)word;
            fault(end, ARG_E_BADINT, e, value); /* the text that is no number, as argtable says it */
            return 1;
        }
        ((struct arg_int *)e)->ival[*cnt] = (int)v;
        (*cnt)++;
    }
    return 0;
}

int arg_parse(int argc, char **argv, void **argtable)
{
    struct arg_end *end = NULL;
    int n = 0, i;

    if (argtable == NULL)
        return 1;
    while (argtable[n] != NULL && !(H(argtable[n])->flag == K_END)) {
        *count_of(argtable[n]) = 0;
        n++;
    }
    if (argtable[n] != NULL) {
        end = (struct arg_end *)argtable[n];
        end->count = 0;
    }
    for (i = 1; i < argc; i++) {
        char *w = argv[i];
        int j, taken = 0;

        if (w[0] == '-' && w[1] == '-' && w[2] != '\0') {
            const char *eq = strchr(w + 2, '=');
            size_t len = eq != NULL ? (size_t)(eq - (w + 2)) : strlen(w + 2);

            for (j = 0; j < n && !taken; j++) {
                if (is_positional(argtable[j]) || !has_long(argtable[j], w + 2, len))
                    continue;
                taken = 1;
                if (H(argtable[j])->flag == K_LIT)
                    store(argtable[j], NULL, end, w);
                else if (eq != NULL)
                    store(argtable[j], eq + 1, end, w);
                else if (i + 1 < argc)
                    store(argtable[j], argv[++i], end, w);
                else
                    fault(end, ARG_E_NOVALUE, argtable[j], w);
            }
            if (!taken)
                fault(end, ARG_E_BADOPT, NULL, w);
        } else if (w[0] == '-' && w[1] != '\0' && !(w[1] >= '0' && w[1] <= '9')) {
            for (j = 0; j < n && !taken; j++) {
                if (is_positional(argtable[j]) || !has_short(argtable[j], w[1]))
                    continue;
                taken = 1;
                if (H(argtable[j])->flag == K_LIT)
                    store(argtable[j], NULL, end, w);
                else if (w[2] != '\0')
                    store(argtable[j], w + 2, end, w);
                else if (i + 1 < argc)
                    store(argtable[j], argv[++i], end, w);
                else
                    fault(end, ARG_E_NOVALUE, argtable[j], w);
            }
            if (!taken)
                fault(end, ARG_E_BADOPT, NULL, w);
        } else {
            /* a word without a dash goes to the first positional entry that still has room */
            for (j = 0; j < n && !taken; j++) {
                if (!is_positional(argtable[j]) || *count_of(argtable[j]) >= H(argtable[j])->maxcount)
                    continue;
                taken = 1;
                store(argtable[j], w, end, w);
            }
            if (!taken)
                fault(end, ARG_E_EXCESS, NULL, w);
        }
    }
    for (i = 0; i < n; i++) {
        if (*count_of(argtable[i]) < H(argtable[i])->mincount)
            fault(end, ARG_E_MISSING, argtable[i], NULL);
    }
    return end != NULL ? end->count : 0;
}

static void name_of(FILE *fp, void *e)
{
    struct arg_hdr *h = H(e);

    if (e == NULL)
        return;
    if (h->shortopts != NULL && h->shortopts[0] != '\0')
        fprintf(fp, "-%c", h->shortopts[0]);
    else if (h->longopts != NULL && h->longopts[0] != '\0')
        fprintf(fp, "--%s", h->longopts);
    else if (h->datatype != NULL)
        fprintf(fp, "%s", h->datatype);
    else
        fprintf(fp, "argument");
}

void arg_print_errors(FILE *fp, struct arg_end *end, const char *progname)
{
    int i;

    if (end == NULL)
        return;
    for (i = 0; i < end->count; i++) {
        fprintf(fp, "%s: ", progname);
        switch (end->error[i]) {
        case ARG_E_MISSING:
            fprintf(fp, "missing option ");
            name_of(fp, end->parent[i]);
            break;
        case ARG_E_EXCESS:
            fprintf(fp, "too many arguments");
            if (end->argv[i] != NULL)
                fprintf(fp, " (\"%s\")", end->argv[i]);
            break;
        case ARG_E_BADINT:
            fprintf(fp, "invalid argument \"%s\" to option ", end->argv[i]);
            name_of(fp, end->parent[i]);
            break;
        case ARG_E_NOVALUE:
            fprintf(fp, "option \"%s\" needs a value", end->argv[i]);
            break;
        default:
            fprintf(fp, "invalid option \"%s\"", end->argv[i]);
            break;
        }
        fprintf(fp, "\n");
    }
}

void arg_print_glossary(FILE *fp, void **argtable, const char *format)
{
    int i;

    (void)format;
    for (i = 0; argtable[i] != NULL && H(argtable[i])->flag != K_END; i++) {
        fprintf(fp, "  ");
        name_of(fp, argtable[i]);
        if (H(argtable[i])->glossary != NULL)
            fprintf(fp, "  %s", H(argtable[i])->glossary);
        fprintf(fp, "\n");
    }
}

void arg_freetable(void **argtable, size_t n)
{
    size_t i;

    for (i = 0; i < n && argtable[i] != NULL; i++) {
        struct arg_hdr *h = H(argtable[i]);

        if (h->flag == K_INT)
            free(((struct arg_int *)argtable[i])->ival);
        else if (h->flag == K_STR)
            free(((struct arg_str *)argtable[i])->sval);
        else if (h->flag == K_END) {
            free(((struct arg_end *)argtable[i])->error);
            free(((struct arg_end *)argtable[i])->parent);
            free(((struct arg_end *)argtable[i])->argv);
        }
        free(argtable[i]);
        argtable[i] = NULL;
    }
}
