/* Host test of the console of esp32_nat_router (cmd_router.c) on its stand-ins: the commands are run by name, as
 * "router <command> ..." runs them on the board, and what they do is looked at in the modules behind them: the
 * firewall rules, syslog, the packet capture, the fixed DHCP addresses, the port maps, the counters. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "acl.h"
#include "client_stats.h"
#include "cmd_router.h"
#include "cmd_system.h"
#include "router_config.h"
#include "dhcp_reservations.h"
#include "ds_console.h"
#include "lwip/init.h"
#include "lwip/pbuf.h"
#include "pcap_capture.h"
#include "portmap.h"
#include "syslog_client.h"
#include "wifi_config.h"

static int g_fail, g_checks;

unsigned sys_now(void)
{
    return (unsigned)(esp_timer_get_time() / 1000);
}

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

static char g_out[6000];
static char g_log[2000];
static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER; /* tasks of the modules write the log while the test clears it */

static int log_hook(const char *fmt, va_list ap)
{
    char line[300];
    int n = vsnprintf(line, sizeof(line), fmt, ap);

    pthread_mutex_lock(&g_log_mu);
    if (strlen(g_log) + strlen(line) < sizeof(g_log))
        strcat(g_log, line);
    pthread_mutex_unlock(&g_log_mu);
    return n;
}

/* runs one line; what the command writes to stdout and stderr is in g_out, what it logs in g_log */
static int run(const char *line)
{
    int saved_out = dup(1), saved_err = dup(2), rc;
    FILE *tmp = tmpfile();
    size_t n;

    fflush(stdout);
    fflush(stderr);
    dup2(fileno(tmp), 1);
    dup2(fileno(tmp), 2);
    pthread_mutex_lock(&g_log_mu);
    g_log[0] = '\0';
    pthread_mutex_unlock(&g_log_mu);
    rc = ds_console_run(line);
    fflush(stdout);
    fflush(stderr);
    dup2(saved_out, 1);
    dup2(saved_err, 2);
    close(saved_out);
    close(saved_err);
    rewind(tmp);
    n = fread(g_out, 1, sizeof(g_out) - 1, tmp);
    g_out[n] = '\0';
    fclose(tmp);
    return rc;
}

static uint32_t ip_of(const char *s)
{
    struct in_addr a;

    inet_pton(AF_INET, s, &a);
    return a.s_addr;
}

static uint8_t verdict(uint8_t list, const char *src, const char *dst, int proto, int sport, int dport)
{
    uint8_t f[14 + 20 + 20];
    struct pbuf *p;
    uint32_t s = ip_of(src), d = ip_of(dst);
    uint8_t r;

    memset(f, 0, sizeof(f));
    f[12] = 0x08;
    f[14] = 0x45;
    f[14 + 9] = (uint8_t)proto;
    memcpy(f + 14 + 12, &s, 4);
    memcpy(f + 14 + 16, &d, 4);
    f[34] = (uint8_t)(sport >> 8);
    f[35] = (uint8_t)sport;
    f[36] = (uint8_t)(dport >> 8);
    f[37] = (uint8_t)dport;
    p = pbuf_alloc(PBUF_RAW, sizeof(f), PBUF_RAM);
    memcpy(p->payload, f, sizeof(f));
    r = acl_check_packet(list, p);
    pbuf_free(p);
    return r;
}

static void test_acl(void)
{
    acl_entry_t *r;

    acl_init();
    CHECK(run("acl to_ap TCP 192.168.169.0/24 192.168.1.2/32 80 deny") == 0 && strstr(g_out, "Rule added to to_ap") != NULL, "a rule is added: %s", g_out);
    CHECK(acl_get_count(ACL_TO_AP) == 1, "it is in the list of the firewall");
    r = acl_get_rules(ACL_TO_AP);
    CHECK(r[0].proto == ACL_PROTO_TCP && r[0].src == ip_of("192.168.169.0") && r[0].s_mask == ip_of("255.255.255.0") &&
              r[0].dest == ip_of("192.168.1.2") && r[0].d_mask == ip_of("255.255.255.255") && r[0].s_port == 0 && r[0].d_port == 80 &&
              r[0].allow == ACL_DENY,
          "the rule is what was typed: the destination is an address, not a source port (sport %u, dport %u)", r[0].s_port, r[0].d_port);
    CHECK(verdict(ACL_TO_AP, "192.168.169.2", "192.168.1.2", ACL_PROTO_TCP, 4000, 80) == ACL_DENY, "and it refuses that packet");
    CHECK(verdict(ACL_TO_AP, "192.168.169.2", "192.168.1.2", ACL_PROTO_TCP, 4000, 81) == ACL_NO_MATCH, "and no other");

    CHECK(run("acl from_esp TCP any 22 192.168.4.0/24 * deny") == 0, "a rule with a source port, from the help text");
    r = acl_get_rules(ACL_FROM_ESP);
    CHECK(r[0].s_port == 22 && r[0].d_port == 0 && r[0].dest == ip_of("192.168.4.0") && r[0].src == 0, "source port 22, any destination port (%u, %u)", r[0].s_port, r[0].d_port);
    CHECK(run("acl from_ap UDP any any any 53 allow") == 0, "a rule with the port of the destination only");
    r = acl_get_rules(ACL_FROM_AP);
    CHECK(r[0].proto == ACL_PROTO_UDP && r[0].s_port == 0 && r[0].d_port == 53 && r[0].allow == ACL_ALLOW, "UDP, dport 53, allow");
    CHECK(run("acl to_ap IP any any deny_monitor") == 0 && acl_get_rules(ACL_TO_AP)[1].allow == (ACL_DENY | ACL_MONITOR), "a rule that is also captured");
    CHECK(run("acl to_ap TCP 10.0.0.0/8 5 172.16.0.0/12 6 allow") == 0 && acl_get_rules(ACL_TO_AP)[2].s_port == 5 && acl_get_rules(ACL_TO_AP)[2].d_port == 6, "both ports");

    CHECK(run("show acl") == 0 && strstr(g_out, "192.168.169.0/24") != NULL && strstr(g_out, "192.168.1.2") != NULL && strstr(g_out, " 80 ") != NULL, "show acl lists it");

    /* what is wrong is refused and nothing is added */
    {
        int n = acl_get_count(ACL_TO_AP);

        CHECK(run("acl nolist clear") != 0 && strstr(g_out, "Invalid ACL list") != NULL, "a list that does not exist");
        CHECK(run("acl to_ap TCP 300.1.1.1 any deny") != 0 && strstr(g_out, "Invalid source") != NULL, "a source that is no address");
        CHECK(run("acl to_ap TCP any 192.168.1.2/33 deny") != 0, "a mask that is too long");
        CHECK(run("acl to_ap TCP any 1.2.3.4.5 deny") != 0, "an address with five parts");
        CHECK(run("acl to_ap TCP any any maybe") != 0, "an action that does not exist");
        CHECK(run("acl to_ap del 99") != 0 && strstr(g_out, "Invalid rule index") != NULL, "an index that cannot be");
        CHECK(acl_get_count(ACL_TO_AP) == n, "none of these added a rule");
    }

    /* the rules are kept: lose them in memory, load them from the store */
    acl_clear(ACL_TO_AP);
    CHECK(acl_get_count(ACL_TO_AP) == 0, "emptied in memory");
    CHECK(load_acl_rules() == ESP_OK && acl_get_count(ACL_TO_AP) == 3 && acl_get_count(ACL_FROM_ESP) == 1 && acl_get_count(ACL_FROM_AP) == 1, "loaded from the store: %d, %d, %d rules", acl_get_count(ACL_TO_AP), acl_get_count(ACL_FROM_ESP), acl_get_count(ACL_FROM_AP));
    CHECK(run("acl to_ap del 0") == 0 && acl_get_count(ACL_TO_AP) == 2, "a rule is deleted by its index");
    CHECK(run("acl to_ap clear") == 0 && acl_get_count(ACL_TO_AP) == 0, "a list is cleared");
}

static void test_syslog(void)
{
    bool en;
    char srv[64];
    uint16_t port;

    CHECK(run("syslog enable 127.0.0.1 5514") == 0 && syslog_is_enabled(), "syslog is enabled");
    syslog_get_config(&en, srv, sizeof(srv), &port);
    CHECK(en && strcmp(srv, "127.0.0.1") == 0 && port == 5514, "with the server and the port that were typed (%s:%u)", srv, port);
    CHECK(run("syslog status") == 0 && strstr(g_out, "127.0.0.1") != NULL && strstr(g_out, "5514") != NULL && strstr(g_out, "yes") != NULL, "status says so");
    CHECK(run("syslog enable 127.0.0.1 70000") != 0 && strstr(g_out, "Invalid port") != NULL, "a port that is too high is refused");
    syslog_get_config(&en, srv, sizeof(srv), &port);
    CHECK(port == 5514, "and the old port stays (%u)", port);
    CHECK(run("syslog disable") == 0 && !syslog_is_enabled(), "disabled");
    CHECK(run("syslog dance") != 0 || strstr(g_out, "Invalid") != NULL || strstr(g_out, "Usage") != NULL, "an action that does not exist");
}

static void test_pcap(void)
{
    CHECK(run("pcap mode acl") == 0 && pcap_get_mode() == PCAP_MODE_ACL_MONITOR, "mode acl");
    CHECK(run("pcap mode promisc") == 0 && pcap_get_mode() == PCAP_MODE_PROMISCUOUS, "mode promisc");
    CHECK(run("pcap mode bogus") != 0 && strstr(g_out, "Invalid mode") != NULL && pcap_get_mode() == PCAP_MODE_PROMISCUOUS, "a mode that does not exist leaves the mode as it was");
    CHECK(run("pcap mode off") == 0 && pcap_get_mode() == PCAP_MODE_OFF, "mode off");
    CHECK(run("pcap snaplen 128") == 0 && pcap_get_snaplen() == 128, "snap length 128");
    CHECK(run("pcap snaplen 7") != 0 && pcap_get_snaplen() == 128 && strstr(g_out, "between 64 and 1600") != NULL, "a snap length that is too short is refused");
    CHECK(run("pcap status") == 0 && strstr(g_out, "Snaplen:  128") != NULL && strstr(g_out, "Mode:     off") != NULL, "status shows both");
    CHECK(run("pcap") != 0 && strstr(g_out, "missing option") != NULL, "no action: the fault is said, with the name of the command");
}

static void test_dhcp_and_portmap(void)
{
    const uint8_t mac[6] = {2, 0, 0, 0, 0, 9};

    CHECK(run("dhcp_reserve add 02:00:00:00:00:09 192.168.169.50") == 0 && lookup_dhcp_reservation(mac) == ip_of("192.168.169.50"), "an address is reserved for a MAC: %s", g_out);
    CHECK(run("show mappings") == 0 && strstr(g_out, "192.168.169.50") != NULL, "show mappings lists it");
    CHECK(run("dhcp_reserve add 02:00:00:00:00:0a 10.9.9.9") != 0 && strstr(g_out, "same network as AP") != NULL, "an address outside the hotspot network is refused");
    CHECK(lookup_dhcp_reservation((const uint8_t[6]){2, 0, 0, 0, 0, 0xa}) == 0, "and nothing is stored");
    CHECK(run("dhcp_reserve del 02:00:00:00:00:09") == 0 && lookup_dhcp_reservation(mac) == 0, "deleted");
    CHECK(run("dhcp_reserve add 02:00:00") != 0, "half a MAC is no MAC");

    CHECK(run("portmap add TCP 8080 192.168.169.5 80") == 0, "a port map is accepted: %s", g_out);
    {
        int i, found = 0;

        for (i = 0; i < IP_PORTMAP_MAX; i++) {
            if (portmap_tab[i].valid && portmap_tab[i].mport == 8080 && portmap_tab[i].dport == 80 && portmap_tab[i].daddr == ip_of("192.168.169.5"))
                found = 1;
        }
        CHECK(found, "and kept in the table");
    }
    CHECK(strstr(g_out, "nothing is forwarded") != NULL, "and the command says that nothing forwards it: [%s]", g_out);
    CHECK(run("portmap add TCP 8080 192.168.169.6 81") != 0 && strstr(g_out, "already mapped") != NULL, "the same external port twice is refused");
    CHECK(run("portmap del TCP 8080 192.168.169.5 80") == 0, "removed");
    {
        int i, left = 0;

        for (i = 0; i < IP_PORTMAP_MAX; i++)
            left += portmap_tab[i].valid && portmap_tab[i].mport == 8080;
        CHECK(left == 0, "and gone from the table");
    }
    CHECK(run("portmap add TCP 8080 10.9.9.9 80") != 0, "an internal address outside the network is refused");
}

static void test_misc(void)
{
    client_stats_enabled = false;
    CHECK(run("client_stats enable") == 0 && client_stats_enabled, "client stats on");
    CHECK(run("client_stats disable") == 0 && !client_stats_enabled, "and off");
    CHECK(run("scan") != 0 && strstr(g_out, "ESP_ERR_NOT_SUPPORTED") != NULL, "a scan for networks says that it cannot");
    CHECK(run("show ota") == 0 && strstr(g_out, "d211-adas gateway") != NULL && strstr(g_out, "unknown") != NULL, "show ota gives what there is: the program, no partitions");
    CHECK(run("show status") == 0 && strstr(g_out, "Router Status") != NULL, "show status");
    CHECK(run("show nothing") != 0 && strstr(g_out, "Invalid parameter") != NULL, "show with a word that is none");
    CHECK(run("set_hostname gw1") == 0 && hostname != NULL && strcmp(hostname, "gw1") == 0, "set_hostname frees the old name and keeps the new one");
    CHECK(run("set_hostname gw2") == 0 && strcmp(hostname, "gw2") == 0, "twice");
    CHECK(ds_console_count() >= 30, "the commands are registered (%d)", ds_console_count());
}

static char g_last[300];

static int last_hook(const char *fmt, va_list ap)
{
    int n;

    pthread_mutex_lock(&g_log_mu);
    n = vsnprintf(g_last, sizeof(g_last), fmt, ap);
    pthread_mutex_unlock(&g_log_mu);
    return n;
}

static void test_system(void)
{
    nvs_handle_t h;
    uint8_t saved = 99;
    int st;
    pid_t pid;

    CHECK(run("version") == 0 && strstr(g_out, "ArtInChip D211") != NULL && strstr(g_out, "RT-Thread") != NULL && strstr(g_out, "cores:1") != NULL && strstr(g_out, "802.11bgn") != NULL, "version tells the chip and the system: %s", g_out);
    CHECK(run("heap") == 0 && strstr(g_out, "Current heap size") != NULL && strstr(g_out, "minimal") != NULL, "heap");

    /* the log level is a real filter */
    esp_log_level_set("*", ESP_LOG_INFO);
    esp_log_set_vprintf(last_hook);
    g_last[0] = '\0';
    ESP_LOGD("gateway", "debug-line");
    CHECK(g_last[0] == '\0', "at INFO a debug line is not written");
    CHECK(run("log_level debug") == 0 && esp_log_level_get("*") == ESP_LOG_DEBUG, "log_level debug sets the level for all tags: %s", g_out);
    esp_log_set_vprintf(last_hook);
    ESP_LOGD("gateway", "debug-line");
    CHECK(strstr(g_last, "D (") == g_last && strstr(g_last, "gateway: debug-line") != NULL, "and now it is written: [%s]", g_last);
    CHECK(nvs_open(PARAM_NAMESPACE, NVS_READONLY, &h) == ESP_OK && nvs_get_u8(h, "log_level", &saved) == ESP_OK && saved == ESP_LOG_DEBUG, "and saved (%u)", saved);
    nvs_close(h);
    CHECK(run("log_level -t gateway error") == 0 && esp_log_level_get("gateway") == ESP_LOG_ERROR && esp_log_level_get("other") == ESP_LOG_DEBUG, "a level for one tag leaves the others");
    esp_log_set_vprintf(last_hook);
    g_last[0] = '\0';
    ESP_LOGW("gateway", "warning-line");
    CHECK(g_last[0] == '\0', "that tag no longer writes warnings");
    ESP_LOGE("gateway", "error-line");
    CHECK(strstr(g_last, "error-line") != NULL, "but errors");
    ESP_LOGW("other", "warning-line");
    CHECK(strstr(g_last, "other: warning-line") != NULL, "another tag still writes warnings");
    CHECK(run("log_level bogus") != 0 && strstr(g_out, "Invalid log level") != NULL && esp_log_level_get("*") == ESP_LOG_DEBUG, "a level that does not exist changes nothing");
    run("log_level info");
    CHECK(esp_log_level_get("*") == ESP_LOG_INFO && esp_log_level_get("gateway") == ESP_LOG_INFO, "setting all tags drops the level of single tags");
    esp_log_set_vprintf(log_hook);

    /* restart and factory_reset end the process on the host: in a child of their own */
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        ds_console_run("restart");
        _exit(99); /* it came back: wrong */
    }
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "restart does not come back (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);

    {
        nvs_handle_t w;

        size_t len = 0;

        CHECK(nvs_open(PARAM_NAMESPACE, NVS_READWRITE, &w) == ESP_OK && nvs_set_u8(w, "marker", 7) == ESP_OK && nvs_commit(w) == ESP_OK, "a setting is made");
        CHECK(nvs_get_blob(w, "acl_0", NULL, &len) == ESP_OK && len > 0, "the rules of the firewall are in the store before the reset (%zu bytes)", len);
        CHECK(nvs_get_blob(w, "dhcp_res", NULL, &len) == ESP_OK && len > 0, "so are the fixed DHCP addresses");
        CHECK(nvs_get_u8(w, "log_level", &saved) == ESP_OK, "and the log level");
        nvs_close(w);
    }
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        ds_console_run("factory_reset");
        _exit(99);
    }
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "factory_reset does not come back (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        execl("/proc/self/exe", "test_router", "--after-reset", (char *)NULL);
        _exit(98);
    }
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "a new process finds the settings gone (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
}

/* what a boot does with the settings of an earlier run: --seed sets them through the console, --boot starts as app_main did */
static int seed_mode(void)
{
    lwip_init();
    nvs_flash_erase();
    register_router();
    register_system();
    my_ap_ip = ip_of("192.168.169.1");
    return run("acl to_ap TCP 192.168.169.0/24 192.168.1.2/32 80 deny") != 0 || run("dhcp_reserve add 02:00:00:00:00:21 192.168.169.77") != 0 ||
           run("set_hostname boot-gw") != 0 || run("client_stats enable") != 0 || run("log_level error") != 0 ||
           run("portmap add TCP 8081 192.168.169.9 80") != 0 || run("pcap snaplen 200") != 0 || run("set_ap_known_only true") != 0 ||
           run("set_led_gpio 7") != 0 || run("set_led_lowactive true") != 0;
}

static int boot_mode(void)
{
    const uint8_t mac[6] = {2, 0, 0, 0, 0, 0x21};
    int bad = 0, i, port_found = 0;

    lwip_init();
    ds_router_boot();
    ds_router_boot(); /* a second call does nothing */
    bad += acl_get_count(ACL_TO_AP) != 1 || acl_get_rules(ACL_TO_AP)[0].d_port != 80;
    bad += lookup_dhcp_reservation(mac) != ip_of("192.168.169.77");
    bad += hostname == NULL || strcmp(hostname, "boot-gw") != 0;
    bad += !client_stats_enabled;
    bad += esp_log_level_get("*") != ESP_LOG_ERROR;
    for (i = 0; i < IP_PORTMAP_MAX; i++)
        port_found += portmap_tab[i].valid && portmap_tab[i].mport == 8081 && portmap_tab[i].dport == 80;
    bad += port_found != 1;
    bad += pcap_get_mode() != PCAP_MODE_OFF;
    bad += ap_known_only != 1 || led_gpio != 7 || led_lowactive != 1;
    bad += syslog_is_enabled();
    if (bad)
        fprintf(stderr, "boot_mode: %d settings are not back\n", bad);
    return bad != 0;
}

static int spawn(const char *mode)
{
    int st;
    pid_t pid;

    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        execl("/proc/self/exe", "test_router", mode, (char *)NULL);
        _exit(98);
    }
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_boot(void)
{
    CHECK(spawn("--seed") == 0, "the settings are made through the console in one process");
    CHECK(spawn("--boot") == 0, "a new process that boots finds them: firewall rule, fixed DHCP address, host name, client counters, log level, port map");
    CHECK(spawn("--boot") == 0, "and again");
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--seed") == 0)
        return seed_mode();
    if (argc > 1 && strcmp(argv[1], "--boot") == 0)
        return boot_mode();
    if (argc > 1 && strcmp(argv[1], "--after-reset") == 0) {
        nvs_handle_t h;
        uint8_t v;
        size_t n = 0;

        nvs_flash_init();
        /* the name space is empty: neither the marker nor the rules of the firewall are there */
        if (nvs_open(PARAM_NAMESPACE, NVS_READONLY, &h) != ESP_OK)
            return 0;
        if (nvs_get_u8(h, "marker", &v) == ESP_OK || nvs_get_blob(h, "acl_0", NULL, &n) == ESP_OK ||
            nvs_get_blob(h, "dhcp_res", NULL, &n) == ESP_OK || nvs_get_u8(h, "log_level", &v) == ESP_OK)
            return 1;
        return 0;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    lwip_init();
    nvs_flash_erase();
    register_router();
    register_system();
    my_ap_ip = ip_of("192.168.169.1"); /* what ds_router_ap_up sets when the hotspot has its address */
    esp_log_set_vprintf(log_hook);
    test_acl();
    test_syslog();
    test_pcap();
    test_dhcp_and_portmap();
    test_misc();
    test_system();
    test_boot();
    printf("test_router: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
