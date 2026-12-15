/* ds_console.h: the console of esp32_nat_router on RT-Thread. Its commands register themselves with
 * esp_console_cmd_register(), as in ESP-IDF; here they land in a table, and one msh command, "router", runs
 * them: "router syslog status", "router acl list". (msh of this SDK has no way to add a command while the program
 * runs, and names like "ap", "scan" or "show" belong to the commands that are there.) Not from the repository. */
#ifndef DS_CONSOLE_H
#define DS_CONSOLE_H

#include "ds_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*esp_console_cmd_func_t)(int argc, char **argv);

typedef struct {
    const char *command;
    const char *help;
    const char *hint;
    esp_console_cmd_func_t func;
    void *argtable;
} esp_console_cmd_t;

esp_err_t esp_console_cmd_register(const esp_console_cmd_t *cmd);

/* ESP_ERROR_CHECK as in ESP-IDF: a call that failed is written down and stops the program */
#define ESP_ERROR_CHECK(x)                                                                          \
    do {                                                                                            \
        esp_err_t ds_rc_ = (x);                                                                     \
        if (ds_rc_ != ESP_OK) {                                                                     \
            ESP_LOGE("ESP_ERROR_CHECK", "%s failed: %s (%s:%d)", #x, esp_err_to_name(ds_rc_), __FILE__, __LINE__); \
            abort();                                                                                \
        }                                                                                           \
    } while (0)

/* argv[0] is the name of the command: returns what the command returns, or -1 when there is no such command */
int ds_console_exec(int argc, char **argv);
/* one line of text; words may be in "double" or 'single' quotes. -1: no such command, -2: the line cannot be read */
int ds_console_run(const char *line);
int ds_console_count(void);
const esp_console_cmd_t *ds_console_get(int index);
/* the list of commands with their help line, or the help of one command */
void ds_console_help(const char *name);

#ifdef __cplusplus
}
#endif

#endif
