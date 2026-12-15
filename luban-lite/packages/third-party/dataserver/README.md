# D211 ADAS gateway, first version (v0.1)

The instrument cluster (D211, RT-Thread, Luban-Lite) as a controlled gateway between the phone app (over the
WiFi hotspot of the cluster) and the ADAS module (over the cable). **The data lives on the module; the board only
relays it, in the local network, with nothing stored and no internet.**

## What v0.1 contains

| Function | Spec | State |
|---|---|---|
| Fetch recordings of the module through `/adas/` (GET, HEAD, Range, streamed) | FR-028, SR-008 | done, tested against a stand-in module |
| Upload through `/adas/` (PUT, POST, streamed, login, size limit, one at a time) | SR-008, FR-040 | done on the board side; the module's side is not defined yet |
| Hotspot; the phone reaches `/adas/` and nothing else (zones, no IP forwarding, statistics port closed to it) | FR-035 | done |
| Management from the Ethernet side: settings, password, reboot, statistics, live monitor, digest login with lockout | - | done |
| Hardware random numbers from the crypto engine, console check `dataserver rng` | - | works on the board: three reads in two boots, all different, all passed the health check. Not yet used by any function; a statistical test of a larger sample is for when keys or tokens use it |
| Log with levels and a limit on lines per second | - | done |
| Build for the board: `lunch d21x_d211-evb-nand_rt-thread_helloworld_defconfig` then `mc` | - | builds |

## What v0.1 does not contain

* **A session token** for the app: the login is the digest login on every request, and the lockout (5 failures,
  30 s) counts for all clients together, so one device on the hotspot can lock the others out.
* **HTTPS.**
* **The contract with the module vendor**: addresses, the list and download interface, the upload interface and
  the signature check of a firmware file. The spec names it as a deliverable ("agreed communication protocol").
* **An app API on the hotspot side** for the cluster's own functions in the spec (wallpaper, OTA of the cluster,
  settings): today the hotspot side gets `/adas/` only.
* **Hardware to settle**: the spec asks for T1 Ethernet and IEEE 1588, and the BOM has no T1 PHY; whether the
  GMAC does 1588 is to be read in the data sheet. The evaluation board has a plain 100BASE-TX PHY.
* **Licenses**: `Project2/` and the dataServer wire-protocol code derive from an upstream project with no license
  (see below); `LICENSE.md` of the web server (CivetWeb, MIT) is empty. Neither may be shipped as it is.

## Settings (Kconfig, menu of the dataserver package)

| Option | Default | Meaning |
|---|---|---|
| `DATASERVER_ADAS_ADDR`, `DATASERVER_ADAS_PORT` | empty, 8000 | only the start value of a board that was never set; the module address is a setting of the board (below) |
| `DATASERVER_RELAY_AUTH` | off | every relay request needs the login |
| `DATASERVER_RELAY_UPLOAD_MAX_KB` | 0 | largest upload; 0 = no uploads |
| `DATASERVER_HTTP_ACL` | Ethernet and hotspot subnets | who may connect to port 8080 at all |
| `DATASERVER_HTTP_LOG_LEVEL` | 1 | 0 off, 1 errors, 2 plus access lines |
| `DATASERVER_AP_*` | | hotspot name, initial password, channel |
| `DATASERVER_TRNG` | on | hardware random numbers and `dataserver rng` |

For a product build switch `DATASERVER_RELAY_AUTH` on and give `DATASERVER_RELAY_UPLOAD_MAX_KB` the size of the
largest firmware file.

## Modules of esp32_nat_router

`src/` also holds every source file of [martin-ger/esp32_nat_router](https://github.com/martin-ger/esp32_nat_router) (commit 8613133),
moved in with `mv` and adapted one module at a time; `PROVENANCE.md` says where each file comes from, what was changed in
it and, file by file, what licence it states about itself. **34 of the 52 files state none: they may be read and tried, not
shipped, and not pushed to a public repository, until their author has said yes.** That is why Kconfig has three switches:

| Switch | Default | What it builds |
|---|---|---|
| `DATASERVER_NETKIT` | on | the layer that stands in for ESP-IDF (`ds_compat`: FreeRTOS on pthreads, NVS in the file `/temp/nvs.dat`, the log hook, random numbers from the TRNG), `ds_router_state`, the DHCP server (`dhcpserver.c`, Apache-2.0), the syslog client (MIT), argtable and the console table |
| `DATASERVER_NETKIT_UNLICENSED` | off | firewall (ACL), packet capture (Wireshark on TCP 19000), fixed DHCP addresses, the hooks on the hotspot interface, port-map table, and the console commands. Needs mbedtls |
| `DATASERVER_E0_DHCP` | off | a DHCP server on the cable side: a PC gets an address from a pool (`.100`-`.150` of a /24 by default) and, in option 121, the route to the hotspot network through the board, no default gateway and no DNS. Makes `lwip-dhcpd` (the server of the hotspot) bind the address of its own interface, because lwIP does not let two servers have port 67 when one is bound to all addresses |

**Console.** msh of this SDK cannot take a command while the program runs, so the commands of the router console are run by
one msh command: `router <command> ...` (`router help`, `router help acl`). With the switch on: `acl`, `syslog`, `pcap`,
`dhcp_reserve`, `portmap`, `client_stats`, `show`, `set_hostname`, `set_ttl`, `version`, `heap`, `restart`, `factory_reset`
(erases the settings) and `log_level` (a real filter, global and per tag). **The Wi-Fi commands (`set_sta*`, `set_ap*`,
`set_tx_power`, `set_wifi_country`, `set_antenna`, `set_sta_band`) only keep their value in the settings store and `show config`
reads it back; they do not change the hotspot of this board, which is set up from `DATASERVER_AP_*` and the relay settings
(`set_tx_power` and `set_wifi_country` say that they could not apply the value). `show config` prints the passwords it holds in clear.**
msh gives a line 80 characters and 10 words. The settings are read from the store at boot (`ds_router_boot`), the hooks and the syslog
server are put on when the hotspot interface has an address.

**What is not there** and says so when asked: `scan`, a Wi-Fi uplink, the antenna switch, the SSH console, the web UI of the
router, VPN, MQTT, OLED, LED strip, sleep modes, ESP's ping. **A TCP port map is forwarded by the gateway itself, a UDP map is only stored**: the
lwIP of this SDK has no NAT engine (see "Port maps" below; `portmap add` says what became of the map). The `acl` command of the original read a numeric
destination address as a source port when no source port was given; that is fixed.

**State.** Built and tested on the host against the core of the lwIP of this SDK (`make -C src/host test_dhcps test_netkit
test_syslog test_pcap test_console test_router`, or `python3 src/tests/test_netkit.py`; all clean under AddressSanitizer,
UBSan and ThreadSanitizer). Compiled for the board with the real commands of the SDK (rv64, `scons --verbose` on the D211
defconfig with the three switches on). **None of it has run on the board.**

## Port maps: TCP forwards

A port map (`portmap add TCP 8081 192.168.169.5 80`, or `POST /api/router/portmap`) says: a connection to port 8081 of the board is for the client
`192.168.169.5` of the hotspot, port 80. The lwIP of this SDK has no NAT engine to do that, so **the gateway does it itself, for TCP**, the way it does
the TCP relay of the ADAS module: it listens on the **address of e0** and, for each connection, connects to the client and passes the bytes on both
ways as they are (a half-close is passed on too). Only the **Ethernet side** is let in (everybody if the zones are off); a connection from the hotspot is
turned away at once, and so is every connection until the web server has read the zones. At most `DATASERVER_PORTMAP_TCP_MAX` (4) connections run at
a time through all the forwards; a connection that carries nothing is closed after the idle time of the TCP relay (60 s). Up to 8 TCP maps are forwarded
(the table holds 32).

* The maps of the table are carried out when e0 has its address (`ds_router_uplink_up`, at the start of the relay on the board), so they are there
  again after a restart. A map whose port the board cannot listen on (taken, e0 without address) is stored and not forwarded: the list says `forwarded:false`.
* **A UDP map is stored, listed and not forwarded**: there is no UDP forwarder.
* The outside port must be free on the address of e0: the web server of the gateway itself is on 8080, so a map for 8080 is stored and not forwarded.
* A map reaches a client of the hotspot from the cable: it is not a hole in the other direction, and nothing is opened on the hotspot side.

## JSON interface of the router modules: /api/router

The web server of the gateway (port 8080) has routes for the modules of esp32_nat_router. **Same rules as the other management
routes: the Ethernet side only (403 from the hotspot side), the digest login (401), and nothing for a client in neither zone.**
What changes something is `POST` with `Content-Type: application/json` (415 otherwise) or `DELETE`: a page of another site cannot
send either without a preflight that the server does not answer. A body is one flat JSON object of strings, numbers, `true` and
`false` (at most 1 KB). Answers are JSON; a refusal is `{"error":"..."}` with the status that fits (400 does not fit the rules, 404 no
such entry, 409 clash, 507 table full). What is changed is saved in the settings store and is there after a restart. With
`DATASERVER_NETKIT` (on) the first three routes exist, the others need `DATASERVER_NETKIT_UNLICENSED` (see above).

| Route | GET | POST (JSON) | DELETE (query) |
|---|---|---|---|
| `/api/router` | product, uptime, free heap, host name, hotspot up and address, `nat:false`, which modules are built | | |
| `/api/router/syslog` | `enabled`, `server`, `port` | `{"enabled":true,"server":"192.168.1.5","port":514}` (port optional), `{"enabled":false}` | |
| `/api/router/log` | level of all tags, `?tag=x` for one | `{"level":"debug"}` (saved) or `{"level":"error","tag":"gateway"}` (this run only); names or 0 to 5 | |
| `/api/router/acl` | four lists (`to_esp`, `from_esp`, `to_ap`, `from_ap`) with rules (index, proto, src, sport, dst, dport, action, monitor, hits) and counters | `{"list":"to_ap","proto":"TCP","src":"192.168.169.0/24","dst":"192.168.1.2/32","dport":80,"action":"deny"}` -> 201 with the index. `proto` IP, ICMP, TCP, UDP; `src`/`dst` any, an address, address/mask or the name of a fixed address; ports only for TCP and UDP, 0 = any; `action` allow, deny, allow_monitor, deny_monitor | `?list=to_ap&index=2` (the numbers above it move up), `?list=to_ap&all=1` |
| `/api/router/portmap` | `forwarding` (`tcp` true: the gateway forwards TCP; `udp` false), maps, each with `forwarded` and the connections taken and turned away | `{"proto":"TCP","ext_port":8081,"int_ip":"192.168.169.5","int_port":80}` -> 201 `{"stored":true,"forwarded":true}` (false: UDP, or e0 has no address yet, or the port is taken); the address must lie in the hotspot network | `?proto=TCP&ext_port=8081`, `?all=1` |
| `/api/router/dhcp` | known-clients-only, leases of the gateway's own DHCP server (e0), fixed addresses | `{"known_only":true}` | |
| `/api/router/dhcp/reservations` | fixed addresses (`ip` null and `blocked` true for a client that may not join) | `{"mac":"aa:bb:cc:dd:ee:01","ip":"192.168.169.50","name":"dashcam"}` -> 201, or 200 if the MAC was there; `{"mac":...,"blocked":true}`; the address must lie in the hotspot network and not be kept for another MAC | `?mac=aa:bb:cc:dd:ee:01` |
| `/api/router/pcap` | mode, snap length, client connected, counters, buffer | `{"mode":"off\|acl\|promisc","snaplen":128}`, either one or both (a refused request changes nothing) | |
| `/api/router/clients` | clients of the hotspot: MAC, address if known, name, signal, and the counters when they are on | `{"stats":true}` (saved), `{"reset":true}` | |

**The page.** `GET /router` (same login, same zone, same limits) is a page that works all of these routes: status, clients and their counters,
the four lists of the firewall with a form for a rule, port maps, fixed and blocked addresses, the capture, syslog, the log level. Everything that comes
from the board or from a client is put into the page as text, never as markup (a host name that a client made up with `<img onerror=...>` in it is
shown as that text and runs nothing); the answer carries a Content-Security-Policy that allows the one script of the page and requests to this server
only, no frames, no referrer. The page is `src/router_page.html`; `python3 src/gen_router_page.py` makes the C header `ds_router_page.h` from it
(`test_router_page.py` fails if the two differ). It takes about 22 KB of the image together with the routes.

The leases are those of the DHCP server of the gateway itself (the cable side, `DATASERVER_E0_DHCP`); the hotspot has the
server of the SDK, whose leases the gateway does not see. The address of a client of the hotspot in `/api/router/clients` is therefore taken from the
ARP table of lwIP (`ds_arp_ip_of_mac`): a phone that has joined has talked to the board, so it is there; one that has not yet is `null`. The handlers take turns among themselves; the console of
`router ...` is not in that queue.

**Tests.** `python3 src/tests/test_router_page.py` loads the page into jsdom (`npm install` in `src/tests` the first time) and works it against the same server: forms filled in, buttons pressed, what the page did asked of the server each time, and the made-up host name above. `python3 src/tests/test_api.py` (25 tests against `host/dataserver_api`, the real server with the modules on the lwIP core:
login and zones, every route, every refusal, what is kept over a restart, six clients at once) and the same with
`DS_API_SERVER=host/dataserver_api_asan` or `..._tsan` (`make -C src/host dataserver_api_asan`). ASAN and UBSan are clean. TSAN
reports only places in CivetWeb itself (its memory statistics, `localtime` in the access log, the nonce of the digest login); none in
`ds_api*.c`, in the modules or in `dataserver.c`.

## Tests

`python3 src/tests/test_dataserver.py` (128 tests: the relay against a fake module and against `adas-sim.js`, zones,
login, uploads with their SHA-256 and commit, the TCP relay with its door, zone and limits, hotspot, log, statistics, hardware random
number reader against a stand-in engine), `src/tests/test_netkit.py` (the modules of esp32_nat_router, see above), `src/tests/test_api.py` (the JSON interface, see above) and
`src/tests/test_dashboard.py`, `src/tests/test_dsstat.py`, `src/tests/test_wlan_channel.py`. They need `gcc`, `make`, Python 3
and Node.js. The code has also been run under AddressSanitizer and UBSan (with a 256 KB worker stack: with the
production 64 KB the sanitizer's own stack frames overflow).

## Background: the dataServer port

A port of [NikosMav/System-Programming-3](https://github.com/NikosMav/System-Programming-3)
(multi-threaded data server + remote client) to the D133 board, used to pull
ADAS data (logs, event clips, calibration) from the board over its WiFi AP or
Ethernet port.

The upstream repository is imported with `git subtree` (full history kept) in
the parent directory. `Project2/` is the upstream C++ code with bug fixes; this
`src/` directory holds the C port that runs on the board (`dataserver.c`, `dataserver_rtt.c`, `dsstat.c`, `netmon.c`, `trng.c`) next to the web server (`d211adasweb.c`). The wire protocol
is unchanged, so the upstream `remoteClient` works against the board.

> Upstream license: the repository has no license file and states it is for
> educational use. This port is for evaluation only; do not ship it in a
> product without the author's permission.

## Architecture (same as upstream)

```mermaid
flowchart LR
    C1[remoteClient A] -->|connect| ACC[accept loop]
    C2[remoteClient B] -->|connect| ACC
    ACC -->|one per client| CT1[comm thread]
    ACC --> CT2[comm thread]
    CT1 -->|scan dir, push one entry per file| Q[(bounded file queue)]
    CT2 --> Q
    Q --> W1[worker 1]
    Q --> W2[worker 2]
    W1 -->|path, size, blocks| C1
    W2 --> C2
```

* The comm thread sends `block_size`, reads the requested directory, scans it
  into an `fpath` tree and pushes one queue entry per file (blocking while the
  queue is full).
* Workers take the first entry whose socket no other worker is serving
  (`busy[]`), so the files of one client are never interleaved on its socket.
* The socket is closed after the last file of the request.

## Wire protocol

| Direction | Bytes | Content | Reply |
|---|---|---|---|
| S→C | 4 | `int block_size` (little-endian) | ack |
| C→S | 512 | requested directory, NUL padded, relative to the server root | ack |
| S→C | 512 | file path relative to the root, NUL padded | ack |
| S→C | 4 | `int file_size` | ack |
| S→C | `block_size` × ⌈size/block⌉ | file data, last block zero padded | ack after each block |

`ack` is the 4 bytes `}#%\0`, sent by the receiver after every complete chunk.
The last three rows repeat for every file; the server then closes the socket.

## Upstream bugs fixed (reproduced first, protocol unchanged)

| Problem in upstream | Effect seen with block 512 |
|---|---|
| `block%size` instead of `size%block` (server and client) | 1024-byte file received as 1536 bytes; 256-byte file received empty |
| empty or missing directory never closed the socket | client hangs forever |
| client path used as a server path | `-d /etc/ssl/certs` downloaded system files |
| ack awaited after every partial `send()` | possible deadlock on slow links |
| `wait_respond` used `&&` and short reads | stream desync, busy loop on a dead peer |
| 512-byte path sent from a smaller stack buffer | stack over-read |
| `new[]`/`free()` mismatch, entries and trees leaked | heap corruption risk, memory growth |
| comm threads never joined, SIGPIPE not ignored | thread leak; a client disconnect killed the server |
| worker spins holding the queue lock when every queued socket is busy | 100 % CPU on the MCU (C port waits on a condition instead) |

## Board build (Luban-Lite)

Append to `target/configs/d13x_demo88-nor_rt-thread_helloworld_defconfig`
(requires the POSIX socket options used by the WiFi AP setup):

```
CONFIG_LPKG_USING_DATASERVER=y
```

Kconfig options (`me` → Third-party packages → dataServer): port (9000),
workers (2), queue size (16), block size (4096), root (`/data/adas`), thread
stack (8192), autostart (y).

On the board console:

```
aic /> dataserver
dataserver: running, port 9000, root /data/adas, 2 workers, block 4096
  connections 3, directories sent 3, files sent 41, rejected 0
  queued files 0, 812 KB sent
```

```
aic /> netmon
if   ip              up       rx bytes    rx pkts     tx bytes    tx pkts  rx drop   tx err
e01  192.168.1.1     yes        183402       1210       950112        822        0        0
w03  192.168.169.1   yes        402118       3311      9120443       6551        0        0
ip forwarded packets: 2310
limits: pbuf pool 64, tcpip input messages 128, tcpip mailbox 8
ip drop 0 rterr 0 memerr 0 | link drop 0 memerr 0
pbuf: 0 failures, high-water 12 of 64 | tcpip msgs: 0 failures, high-water 4 of 128
```

Resource notes: 1 accept thread + `POOL_SIZE` workers + one short-lived comm
thread per connected client, all pthreads (`PTHREAD_NUM_MAX` defaults to 8).
Each socket and each open file uses a DFS descriptor (`DFS_FD_MAX` = 16).

## Live network stats (port 9001)

`dsstat.c` answers every connection on `DATASERVER_STAT_PORT` (default 9001,
0 disables it) with one line of JSON and closes the socket:

```
$ nc 192.168.169.1 9001
{"v":1,"uptime_ms":812345,"ifs":[{"name":"e01","ip":"192.168.1.1","up":1,"rx_bytes":183402,...,"rx_drop":0,"tx_err":0},
 {"name":"w03","ip":"192.168.169.1",...}],"ip_forwarded":2310,"lwip":{"stats":1,"ip_drop":0,...,"limits":{"pbuf_pool":64,
 "inpkt_pool":128,"mbox":8}},"dataserver":{"running":1,...}}
```

Interface names are lwIP's two letters plus the index: on the real board `e01` (Ethernet) and `w03` (WiFi AP)
(measured from its stats line, they are not `e0` / `w1`).

The interface counters come from `netmon.c`, which wraps each lwIP netif's
`input` and `linkoutput` the same way RT-Thread netutils `tcpdump` does
(Apache-2.0, header kept), but only counts: no copy, no malloc on the data
path. Everything that crosses the Ethernet or the WiFi interface is counted: dataServer pulls, FTP,
iperf and packets forwarded between the Ethernet PC and the WiFi PC.

* `rx_bytes` / `rx_pkts` and `tx_bytes` / `tx_pkts` count frames the stack (input) or the driver
  (linkoutput) **accepted**. A frame that `input()` or `linkoutput()` refused is counted in `rx_drop` /
  `tx_err` instead. This is the only place a full forwarding queue is visible: lwIP's `tcpip_inpkt()`
  returns `ERR_MEM` when the tcpip mailbox or its message pool is full and counts nothing. (The SDK's
  `ethernetif.c` and `wlan_lwip.c` both free the pbuf when `input()` fails.)
* `ip_forwarded` is lwIP's `ip.fw` counter, `-1` without `RT_LWIP_STATS`.
* `lwip` holds lwIP's drop counters (IP and link layer, receive buffer pool, tcpip message pool), the
  pools' high-water marks and, always, the limits they are read against (`PBUF_POOL_SIZE`,
  `MEMP_NUM_TCPIP_MSG_INPKT`, `TCPIP_MBOX_SIZE`). The counters need `RT_LWIP_STATS`, which
  `DATASERVER_LWIP_STATS` (default y) selects; `lwipopts.h` then makes them 32 bit (lwIP's default is 16 bit,
  which wraps every few seconds at stream rates). Tune the limits only when these numbers show one running out.
* Interface counters are 32-bit and wrap; the dashboard handles that.

Cost, from the compiler (`-fstack-usage`, `size`), not from the running board: about 1 KB more code than the
version without the extensions, 48 bytes more static data, and the JSON buffer (malloc'ed once) grew from 1536
to 2560 bytes. The stats thread uses one RT-Thread thread (4 KB stack, no pthread slot) and one socket; its own
stack frames add up to about 700 bytes (`serve_one` 432, `dsstat_format` 192, `netmon_snapshot` 48), the depth
inside `snprintf` and the socket calls is not known: after a few polls, `list_thread` shows how much of the
4 KB the `dsstat` thread really used.

The stream measurements built on these counters (loss per segment, calibration) are described in
`dashboard/strata-host/D133-STREAM.md`; `cli.mjs calibrate` checks the counters against a known packet count.

## The /adas/ relay

```
phone app (hotspot) --> board :8080/adas/ --> (cable) --> ADAS module (plain HTTP, fixed address and port)
```

The board does **not** route between the two subnets (`RT_LWIP_IP_FORWARD` is off in the defconfig), so a phone
on the hotspot has no IP path to the module: it can reach the board and nothing behind it. What it gets is
`/adas/`. The address and port of the module are **not** fixed in the firmware: they are settings of the board,
stored with the others (`adas_addr`, `adas_port` in the settings file) and kept over a new firmware. Set them with
the console, `dataserver adas 192.168.1.2 8000` (the port is optional, `dataserver adas off` switches the relay off), or
in the settings page, or with `POST /api/config` (`{"adas_addr":"192.168.1.2","adas_port":8000}`, from the Ethernet
side, with the login). The address has to be one of the subnet of e0 and not e0 itself; port 0 or an empty address
switches the relay off. A change applies after a reboot (the answer says `reboot_required`). What
`CONFIG_DATASERVER_ADAS_ADDR` and `CONFIG_DATASERVER_ADAS_PORT` say is only where a board starts that was never set.

The PC (the ADAS module) on the cable can take its address from the board: with `CONFIG_DATASERVER_E0_DHCP` the board runs a
DHCP server on e0 that gives an address of the pool and nothing else, no default gateway and no DNS (the board has no uplink
and no name server), and no route either as long as the board does not forward IP. The first PC gets the first address of the
pool; the defconfig has the pool at .2 to .10, so a single module is at 192.168.1.2, where `dataserver adas` expects it. A
module that has another address, or a PC with a fixed address, is set with `dataserver adas ADDR`.

* **Fetch.** `GET` and `HEAD`, one `Range` is passed on. The board opens a TCP connection to the module for every
  request, 4 s to connect and 15 s for every read, and hands the answer on while it arrives: nothing is stored.
  Only the path after `/adas/` is used (no `..`, no backslash, no control character, no empty segment, at most 400
  characters; it is percent-encoded again on the way), only the one address and port, and of the request only
  `Range` goes on. Of the answer `Content-Type`, `Content-Length`, `Content-Range`, `Accept-Ranges`,
  `Last-Modified` and `ETag` pass; cookies and `Server` do not, a path-only `Location` of a 301 is moved under
  `/adas`, and an HTML page gets `Content-Security-Policy: sandbox`. At most 2 transfers at the same time (the
  other 2 of the 4 worker threads stay free); a third gets 503. The module not reachable or answering wrongly is
  a 502.
* **Upload.** `PUT` and `POST`, for instance a firmware file. Off (`CONFIG_DATASERVER_RELAY_UPLOAD_MAX_KB` = 0)
  until a limit is set. An upload **always** needs the login, must carry `Content-Length` (411 without, 413
  above the limit, both answered before the body is read), is passed on while it arrives with nothing kept on
  the board, and only one runs at a time (the next gets 503). Each read and write toward the module may take
  60 s. The answer of the module comes back as it is (200, 201, 202, 204, 400, 404, 409, 413, 415, 422; anything
  else is a 502). **The signature of a firmware file is for the module to check: the board is no trust anchor.**
  An app must log in with a small request first and send the body with the answer to the challenge (as the tests
  do): a server that says 401 and closes cannot be sent a large body before it knows who sends it.
* **Login.** The management routes need the digest login. The relay needs none unless
  `CONFIG_DATASERVER_RELAY_AUTH` is on, then every relay request does, downloads too; uploads need it always.
  For anything that carries data of the rider, switch it on.
* **Zones.** A client on the Ethernet subnet may use the management routes and `/adas/`; a client on the hotspot
  subnet gets `/adas/` and a redirect from `/` to it, and 403 on everything else, the WebSocket and the
  statistics port (9001) included; a client in neither gets 403. The subnets are the Ethernet address and mask of
  the boot settings and the fixed hotspot subnet. If they cannot be read, every route is closed.

* **Checked upload and commit** (`CONFIG_DATASERVER_RELAY_UPLOAD_HASH`, on by default). An upload must carry
  `X-Content-SHA256` (428 without it, 400 if it is not 64 hex digits). The board computes the SHA-256 of the bytes while it
  passes them on and answers 422 if they differ; the module is told nothing before the bytes are known to be what the app
  said. The last checked upload is kept in memory for 10 minutes and can be committed **once**:
  `POST /adas/_upgrade/commit` with the same header and no body (login) is handed on to the module at
  `CONFIG_DATASERVER_UPGRADE_COMMIT_PATH` (default `upgrade/commit`). If the module does not take it, the state stays
  and the commit can be tried again. `GET /adas/_upgrade/status` (login) shows what a commit could refer to.
  What the module does with the file, signature and rollback included, is its own matter.
* **TCP relay** (not HTTP: Modbus/TCP and the like; `CONFIG_DATASERVER_TCP_RELAY_RULES`, empty = off). A rule
  `"502>502,8000>8000"` (up to four) makes the board listen on the first port and connect to the module (the address of
  the relay above) at the second, and pass the bytes both ways as they are, without looking into them and without storing
  anything. Because it looks at nothing, three things stand in front of it: only the hotspot side is let in (everybody, if the
  zones are off); the phone has to log in first, `POST /adas/_tcp/door` (digest login) opens the door for its address for
  `..._DOOR_S` seconds (default 120) and a connection that finds it shut is closed at once, while one that is already
  through stays; and there is a limit, `..._MAX` connections (default 4) and `..._IDLE_S` seconds without a byte (default
  60). When one side closes, the other gets what is on its way and is shut for writing. `GET /adas/_tcp/status` (login) has
  the rules, the limits and the counters. Rules that cannot be read leave the relay off.

**On the bench** without the module: `node src/adas-sim.js FOLDER` on the PC behind the cable (Node.js 14 or
newer, no packages) is a read-only stand-in that serves the whitelisted files of one folder and answers only the
board's address (`--allow`, default 192.168.1.1). It refuses `..`, dot files, links that lead out of the folder,
Windows device names and alternate data streams, and supports one `Range`. The PC takes a static address on the
cable, no gateway: `netsh interface ip set address "Ethernet" static 192.168.1.2 255.255.255.0`.

## WiFi access point: channel and band

`wifi ap SSID [PASSWORD [CHANNEL]]` (kernel/.../wlan/wlan_cmd.c). Without a channel it is channel 6 on 2.4 GHz as
before; a channel >= 36 is 5 GHz. The channels are those the AIC8800 driver accepts
(`fdrv/layer_abstract/inc/wifi_def.h`): 2.4 GHz 1..13, 5 GHz 36 40 44 48 149 153 157 161 165 (no DFS channels);
anything else is refused with a message. An access point that is already up on another channel is restarted on
the new one. The boot command is `CONFIG_RTT_CMD_2_STR` in the defconfig.

Why the AP was on 2.4 GHz channel 6: `rt_wlan_start_ap()` had `channel = 6` and `band = 2.4 GHz` written into it,
and the AIC glue (`aic8800_softap`) already chooses the band from the channel number. The glue also hard-codes a
20 MHz channel; `AIC_WLAN_AP_BW_40M` (menuconfig, AIC8800 wlan driver, default off) switches it to 40 MHz.

Measured on the real board: `wifi ap ADAS_D133 adas123456 36` restarts the AP, the PC reconnects and reports
band 5 GHz channel 36; a ramp from 6 to 20 Mbit/s had no loss at all (2.4 GHz: loss from 10-14 Mbit/s) while the board's CPU
(`top`) rose from 4 % to 27 %. The defconfig boot command is now `wifi ap ADAS_D133 adas123456 36`; if a 5 GHz start fails,
`wifi ap` falls back to channel 6. `wifi scan` returns error -10 on this firmware (no STA device, only the AP).

(Before that was measured:) What the source does not tell: whether the AIC8800D40L *hardware* has a 5 GHz radio. The SDK's driver is built with
`USE_5G` and treats the D40L as the D80 family (`wifi_port.h`: `CHIP_SELECT_AIC8800D40L` -> `PRODUCT_ID_AIC8800D80`;
only DC and DW have 5 GHz switched off in `rwnx_main.c`), but that is software. Try it:
`wifi scan` on the board lists networks with their channel (a 5 GHz network seen = the radio receives 5 GHz), or start
the AP on channel 36 or 149 and look at the PC (`netsh wlan show interfaces`: band and channel).
Checked: the validation header on the PC (`src/tests/test_wlan_channel.py`), the three changed files and the AIC glue
cross-compiled with the Luban-Lite flags, with and without the 40 MHz option (0 warnings; the 40 MHz object differs).

## PC side

Windows / Linux, no compiler needed:

```
python remote_client.py -i 192.168.169.1 -p 9000 -d log          # over WiFi
python remote_client.py -i 192.168.1.1   -p 9000 -d calib -o D:\pull
```

Linux / WSL, upstream client:

```
make -C ../Project2 client
../Project2/remoteClient -i 192.168.169.1 -p 9000 -d log
```

Files land in `results/<dir>/...` (or `-o`).

## Live dashboard (PC)

`../dashboard/strata-host/` is the web shell of
[Niko1221/Strata](https://github.com/Niko1221/Strata) (`apps/host`, MIT),
imported whole and built with its own toolchain, with a **D133 board** screen
added in Strata's Monitor style (`MonitorMetric` cards, `ReferenceSpark`
charts, `st-table`). It opens on that screen and shows:

* per interface (e0, w0, w1): rx/tx rate, received (line) and sent (second line)
  history, bytes and packets, from the board's stats port 9001;
* forwarded e0 <-> w1 packets/s (`RT_LWIP_STATS`);
* the board-side dataServer counters;
* pulls: throughput history, current file blocks, every file with its SHA-256,
  and the log.

```
cd ../dashboard/strata-host
npm ci && npm run build          # Node >= 24.12 (22 builds with a warning)
npm run serve                    # then open http://127.0.0.1:8791
```

Environment variables: `DATASERVER_HOST` (default 192.168.169.1),
`DATASERVER_PORT` (9000), `DATASERVER_STAT_PORT` (9001), `DASHBOARD_OUT`
(download directory, default `~/Downloads/d133-pull`), `STRATA_PORT` (8791).
The changes to upstream are listed in `../dashboard/strata-host/D133-CHANGES.md`.

![D133 board screen](../dashboard/strata-host/d133_board.png)

The screenshot is the host build of the board code (interfaces `lo`, `eth0`);
on the board the cards are `Ethernet e01` and `WiFi w03`.

The older Flask page (`../dashboard/client_web.py`, MusadiqPasha/file_transfer
adapted to this protocol) still works for pulls without Node:

```
pip install -r ../dashboard/requirements.txt
python ../dashboard/client_web.py          # http://localhost:5002
```

The protocol does not announce how many files a request contains, so file
counters grow as files arrive.

## Hotspot password

The first boot generates a random one and prints it once. To use one you can type:
`dataserver wifipasswd NEW` on the console (8..63 printable characters), then reboot;
or set `CONFIG_DATASERVER_AP_PASSWORD` for boards that have no saved settings yet.
`cat /temp/relay.json` shows what is stored. The web password is separate:
`dataserver passwd NEW`.

## HTTP log (port 8080)

`CONFIG_DATASERVER_HTTP_LOG_LEVEL` (host: `-V`) sets what the web server prints:
0 nothing, 1 errors (default; for example a client the access list turned away),
2 errors and one line per request. At most 10 lines a second are printed; the lines
left out are counted and reported as `http: N log lines suppressed` with the first
line of the next second. Access lines have the query string cut out and never
contain the Authorization header, so a password cannot end up on the serial port.
With `RT_USING_ULOG` the lines go through ulog (errors as `E`, the rest as `I`) and
follow its level filter; without it they go to `rt_kprintf`.

## Test details

The board C code is also built for the host and tested against both clients:

```
make -C src/host                 # dataserver_c + upstream remoteClient
python3 -m unittest discover -s src/tests -v
make -C src/host asan            # then rerun the tests
make -C src/host tsan
```

`test_dashboard.py` also drives the dashboard backend (needs Flask).
`test_dsstat.py` runs the stats endpoint of the host build (counters from
`/proc/net/dev`) and checks that a 300 kB pull shows on `lo` and in the
dataServer counters. `test_strata_d133.py` drives the Strata back end
(`server/d133.mjs`): rate maths with uint32 wrap, reboot and late interfaces,
pulls with SHA-256 checks, busy/bad/missing requests, unreachable board; it
needs Node and `npm run build`, and is skipped otherwise.

Covered: block-size edge cases (0, 1, B-1, B, B+1, B/2, 2B, 7B+3, 250 kB),
nested directories, upstream C++ client and Python client, empty/missing
directories, path traversal, 6 parallel clients through a 3-entry queue,
client disconnect mid-transfer, bad ack, 30 sequential requests.
