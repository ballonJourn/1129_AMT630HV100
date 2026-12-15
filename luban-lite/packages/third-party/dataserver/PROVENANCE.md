# Files taken over from esp32_nat_router

- Source: https://github.com/martin-ger/esp32_nat_router, commit 8613133 (2026-12-13, "Firmware build for latest
  changes (2.5.0), all seven targets"). Every source and header file of the program, and the MCP bridge script
  (52 files), moved with `mv`, one file at a time, into src/ next to the rest of the gateway; the
  directories of the original (components/, main/, include/) are gone, the modules are told apart by their names
  (acl*, dhcpserver*, dhcp_*, portmap*, netif_hooks, http_server + page_*, pcap_*, syslog_*, cmd_*, remote_console,
  ssh_transport, mqtt_ha, oled_display, led_strip_status, vpn_*, esp32_nat_router = the main program).
- It is an ESP-IDF program (FreeRTOS, esp_http_server, NVS, esp_wifi, ESP's lwIP with NAPT). **None of these files is
  in SConscript yet, so none is built, and none of them has been run on RT-Thread.** What is taken over is adapted
  one module at a time; what is changed in a file is written in the file.
- Not taken over, because they are ESP-IDF build or flashing material and mean nothing on RT-Thread:
  component.mk (3), main/idf_component.yml, CMakeLists.txt files, Kconfig.projbuild, sdkconfig.defaults*,
  partitions_example.csv, platformio.ini, build_all_targets.sh, manifest_*.json, index.html (the web installer
  for ESP32 firmware), firmware_*/ (ESP32 binaries), the screenshots.

## What was changed

New files, not from the repository, that make the files below run on RT-Thread:
- ds_compat.h / ds_compat.c: what the files ask of ESP-IDF, on RT-Thread: the log macros (lines like ESP-IDF writes
  them, with the hook esp_log_set_vprintf), the error codes, FreeRTOS on pthreads (tasks, mutexes, semaphores, queues),
  NVS on a file (/temp/nvs.dat), esp_timer, esp_netif (w0 and e0 through netdev), the stations of the hotspot (from
  the wlan framework), GPIO (from the pin driver).
- ds_router_state.c: the global variables that esp32_nat_router.c keeps and the other modules read, and its settings
  store (get/set_config_param_blob) on that NVS. All weak: the definitions of the real main program win.
- ds_argtable.h / ds_argtable.c: the part of argtable3 that the set_* commands use (arg_str/int/lit 0, 1 and n, arg_end, arg_parse,
  arg_print_errors); ds_console.h / ds_console.c: esp_console_cmd_register into a table, and the dispatch of one line or one
  argv. The msh command "router <command> ..." (dataserver_rtt.c) runs them on a thread with a stack of 16 KB.
- ds_http_api.h, ds_api.c, ds_api_fw.c: the JSON interface of the modules under /api/router on the web server of the gateway (README): status,
  syslog, log level (ds_api.c, with DATASERVER_NETKIT); firewall, port maps, DHCP, capture, clients (ds_api_fw.c, with DATASERVER_NETKIT_UNLICENSED).
  router_page.html (and ds_router_page.h, made from it by gen_router_page.py) is the page /router that works the routes.
  dataserver.c gives them the zone check and the digest login, a JSON reader that now also takes true and false, and JSON replies.
- ds_dhcp.h / ds_dhcp.c: the DHCP server of the cable side (e0): pool, no default gateway, no DNS, the route to the
  hotspot network in option 121 (RFC 3442).

Changed in the files that were taken over:
- In every file that had them: `esp_log.h`, `esp_err.h`, `sdkconfig.h`, `freertos/*`, `nvs*.h`, `esp_timer.h`,
  `esp_system.h`, `esp_netif.h`, `esp_wifi.h`, `driver/gpio.h` are replaced by `ds_compat.h`; the sub-directory of an
  include path is taken off (`dhcpserver/`, `pages/`), because the files are flat now.
- syslog_client.c, http_server.c: `lwip/sockets.h` is replaced by the socket headers of the C library, as the rest of
  the gateway has it (the two clash on the host, and the SAL of RT-Thread gives the standard ones).
- dhcpserver.c (Apache-2.0; the changes are also written at its top):
  - the timer of the leases is armed with DHCPS_COARSE_TIMER_SECS (it was lwIP's DHCP_COARSE_TIMER_MSECS: 1 s in
    ESP-IDF's lwIP, 60 s in ours, so leases would have run 60 times too long);
  - `__wrap_` is off the names of the functions (the linker option --wrap put them in place of ESP-IDF's server);
  - everything is given back with mem_free (it is taken with mem_calloc; with MEM_LIBC_MALLOC off, as in the lwipopts.h
    of the board, free() corrupts the heap);
  - the callback for a new lease is only called when one is set (it went to address 0 with every acknowledgement);
  - the result of udp_bind is looked at and given back (a server whose port 67 was taken reported success and was deaf);
  - the default of LWIP_HOOK_DHCPS_POST_APPEND_OPTS calls ds_dhcps_post_opts (ds_dhcp.c).
- dhcpserver.h: its include.
- cmd_router.c (no licence statement): argtable3, esp_console, esp_random, esp_ota and the sleep, UART, RTC and flash headers are
  replaced by ds_argtable.h, ds_console.h and ds_compat.h (or dropped where nothing uses them); the check for IP_NAPT and
  lwip_napt.h are gone (the file calls no NAT function); `acl_token_is_port`: a word is a port only when it is all digits and at most
  65535 (it was "starts with a digit", and every numeric address starts with one: "192.168.1.2/32" was read as the source port 192 and
  the rule came out as another one); `portmap add` says what became of the map (a TCP map is forwarded by the web server of the gateway, a UDP map is only stored); one `%d` for a size_t.
- portmap.c, esp32_nat_router.c, http_server.c: lwip/lwip_napt.h is replaced by ds_compat.h.
- cmd_system.c (no licence statement): the sleep headers, the UART and RTC headers, the ping session headers and the socket headers of
  lwIP are gone; the commands deep_sleep, light_sleep and ping are not registered (DS_HAS_SLEEP and DS_HAS_ESP_PING are 0: the chip has
  no such sleep modes and msh has its own ping); "tasks" is not there either (msh has ps); `version` knows the D211; two format
  strings print a uint32_t as unsigned long. What remains and works: version, heap, restart, factory_reset (erases the settings
  and restarts), log_level (a real filter of the log, global and per tag, the global one saved).
- pcap_capture.c, pcap_ringbuf.c (no licence statement): `<arpa/inet.h>` is included (inet_ntoa had no prototype and its
  result, a pointer, was cut to an int on a 64-bit host); client_connected and capture_mode are atomic (the server task
  writes, the packet path reads); the size of the ring buffer is read under its mutex, the drop counter with atomic builtins;
  two log lines print a size_t with %zu. Found by running them against a real client under TSAN.
- syslog_client.c (MIT): the handle of the sender task is atomic (it was volatile, the only link between the sender that
  ends and stop_sender that then deletes the queue and the socket the sender last used; found by TSAN on the host).

## What is built

Two Kconfig switches decide (Kconfig, SConscript), so that no file without a licence statement goes into a firmware
by itself:
- DATASERVER_NETKIT (on by default): ds_compat.c, ds_router_state.c, dhcpserver.c (Apache-2.0), ds_dhcp.c,
  syslog_client.c (MIT). Nothing in it is started unless DATASERVER_E0_DHCP says so.
- DATASERVER_NETKIT_UNLICENSED (off by default): acl.c, acl_nvs.c, pcap_ringbuf.c, pcap_capture.c, dhcp_manager.c,
  netif_hooks.c, the ones that state no licence. Leave it off in anything that goes to a customer.
- DATASERVER_E0_DHCP (off by default): starts the DHCP server on e0 (pool, route to the hotspot network in option 121,
  no gateway, no DNS). Because lwIP does not let two servers have port 67 when one is bound to all addresses, it also
  makes lwip-dhcpd (kernel/rt-thread/components/net/lwip-dhcpd/dhcp_server_raw.c, under the same switch) bind the
  address of its own interface. kernel/.../lwip/port/lwipopts.h gets 4 more timeouts (MEMP_NUM_SYS_TIMEOUT) for the timers
  of the new server.
The console: with DATASERVER_NETKIT_UNLICENSED, cmd_router.c and portmap.c are built and "router <command>" runs the commands of
esp32_nat_router (acl, syslog, pcap, dhcp_reserve, portmap, client_stats, show, set_hostname, version, heap, restart, factory_reset,
log_level and the rest); scan, the Wi-Fi
uplink, the antenna, the SSH console and the ESP web UI answer "not supported" (the Wi-Fi set_* commands keep their value in the store and change
nothing of the hotspot), and a UDP port map is stored but nothing forwards it
(the lwIP of this SDK has no NAT engine; a TCP map is forwarded by the web server of the gateway: README, "Port maps").
Not in the build, not taken over yet: http_server, mqtt_ha, remote_console, ssh_transport, oled_display,
led_strip_status, vpn_manager, esp32_nat_router.c.

## Licence

The repository has no LICENSE file; its README gives a licence only for the WireGuard submodule. What a file says
about itself was read from its first 25 lines: 3 Apache-2.0 (Espressif, from ESP-IDF),
15 MIT by an SPDX line, **34 with no statement at all**.

- Apache-2.0: allowed with the notice kept and every change marked in the file.
- MIT by an SPDX line: the line names no holder; MIT wants the notice to go with the code, so the text and the
  holder are to be asked for.
- **No statement: they may be read, not shipped.** The author has to say yes in writing (an issue on the
  repository is the usual way), or those files are written anew. **They are in a public repository once this is
  pushed: do not push before that is settled, or take them out of the push.**

### Apache-2.0
  - dhcpserver.c  (was components/dhcpserver/dhcpserver.c)
  - dhcpserver.h  (was components/dhcpserver/include/dhcpserver/dhcpserver.h)
  - dhcpserver_options.h  (was components/dhcpserver/include/dhcpserver/dhcpserver_options.h)

### MIT (SPDX line)
  - client_stats.h  (was include/client_stats.h)
  - dhcp_reservations.h  (was include/dhcp_reservations.h)
  - http_server.h  (was components/http_server/include/http_server.h)
  - led_strip_status.c  (was main/led_strip_status.c)
  - led_strip_status.h  (was include/led_strip_status.h)
  - mqtt_ha.c  (was components/mqtt_ha/mqtt_ha.c)
  - mqtt_ha.h  (was components/mqtt_ha/include/mqtt_ha.h)
  - portmap.h  (was include/portmap.h)
  - router_config.h  (was include/router_config.h)
  - router_globals.h  (was include/router_globals.h)
  - syslog_client.c  (was components/syslog/syslog_client.c)
  - syslog_client.h  (was components/syslog/include/syslog_client.h)
  - vpn_config.h  (was include/vpn_config.h)
  - web_password.h  (was include/web_password.h)
  - wifi_config.h  (was include/wifi_config.h)

### No statement
  - acl.c  (was components/acl/acl.c)
  - acl.h  (was components/acl/include/acl.h)
  - acl_nvs.c  (was components/acl/acl_nvs.c)
  - cmd_router.c  (was components/cmd_router/cmd_router.c)
  - cmd_router.h  (was components/cmd_router/cmd_router.h)
  - cmd_system.c  (was components/cmd_system/cmd_system.c)
  - cmd_system.h  (was components/cmd_system/cmd_system.h)
  - dhcp_manager.c  (was main/dhcp_manager.c)
  - esp32_nat_router.c  (was main/esp32_nat_router.c)
  - esp_nat_bridge.py  (was esp_nat_bridge.py)
  - favicon_png.h  (was components/http_server/favicon_png.h)
  - font5x7.h  (was components/oled_display/font5x7.h)
  - http_server.c  (was components/http_server/http_server.c)
  - netif_hooks.c  (was main/netif_hooks.c)
  - oled_display.c  (was components/oled_display/oled_display.c)
  - oled_display.h  (was components/oled_display/include/oled_display.h)
  - page_config.h  (was components/http_server/pages/page_config.h)
  - page_firewall.h  (was components/http_server/pages/page_firewall.h)
  - page_index.h  (was components/http_server/pages/page_index.h)
  - page_mappings.h  (was components/http_server/pages/page_mappings.h)
  - page_scan.h  (was components/http_server/pages/page_scan.h)
  - page_setup.h  (was components/http_server/pages/page_setup.h)
  - page_vpn.h  (was components/http_server/pages/page_vpn.h)
  - pages.h  (was components/http_server/pages.h)
  - pcap_capture.c  (was components/pcap_capture/pcap_capture.c)
  - pcap_capture.h  (was components/pcap_capture/include/pcap_capture.h)
  - pcap_ringbuf.c  (was components/pcap_capture/pcap_ringbuf.c)
  - pcap_ringbuf.h  (was components/pcap_capture/pcap_ringbuf.h)
  - portmap.c  (was main/portmap.c)
  - remote_console.c  (was components/remote_console/remote_console.c)
  - remote_console.h  (was components/remote_console/include/remote_console.h)
  - ssh_transport.c  (was components/remote_console/ssh_transport.c)
  - ssh_transport.h  (was components/remote_console/ssh_transport.h)
  - vpn_manager.c  (was main/vpn_manager.c)
