/* ds_console.c: see ds_console.h. Not from the repository. */
#include "ds_console.h"

#include <ctype.h>
#include <string.h>

#include "ds_argtable.h"

#define DS_CONSOLE_MAX 64
#define DS_CONSOLE_WORDS 24
#define DS_CONSOLE_LINE 256

static esp_console_cmd_t g_cmd[DS_CONSOLE_MAX];
static int g_ncmd;

static char *dup(const char *s)
{
    char *d;

    if (s == NULL)
        return NULL;
    d = (char *)malloc(strlen(s) + 1);
    if (d != NULL)
        strcpy(d, s);
    return d;
}

/* as the console of ESP-IDF does, the strings are copied: the caller may register from a buffer on its stack */
static esp_err_t put(esp_console_cmd_t *slot, const esp_console_cmd_t *cmd)
{
    char *name = dup(cmd->command), *help = dup(cmd->help), *hint = dup(cmd->hint);

    if (name == NULL || (cmd->help != NULL && help == NULL) || (cmd->hint != NULL && hint == NULL)) {
        free(name);
        free(help);
        free(hint);
        return ESP_ERR_NO_MEM;
    }
    if (slot->command != NULL) {
        free((void *)slot->command);
        free((void *)slot->help);
        free((void *)slot->hint);
    }
    *slot = *cmd;
    slot->command = name;
    slot->help = help;
    slot->hint = hint;
    return ESP_OK;
}

esp_err_t esp_console_cmd_register(const esp_console_cmd_t *cmd)
{
    int i;

    if (cmd == NULL || cmd->command == NULL || cmd->command[0] == '\0' || cmd->func == NULL || strchr(cmd->command, ' ') != NULL)
        return ESP_ERR_INVALID_ARG;
    for (i = 0; i < g_ncmd; i++) {
        if (strcmp(g_cmd[i].command, cmd->command) == 0)
            return put(&g_cmd[i], cmd); /* registered again: the new one counts, as in ESP-IDF's console */
    }
    if (g_ncmd >= DS_CONSOLE_MAX)
        return ESP_ERR_NO_MEM;
    {
        esp_err_t r = put(&g_cmd[g_ncmd], cmd);

        if (r == ESP_OK)
            g_ncmd++;
        return r;
    }
}

int ds_console_count(void)
{
    return g_ncmd;
}

const esp_console_cmd_t *ds_console_get(int index)
{
    return index >= 0 && index < g_ncmd ? &g_cmd[index] : NULL;
}

int ds_console_exec(int argc, char **argv)
{
    int i;

    if (argc < 1 || argv == NULL || argv[0] == NULL)
        return -1;
    for (i = 0; i < g_ncmd; i++) {
        if (strcmp(g_cmd[i].command, argv[0]) == 0)
            return g_cmd[i].func(argc, argv);
    }
    return -1;
}

int ds_console_run(const char *line)
{
    char buf[DS_CONSOLE_LINE];
    char *argv[DS_CONSOLE_WORDS + 1];
    int argc = 0;
    char *r, *w;

    if (line == NULL || strlen(line) >= sizeof(buf))
        return -2;
    strcpy(buf, line);
    r = w = buf;
    for (;;) {
        char quote = 0;

        while (*r != '\0' && isspace((unsigned char)*r))
            r++;
        if (*r == '\0')
            break;
        if (argc >= DS_CONSOLE_WORDS)
            return -2;
        argv[argc++] = w;
        while (*r != '\0' && (quote != 0 || !isspace((unsigned char)*r))) {
            if (quote != 0) {
                if (*r == quote) {
                    quote = 0;
                    r++;
                } else {
                    *w++ = *r++;
                }
            } else if (*r == '"' || *r == '\'') {
                quote = *r++;
            } else {
                *w++ = *r++;
            }
        }
        if (quote != 0)
            return -2; /* a quote that is not closed */
        if (*r != '\0')
            r++;
        *w++ = '\0';
    }
    argv[argc] = NULL;
    return argc == 0 ? -1 : ds_console_exec(argc, argv);
}

void ds_console_help(const char *name)
{
    int i;

    for (i = 0; i < g_ncmd; i++) {
        if (name != NULL && strcmp(g_cmd[i].command, name) != 0)
            continue;
        printf("%-20s %s\n", g_cmd[i].command, g_cmd[i].help != NULL ? g_cmd[i].help : "");
        if (name != NULL && g_cmd[i].argtable != NULL)
            arg_print_glossary(stdout, (void **)g_cmd[i].argtable, NULL);
    }
}
