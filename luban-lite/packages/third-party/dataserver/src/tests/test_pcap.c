/* Host test of the packet capture (pcap_capture.c, pcap_ringbuf.c): a client on the capture port gets a pcap stream.
 * Modes: off, only what the ACL marks, everything. A real TCP client on the loopback, frames built by hand. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "ds_compat.h"
#include "lwip/init.h"
#include "lwip/pbuf.h"
#include "pcap_capture.h"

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

static int connect_client(void)
{
    struct sockaddr_in a;
    int s = socket(AF_INET, SOCK_STREAM, 0), i;

    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(19000);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (i = 0; i < 40; i++) {
        if (connect(s, (struct sockaddr *)&a, sizeof(a)) == 0)
            return s;
        usleep(50000);
    }
    close(s);
    return -1;
}

/* exactly n bytes within the time, or the number that came */
static int read_n(int s, uint8_t *b, int n, int ms)
{
    int got = 0;

    while (got < n) {
        struct pollfd p = {s, POLLIN, 0};
        int r;

        if (poll(&p, 1, ms) <= 0)
            break;
        r = (int)recv(s, b + got, (size_t)(n - got), 0);
        if (r <= 0)
            break;
        got += r;
    }
    return got;
}

static int wait_for(bool (*f)(void), bool want, int ms)
{
    int waited = 0;

    while (waited < ms && f() != want) {
        usleep(20000);
        waited += 20;
    }
    return f() == want;
}

static struct pbuf *frame(int len, uint8_t fill)
{
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_RAM);

    memset(p->payload, fill, (size_t)len);
    return p;
}

static uint32_t le32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

int main(void)
{
    uint8_t hdr[24], rec[16], data[300];
    int s;
    struct pbuf *p;
    size_t used, total;

    setvbuf(stdout, NULL, _IONBF, 0);
    lwip_init();
    nvs_flash_erase();
    pcap_init();
    CHECK(pcap_get_mode() == PCAP_MODE_OFF && !pcap_capture_enabled(), "off after the start");
    CHECK(!pcap_should_capture(true, true) && !pcap_should_capture(false, true), "off: nothing is captured, not even what the ACL marks");
    CHECK(strcmp(pcap_mode_to_string(PCAP_MODE_ACL_MONITOR), "acl-monitor") == 0, "the names of the modes");

    pcap_set_mode(PCAP_MODE_PROMISCUOUS);
    CHECK(pcap_get_mode() == PCAP_MODE_PROMISCUOUS && pcap_capture_enabled(), "everything");
    CHECK(!pcap_should_capture(false, true), "no client is connected yet: nothing is kept");
    s = connect_client();
    CHECK(s >= 0, "a client connects to port 19000");
    CHECK(wait_for(pcap_client_connected, true, 2000), "the server knows it");

    CHECK(read_n(s, hdr, 24, 2000) == 24, "the global header comes");
    CHECK(le32(hdr) == 0xa1b2c3d4u, "magic number 0xa1b2c3d4 (0x%x)", le32(hdr));
    CHECK(hdr[4] == 2 && hdr[6] == 4, "version 2.4");
    CHECK(le32(hdr + 16) > 0 && le32(hdr + 16) <= 65535, "snap length %u", le32(hdr + 16));
    CHECK(le32(hdr + 20) == 1, "link type 1: Ethernet (%u)", le32(hdr + 20));

    CHECK(pcap_should_capture(false, true), "everything is captured now");
    CHECK(pcap_get_snaplen() == 96, "the snap length is 96 at the start (%u)", pcap_get_snaplen());
    p = frame(80, 0xab);
    pcap_capture_packet(p);
    pbuf_free(p);
    CHECK(read_n(s, rec, 16, 2000) == 16, "a record header comes");
    CHECK(le32(rec + 8) == 80 && le32(rec + 12) == 80, "80 bytes, whole (%u of %u)", le32(rec + 8), le32(rec + 12));
    CHECK(read_n(s, data, 80, 2000) == 80 && data[0] == 0xab && data[79] == 0xab, "with the frame in it");
    CHECK(pcap_get_captured_count() == 1, "one packet counted");

    CHECK(pcap_get_snaplen() > 0 && pcap_set_snaplen(64) && pcap_get_snaplen() == 64, "the snap length is set to 64");
    p = frame(200, 0xcd);
    pcap_capture_packet(p);
    pbuf_free(p);
    CHECK(read_n(s, rec, 16, 2000) == 16 && le32(rec + 8) == 64 && le32(rec + 12) == 200, "a longer frame is cut: 64 of 200 (%u of %u)", le32(rec + 8), le32(rec + 12));
    CHECK(read_n(s, data, 64, 2000) == 64 && data[63] == 0xcd, "the cut part is there");
    CHECK(!pcap_set_snaplen(0), "a snap length of 0 is refused");

    /* only what the ACL marks */
    pcap_set_mode(PCAP_MODE_ACL_MONITOR);
    CHECK(pcap_get_mode() == PCAP_MODE_ACL_MONITOR, "the mode of the ACL");
    CHECK(!pcap_should_capture(false, true) && pcap_should_capture(true, true), "only the packets that carry the mark");
    pcap_get_buffer_usage(&used, &total);
    CHECK(total > 0 && used <= total, "buffer usage %zu of %zu", used, total);

    /* the client goes */
    close(s);
    CHECK(wait_for(pcap_client_connected, false, 3000), "the server notices that the client is gone");
    CHECK(!pcap_should_capture(true, true), "and keeps nothing for nobody");
    pcap_set_mode(PCAP_MODE_OFF);
    CHECK(!pcap_capture_enabled(), "off again");

    printf("test_pcap: %d checks, FAILED: %d\n", g_checks, g_fail);
    return g_fail != 0;
}
