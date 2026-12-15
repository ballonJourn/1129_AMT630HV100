# Files taken over from esp32_nat_router

- Source: https://github.com/martin-ger/esp32_nat_router, commit 8613133 (2026-12-13, "Firmware build for latest
  changes (2.5.0), all seven targets"). Moved with `mv`, one file at a time, into src/ next to the rest of the
  gateway. It is an ESP-IDF program (FreeRTOS, esp_http_server, NVS); what is taken over is adapted to RT-Thread
  one module at a time. **None of these files is in SConscript yet**, so none is built.
- What was changed, in all of them: `esp_log.h`, `esp_err.h` and `sdkconfig.h` are replaced by `ds_compat.h`
  (new, not from the repository) and `dhcpserver/` is taken off the include paths of the DHCP server. Besides:
  - dhcpserver.c: the timer of the leases is armed with DHCPS_COARSE_TIMER_SECS (it was lwIP's
    DHCP_COARSE_TIMER_MSECS, 1 s in ESP-IDF's lwIP and 60 s in ours); `__wrap_` is taken off the names of
    the functions (they replaced ESP-IDF's DHCP server by the linker option --wrap).
  - router_globals.h: no vpn_config.h (no WireGuard).

## Where each file came from

| now in src/ | in esp32_nat_router | licence stated in the file |
|---|---|---|
| dhcpserver.c, dhcpserver.h, dhcpserver_options.h | components/dhcpserver/ (.h in include/dhcpserver/) | Apache-2.0, Espressif |
| http_server.h | components/http_server/include/ | MIT (SPDX line) |
| syslog_client.c, syslog_client.h | components/syslog/ (.h in include/) | MIT (SPDX line) |
| client_stats.h, dhcp_reservations.h, portmap.h, router_config.h, router_globals.h, web_password.h, wifi_config.h | include/ | MIT (SPDX line) |
| acl.c, acl_nvs.c, acl.h | components/acl/ (.h in include/) | **none** |
| http_server.c, page_index.h, page_config.h, page_firewall.h, page_mappings.h | components/http_server/ (pages in pages/) | **none** |
| pcap_capture.c, pcap_capture.h, pcap_ringbuf.c, pcap_ringbuf.h | components/pcap_capture/ (.h in include/ for pcap_capture.h) | **none** |
| dhcp_manager.c, netif_hooks.c, portmap.c | main/ | **none** |

## Licence

The repository has no LICENSE file; its README gives a licence only for the WireGuard submodule. What a file
says about itself (last column) was read from its first 25 lines.

- Apache-2.0 (3 files): allowed, the notice stays and every change is marked in the file.
- MIT by an SPDX line (10 files): the line names no holder; MIT wants the notice to go with the code, so the text
  and the holder are to be asked for.
- **No statement at all (15 files, the biggest ones among them): they may be read, not shipped.** The author
  has to say yes in writing (an issue on the repository is the usual way), or they are written anew. If the
  answer is no, those 15 files are deleted and nothing else in the package changes.

## Not taken over

The main program (esp32_nat_router.c), the consoles (cmd_router, cmd_system, remote_console), MQTT, OLED and
LED, WireGuard, the pages for scan, setup and VPN, the firmware builds, the screenshots.
