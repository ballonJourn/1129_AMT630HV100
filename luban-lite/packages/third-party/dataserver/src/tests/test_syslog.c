/* Host test of the syslog client (syslog_client.c, MIT) on the layer of ds_compat.c: the log lines of ESP_LOGx go
 * through the hook esp_log_set_vprintf, the queue and the sender task to a UDP socket, here a listener on the loopback. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ds_compat.h"
#include "syslog_client.h"
#include "wifi_config.h"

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

static int g_sock;

/* one datagram, or -1 after the time */
static int recv_one(char *buf, size_t cap, int ms)
{
    struct pollfd p = {g_sock, POLLIN, 0};
    int n;

    if (poll(&p, 1, ms) <= 0)
        return -1;
    n = (int)recv(g_sock, buf, cap - 1, 0);
    if (n >= 0)
        buf[n] = '\0';
    return n;
}

/* the datagram that holds this text, within the time (other lines of the program may come first) */
static int find_line(const char *needle, char *buf, size_t cap, int ms)
{
    int waited = 0;

    while (waited < ms) {
        if (recv_one(buf, cap, 100) > 0 && strstr(buf, needle) != NULL)
            return 1;
        waited += 100;
    }
    return 0;
}

static int priority(const char *pkt)
{
    int v = -1;

    if (pkt[0] == '<')
        sscanf(pkt + 1, "%d", &v);
    return v;
}

int main(void)
{
    struct sockaddr_in a;
    socklen_t al = sizeof(a);
    char buf[600];
    bool en = true;
    char srv[64] = "";
    uint16_t port = 0;
    int pri;

    setvbuf(stdout, NULL, _IONBF, 0);
    g_sock = socket(AF_INET, SOCK_DGRAM, 0);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(g_sock, (struct sockaddr *)&a, sizeof(a));
    getsockname(g_sock, (struct sockaddr *)&a, &al);

    nvs_flash_erase();
    CHECK(syslog_init() == ESP_OK, "init installs the hook");
    CHECK(!syslog_is_enabled(), "it is off at the start");
    ESP_LOGI("t", "before the server is set");
    CHECK(recv_one(buf, sizeof(buf), 300) < 0, "nothing is sent while it is off");

    ap_connect = true; /* the hotspot is up */
    CHECK(syslog_enable("", 514) == ESP_ERR_INVALID_ARG, "an empty server name is refused");
    CHECK(syslog_enable("127.0.0.1", ntohs(a.sin_port)) == ESP_OK && syslog_is_enabled(), "enabled for the listener");
    syslog_get_config(&en, srv, sizeof(srv), &port);
    CHECK(en && strcmp(srv, "127.0.0.1") == 0 && port == ntohs(a.sin_port), "the settings are what was given (%s:%u)", srv, port);

    ESP_LOGI("gateway", "hello from the hotspot");
    CHECK(find_line("hello from the hotspot", buf, sizeof(buf), 3000), "an information line arrives");
    pri = priority(buf);
    CHECK(pri >= 0 && pri % 8 == 6, "severity of I is informational: priority %d", pri);
    CHECK(strstr(buf, "gateway") != NULL, "the tag is in it: %s", buf);
    CHECK(strchr(buf, 27) == NULL, "no colour codes");
    CHECK(buf[strlen(buf) - 1] == 10 && strchr(buf, 10) == buf + strlen(buf) - 1, "one line end, at the end of the datagram");
    CHECK(strstr(buf, " d211-adas I (") != NULL, "the host name stands in the header, then the line as ESP-IDF wrote it: %s", buf);

    ESP_LOGE("gateway", "something failed");
    CHECK(find_line("something failed", buf, sizeof(buf), 3000), "an error line arrives");
    pri = priority(buf);
    CHECK(pri >= 0 && pri % 8 == 3, "severity of E is error: priority %d", pri);
    ESP_LOGW("gateway", "careful");
    CHECK(find_line("careful", buf, sizeof(buf), 3000), "a warning line arrives");
    pri = priority(buf);
    CHECK(pri >= 0 && pri % 8 == 4, "severity of W is warning: priority %d", pri);

    ESP_LOGD("gateway", "debug is not written at all");
    CHECK(!find_line("debug is not written", buf, sizeof(buf), 400), "debug lines are not sent");

    ap_connect = false; /* the hotspot went down */
    ESP_LOGI("gateway", "while the hotspot is down");
    CHECK(!find_line("while the hotspot is down", buf, sizeof(buf), 500), "nothing is sent while there is no hotspot");
    ap_connect = true;

    CHECK(syslog_disable() == ESP_OK && !syslog_is_enabled(), "disabled");
    ESP_LOGI("gateway", "after the off switch");
    CHECK(!find_line("after the off switch", buf, sizeof(buf), 500), "nothing is sent after it");

    printf("test_syslog: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
