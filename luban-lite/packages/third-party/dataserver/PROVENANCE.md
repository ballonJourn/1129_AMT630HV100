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

- In every file that had them: `esp_log.h`, `esp_err.h` and `sdkconfig.h` are replaced by `ds_compat.h` (new, not
  from the repository); the sub-directory of an include path is taken off (`dhcpserver/`, `pages/`), because
  the files are flat now.
- dhcpserver.c: the timer of the leases is armed with DHCPS_COARSE_TIMER_SECS (it was lwIP's
  DHCP_COARSE_TIMER_MSECS, 1 s in ESP-IDF's lwIP and 60 s in ours); `__wrap_` is taken off the names of the
  functions (they replaced ESP-IDF's DHCP server by the linker option --wrap). dhcpserver.h: its include.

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
