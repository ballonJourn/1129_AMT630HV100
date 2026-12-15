/* Host test of the argtable subset (ds_argtable.c) and of the console table that stands in for esp_console
 * (ds_console.c): the words of a command line, the faults, the quotes, the dispatch. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ds_argtable.h"
#include "ds_console.h"

static int g_fail, g_checks;

#define CHECK(cond, ...)                          \
    do {                                          \
        g_checks++;                               \
        if (!(cond)) {                            \
            g_fail++;                             \
            printf("FAIL line %d: ", __LINE__);   \
            printf(__VA_ARGS__);                  \
            printf("\n");                         \
        }                                         \
    } while (0)

static struct {
    struct arg_str *ssid;
    struct arg_str *password;
    struct arg_int *channel;
    struct arg_lit *hidden;
    struct arg_end *end;
} t;

static void *table[6];

static int parse(const char *line_words, char *errs, size_t cap)
{
    static char buf[200]; /* the values point into it: it must outlive the call */
    char *argv[16];
    int argc = 0, n;
    char *tok;
    FILE *f;
    char *mem = NULL;
    size_t memlen = 0;

    snprintf(buf, sizeof(buf), "%s", line_words);
    for (tok = strtok(buf, " "); tok != NULL && argc < 15; tok = strtok(NULL, " "))
        argv[argc++] = tok;
    argv[argc] = NULL;
    n = arg_parse(argc, argv, table);
    f = open_memstream(&mem, &memlen);
    arg_print_errors(f, t.end, argv[0]);
    fclose(f);
    snprintf(errs, cap, "%s", mem != NULL ? mem : "");
    free(mem);
    return n;
}

static int g_calls, g_argc;
static char g_words[8][40];

static int cmd_echo(int argc, char **argv)
{
    int i;

    g_calls++;
    g_argc = argc;
    for (i = 0; i < argc && i < 8; i++)
        snprintf(g_words[i], sizeof(g_words[i]), "%s", argv[i]);
    return 40 + argc;
}

static int cmd_other(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return 7;
}

int main(void)
{
    char e[300];
    int n, i;
    esp_console_cmd_t c = {"echo", "echoes", NULL, cmd_echo, NULL};

    t.ssid = arg_str1(NULL, NULL, "<ssid>", "name of the network");
    t.password = arg_str0(NULL, NULL, "<password>", "its password");
    t.channel = arg_int0("c", "channel", "<n>", "radio channel");
    t.hidden = arg_lit0("h", "hidden", "hide the name");
    t.end = arg_end(4);
    table[0] = t.ssid; table[1] = t.password; table[2] = t.channel; table[3] = t.hidden; table[4] = t.end; table[5] = NULL;

    /* words in their places */
    CHECK(parse("set MyNet", e, sizeof(e)) == 0 && t.ssid->count == 1 && strcmp(t.ssid->sval[0], "MyNet") == 0 && t.password->count == 0, "one word is the name");
    CHECK(parse("set MyNet secret", e, sizeof(e)) == 0 && t.password->count == 1 && strcmp(t.password->sval[0], "secret") == 0, "two words are name and password");
    CHECK(parse("set MyNet -c 6", e, sizeof(e)) == 0 && t.channel->count == 1 && t.channel->ival[0] == 6, "a short option with its value apart");
    CHECK(parse("set MyNet -c11", e, sizeof(e)) == 0 && t.channel->ival[0] == 11, "a short option with its value attached");
    CHECK(parse("set MyNet --channel 13", e, sizeof(e)) == 0 && t.channel->ival[0] == 13, "a long option with its value apart");
    CHECK(parse("set MyNet --channel=9", e, sizeof(e)) == 0 && t.channel->ival[0] == 9, "a long option with =");
    CHECK(parse("set -c 3 MyNet pw", e, sizeof(e)) == 0 && t.ssid->count == 1 && strcmp(t.ssid->sval[0], "MyNet") == 0 && t.channel->ival[0] == 3, "options may stand before the words");
    CHECK(parse("set MyNet -h", e, sizeof(e)) == 0 && t.hidden->count == 1, "a flag without a value");
    CHECK(parse("set MyNet --hidden", e, sizeof(e)) == 0 && t.hidden->count == 1, "its long name");
    CHECK(parse("set MyNet -c 0x10", e, sizeof(e)) == 0 && t.channel->ival[0] == 16, "a number in hex");
    CHECK(parse("set MyNet -c -5", e, sizeof(e)) == 0 && t.channel->ival[0] == -5, "a negative number is a value, not an option");

    /* counts start again with every parse */
    parse("set A B -c 5 -h", e, sizeof(e));
    CHECK(parse("set C", e, sizeof(e)) == 0 && t.password->count == 0 && t.channel->count == 0 && t.hidden->count == 0, "nothing is kept from the last line");

    /* faults, and what is said about them */
    n = parse("set", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "set: missing option <ssid>") != NULL, "a word that is missing: %d, %s", n, e);
    n = parse("set a b c", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "too many arguments") != NULL && strstr(e, "\"c\"") != NULL, "a word too many: %d, %s", n, e);
    n = parse("set a -c x", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "invalid argument \"x\" to option -c") != NULL, "a number that is none: %d, %s", n, e);
    n = parse("set a -c 12x", e, sizeof(e));
    CHECK(n == 1, "a number with rubbish behind it is no number");
    n = parse("set a -c", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "needs a value") != NULL, "an option without its value: %d, %s", n, e);
    n = parse("set a -z", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "invalid option \"-z\"") != NULL, "an option that does not exist: %d, %s", n, e);
    n = parse("set a --nope", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "invalid option \"--nope\"") != NULL, "a long one that does not exist");
    n = parse("set a -c 1 -c 2", e, sizeof(e));
    CHECK(n == 1 && strstr(e, "too many") != NULL, "an option given twice that is allowed once");
    n = parse("set -z -y", e, sizeof(e));
    CHECK(n == 3, "all faults are counted, up to the room of the end: %d", n);
    n = parse("set -z -y -x -w -v -u", e, sizeof(e));
    CHECK(n == 4, "and no more than the end has room for: %d", n);

    /* the console table */
    CHECK(esp_console_cmd_register(&c) == ESP_OK && ds_console_count() == 1, "a command is registered");
    CHECK(ds_console_run("echo one two") == 43 && g_calls == 1 && g_argc == 3 && strcmp(g_words[0], "echo") == 0 && strcmp(g_words[2], "two") == 0, "it is run with its words and its return value is given back");
    CHECK(ds_console_run("   echo    spaced   ") == 42 && g_argc == 2 && strcmp(g_words[1], "spaced") == 0, "blanks are no words");
    CHECK(ds_console_run("echo \"My Net\" 'x y' plain") == 44 && g_argc == 4 && strcmp(g_words[1], "My Net") == 0 && strcmp(g_words[2], "x y") == 0, "quotes keep a word together");
    CHECK(ds_console_run("echo a\"b c\"d") == 42 && strcmp(g_words[1], "ab cd") == 0, "a quote in the middle of a word");
    CHECK(ds_console_run("echo \"\"") == 42 && g_words[1][0] == '\0', "an empty word in quotes is a word");
    CHECK(ds_console_run("echo \"open") == -2, "a quote that is not closed is refused");
    CHECK(ds_console_run("nothing here") == -1, "no such command");
    CHECK(ds_console_run("") == -1 && ds_console_run("   ") == -1, "an empty line is no command");
    CHECK(ds_console_run(NULL) == -2, "no line");
    g_calls = 0;
    ds_console_run("echo \"open");
    CHECK(g_calls == 0, "a line that cannot be read runs nothing");
    c.func = cmd_other;
    CHECK(esp_console_cmd_register(&c) == ESP_OK && ds_console_count() == 1 && ds_console_run("echo") == 7, "registered again under the same name: replaced");
    {
        esp_console_cmd_t bad1 = {"bad name", "h", NULL, cmd_echo, NULL}, bad2 = {NULL, "h", NULL, cmd_echo, NULL}, bad3 = {"x", "h", NULL, NULL, NULL}, bad4 = {"", "h", NULL, cmd_echo, NULL};

        CHECK(esp_console_cmd_register(&bad1) == ESP_ERR_INVALID_ARG && esp_console_cmd_register(&bad2) == ESP_ERR_INVALID_ARG &&
                  esp_console_cmd_register(&bad3) == ESP_ERR_INVALID_ARG && esp_console_cmd_register(&bad4) == ESP_ERR_INVALID_ARG &&
                  esp_console_cmd_register(NULL) == ESP_ERR_INVALID_ARG, "a name with a blank, no name, no function: refused");
    }
    {
        char name[16];
        int rc = ESP_OK;

        for (i = 0; i < 70 && rc == ESP_OK; i++) {
            esp_console_cmd_t x = {name, "h", NULL, cmd_other, NULL};

            snprintf(name, sizeof(name), "cmd%d", i);
            rc = esp_console_cmd_register(&x);
        }
        CHECK(rc == ESP_ERR_NO_MEM && ds_console_count() == 64, "the table has room for 64 (%d)", ds_console_count());
    }
    ESP_ERROR_CHECK(ESP_OK);
    CHECK(ds_console_get(0) != NULL && ds_console_get(64) == NULL && ds_console_get(-1) == NULL, "commands by index");

    printf("test_console: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
