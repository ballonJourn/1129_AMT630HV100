CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu99 -Wall -Wextra -Werror -pthread -I..
UPSTREAM := ../../Project2
CIVET_CFLAGS = $(filter-out -Werror,$(CFLAGS)) -w -I../../include

all: dataserver_c remoteClient

dataserver_c: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../d211adasweb.c
	$(CC) $(CIVET_CFLAGS) -c -o civet.o ../d211adasweb.c
	$(CC) $(CFLAGS) -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet.o -ldl -lm

MISALIGN_FLAGS = -fsanitize=undefined -fno-sanitize-recover=alignment -fno-omit-frame-pointer

dataserver_c_misalign: ../dataserver.c ../dataserver.h ../dsstat.c ../dsstat.h ../netmon.h main_host.c ../d211adasweb.c
	$(CC) $(CIVET_CFLAGS) $(MISALIGN_FLAGS) -c -o civet_mis.o ../d211adasweb.c
	$(CC) $(CFLAGS) $(MISALIGN_FLAGS) -DHEAP4 -DDATASERVER_HTTP -I../../include -o $@ ../dataserver.c ../dsstat.c main_host.c civet_mis.o -ldl -lm -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc

test_format: ../dataserver.c ../dsstat.c ../dsstat.h ../netmon.h test_format.c
	$(CC) $(CFLAGS) -o $@ ../dataserver.c ../dsstat.c test_format.c

remoteClient:
	$(MAKE) -C $(UPSTREAM) client
	cp $(UPSTREAM)/remoteClient $@

# a sanitizer makes every stack frame several times larger, so the worker threads of these builds get
# 256 KB instead of 64 KB; the margin of the real 64 KB is checked on its own with gcc -fstack-usage
asan: CIVET_CFLAGS += -DUSE_STACK_SIZE=262144
asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: clean-server dataserver_c

tsan: CIVET_CFLAGS += -DUSE_STACK_SIZE=262144
tsan: CFLAGS += -fsanitize=thread
tsan: clean-server dataserver_c


# ---- host tests of the modules taken over from esp32_nat_router, on the lwIP core of the SDK (no OS) ----
LWIP_SRC := ../../../../../kernel/rt-thread/components/net/lwip/lwip-2.1.2/src
LWIP_FILES := $(addprefix $(LWIP_SRC)/core/,init.c def.c inet_chksum.c ip.c mem.c memp.c netif.c pbuf.c raw.c stats.c sys.c timeouts.c udp.c) \
              $(addprefix $(LWIP_SRC)/core/ipv4/,etharp.c icmp.c ip4.c ip4_addr.c ip4_frag.c) $(LWIP_SRC)/netif/ethernet.c
LWIP_INC := -I../tests/lwip_host -I$(LWIP_SRC)/include -I..

test_dhcps: ../tests/test_dhcps.c ../dhcpserver.c ../ds_dhcp.c ../ds_compat.c ../dhcp_manager.c ../ds_router_state.c ../syslog_client.c $(LWIP_FILES) ../dhcpserver.h ../ds_dhcp.h ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -w -pthread $(LWIP_INC) -o $@ ../tests/test_dhcps.c ../dhcpserver.c ../ds_dhcp.c ../ds_compat.c ../dhcp_manager.c ../ds_router_state.c ../syslog_client.c $(LWIP_FILES)


NETKIT_SRC := ../ds_compat.c ../ds_router_state.c ../acl.c ../acl_nvs.c ../pcap_ringbuf.c ../pcap_capture.c ../syslog_client.c ../netif_hooks.c ../dhcp_manager.c ../dhcpserver.c ../ds_dhcp.c
test_netkit: ../tests/test_netkit.c $(NETKIT_SRC) $(LWIP_FILES) ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -w -pthread $(LWIP_INC) -o $@ ../tests/test_netkit.c $(NETKIT_SRC) $(LWIP_FILES)

test_syslog: ../tests/test_syslog.c ../syslog_client.c ../ds_compat.c ../ds_router_state.c ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -w -pthread $(LWIP_INC) -o $@ ../tests/test_syslog.c ../syslog_client.c ../ds_compat.c ../ds_router_state.c

test_pcap: ../tests/test_pcap.c ../pcap_capture.c ../pcap_ringbuf.c ../ds_compat.c ../ds_router_state.c $(LWIP_FILES) ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -w -pthread $(LWIP_INC) -o $@ ../tests/test_pcap.c ../pcap_capture.c ../pcap_ringbuf.c ../ds_compat.c ../ds_router_state.c ../acl.c ../acl_nvs.c ../netif_hooks.c ../dhcp_manager.c ../dhcpserver.c ../ds_dhcp.c ../syslog_client.c $(LWIP_FILES)

test_console: ../tests/test_console.c ../ds_argtable.c ../ds_console.c ../ds_compat.c ../ds_argtable.h ../ds_console.h ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -Wall -Wextra -pthread -I.. -o $@ ../tests/test_console.c ../ds_argtable.c ../ds_console.c ../ds_compat.c

ROUTER_SRC := ../ds_compat.c ../ds_router_state.c ../acl.c ../acl_nvs.c ../pcap_ringbuf.c ../pcap_capture.c ../syslog_client.c ../netif_hooks.c ../dhcp_manager.c ../dhcpserver.c ../ds_dhcp.c ../ds_argtable.c ../ds_console.c ../cmd_router.c ../cmd_system.c ../portmap.c
MBEDTLS_DIR := ../../../mbedtls/mbedtls
test_router: ../tests/test_router.c $(ROUTER_SRC) $(LWIP_FILES) ../ds_compat.h
	$(CC) -O1 -g -std=gnu99 -w -pthread $(LWIP_INC) -I$(MBEDTLS_DIR)/include -o $@ ../tests/test_router.c $(ROUTER_SRC) $(MBEDTLS_DIR)/library/sha256.c $(MBEDTLS_DIR)/library/platform_util.c $(LWIP_FILES)

clean-server:
	rm -f dataserver_c dataserver_c_misalign test_format test_dhcps test_netkit test_syslog test_pcap test_console test_router civet.o civet_mis.o

clean: clean-server
	rm -f remoteClient
	$(MAKE) -C $(UPSTREAM) clean

.PHONY: all asan tsan clean clean-server test_dhcps test_netkit test_syslog test_pcap test_console test_router
