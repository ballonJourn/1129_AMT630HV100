#include <stddef.h>
#include "key_inject.h"
#include "key_common.h"

typedef struct {
    const char *name;
    uint8_t     event;
} key_inject_item_t;

static const key_inject_item_t g_items[] = {
    { "up",    UP_KEY_SHORT_PR    },
    { "down",  MODE_KEY_SHORT_PR  },
    { "mode",  MODE_KEY_SHORT_PR  },
    { "set",   SET_KEY_SHORT_PR   },
    { "enter", SET_KEY_SHORT_PR   },
    { "ok",    SET_KEY_SHORT_PR   },
    { "back",  BACK_KEY_SHORT_PR  },
    { "home",  HOME_KEY_SHORT_PR  },
    { "setl",  SET_KEY_LONG_PR    },
    { "backl", BACK_KEY_LONG_PR   },
};

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int name_eq(const char *a, const char *b)
{
    while (*a && *b) {
        if (lower(*a) != lower(*b))
            return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

int key_inject_parse(const char *name, uint8_t *event)
{
    size_t i;

    if (!name || !event)
        return -1;
    for (i = 0; i < sizeof(g_items) / sizeof(g_items[0]); i++) {
        if (name_eq(name, g_items[i].name)) {
            *event = g_items[i].event;
            return 0;
        }
    }
    return -1;
}

const char *key_inject_usage(void)
{
    return "usage: hmi_key <up|down|set|back|home|setl|backl> [count 1-20]";
}
