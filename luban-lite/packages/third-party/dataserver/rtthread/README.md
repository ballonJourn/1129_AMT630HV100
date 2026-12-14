# dataServer on D133 (RT-Thread port)

A port of [NikosMav/System-Programming-3](https://github.com/NikosMav/System-Programming-3)
(multi-threaded data server + remote client) to the D133 board, used to pull
ADAS data (logs, event clips, calibration) from the board over its WiFi AP or
Ethernet port.

The upstream repository is imported with `git subtree` (full history kept) in
the parent directory. `Project2/` is the upstream C++ code with bug fixes; this
`rtthread/` directory is the C port that runs on the board. The wire protocol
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

## PC2 (phones) get PC1's music through the board

```
phone (hotspot) --> board :8080/music/ --> (Ethernet) --> PC1 :8000 (its music folder)
```

The board does **not** route between the two subnets (`RT_LWIP_IP_FORWARD` is off in the defconfig), so a
phone on the hotspot has no IP path to PC1: it can reach the board and nothing behind it. PC1 needs no
route, no gateway and no open port for the hotspot. What the phone gets is `/music/`:

* **PC1** runs `rtthread/music-server.js` (Node.js 14 or newer, no packages to install):
  `node music-server.js "C:\Users\hcn\Downloads"`. It is read only and serves the music files of that folder
  and its subfolders and nothing else (`.mp3 .flac .wav .m4a .aac .ogg .opus .wma .ape .m3u .lrc`, covers
  `.jpg .png`; change them with `--ext`), so pointing it at the Downloads folder does not expose installers
  or documents. It refuses `..`, dot files, symbolic links and junctions that lead out of the folder, Windows
  device names and alternate data streams, and it answers only the board's address (`--allow`, default
  192.168.1.1; everybody else gets 403), with one `Range` so that players can seek. PC1's firewall should let
  in the board only:
  `New-NetFirewallRule -DisplayName "music from D211" -Direction Inbound -Program (Get-Command node).Source -Protocol TCP -LocalPort 8000 -RemoteAddress 192.168.1.1 -Action Allow`.
  PC1's address is `CONFIG_DATASERVER_PC1_ADDR` (default 192.168.1.2), the port `CONFIG_DATASERVER_PC1_PORT`
  (default 8000, 0 switches the relay off).
* **The phone** opens `http://192.168.169.1:8080/` (it is sent on to `/music/`), picks a file and plays or
  saves it; a player can seek, `Range` is passed on. Mobile data should be off: the hotspot has no internet,
  and some phones then send the page request over mobile data.
* **The board** opens a TCP connection to PC1 for every request, with a 4 s limit to connect and 15 s for
  every read, and hands the answer on while it arrives: nothing is stored. Only `GET` and `HEAD`, only the
  path after `/music/` (no `..`, no backslash, no control character, no empty segment, at most 400
  characters; it is percent-encoded again on the way), only the one address and port, and of the request
  only `Range` goes on. Of the answer only 200, 206, 301 (a path-only `Location` is moved under `/music`),
  304, 404 and 416 pass, with `Content-Type`, `Content-Length`, `Content-Range`, `Accept-Ranges`,
  `Last-Modified` and `ETag`; cookies and `Server` do not. An HTML page from PC1 gets
  `Content-Security-Policy: sandbox`. At most 2 files at the same time (the other 2 of the 4 worker threads
  stay free for the management page); a third gets 503. PC1 not reachable or answering wrongly is a 502.
* **Zones.** A client on the Ethernet subnet (PC1) may use the management routes and `/music/`; a client on
  the hotspot subnet gets `/music/` and a redirect from `/` to it, and 403 on everything else, the
  WebSocket included; a client in neither gets 403. The subnets are the Ethernet address and mask of the
  boot settings and the fixed hotspot subnet. If they cannot be read, every route is closed.
* The management routes still need the login. `/music/` needs none unless `CONFIG_DATASERVER_RELAY_AUTH` is
  on (then every relay request does, downloads too): the hotspot password is the only gate otherwise. Anything
  that carries a rider's data should have it on.
* **Uploads** (`PUT`, `POST`) go the other way, for instance a firmware file for the ADAS module. They are off
  (`CONFIG_DATASERVER_RELAY_UPLOAD_MAX_KB` = 0) until a limit is set. An upload **always** needs the login,
  whatever `RELAY_AUTH` says, must carry `Content-Length` (411 without, 413 above the limit; both answered
  before the body is read), is passed on while it arrives with nothing kept on the board, and only one runs at
  a time (the next gets 503). Each read and write toward PC1 may take 60 s, an upload being followed by PC1
  checking and writing it. PC1's answer comes back as it is (200, 201, 202, 204, 400, 404, 409, 413, 415, 422;
  anything else is a 502). **The signature of a firmware file is for PC1 to check: the board is no trust anchor.**
  An app must log in with a small request first and send the body with the answer to the challenge (as the tests
  do): a server that says 401 and closes cannot be sent a large body before it knows who sends it.
* The statistics port (9001, `dsstat`) follows the same rule: a client that is not on the Ethernet subnet
  has the connection closed without a byte.

PC1's own setup stays small: a static address 192.168.1.2/24 on the cable, **no gateway**.

Before this, the board forwarded IP between the two subnets (`ip.fw` counters, `RT_LWIP_IP_FORWARD`);
that measurement is in the git history. The forwarded-packet counter stays at 0 now.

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
Checked: the validation header on the PC (`tests/test_wlan_channel.py`), the three changed files and the AIC glue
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

## Scripts in memory (Lua, Duktape)

Off by default (`CONFIG_DATASERVER_HTTP_LUA`, `CONFIG_DATASERVER_HTTP_DUKTAPE`). The board is a relay:
no files live on it, and so no script does either. PC1 pushes the script, the board keeps it in RAM,
a reboot forgets it and PC1 pushes it again.

| Request (all need the web login) | What it does |
|---|---|
| `PUT /api/script/NAME.lua` or `NAME.js`, body = the script | stores it (at most 8, 16384 bytes each; replaces a script of the same name) |
| `GET /api/script` | names and sizes, never the text |
| `DELETE /api/script/NAME.lua` | removes it |
| `GET` or `POST /x/NAME.lua` | runs it |

NAME is 1..32 of `A-Z a-z 0-9 _ -`. A script cannot be read back (`GET /api/script/NAME` is a 405), there is
no directory, no `document_root` and no static file, and the only way to run one is `/x/`. Examples from PC1:

```
curl --digest -u admin:PASSWORD -T hello.lua http://192.168.1.1:8080/api/script/hello.lua
curl --digest -u admin:PASSWORD http://192.168.1.1:8080/x/hello.lua
```

* **Response.** A script writes its own response header, as in CivetWeb
  (`mg.write("HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\n")` in Lua, `conn.write(...)` in
  JavaScript). If it fails before it has written anything the answer is a 500.
* **Lua sandbox.** The base, coroutine, table, string, math and utf8 libraries, and of `debug` only
  `traceback` (the server's error handler calls it; without it a syntax error would be an unprotected Lua
  error and the server, which has no panic function, would abort). No `io`, `os`, `package`, `dofile`,
  `loadfile`; only text is loaded (`luaL_loadbufferx` with mode `"t"`), pre-compiled bytecode is refused.
  `liolib.c`, `loslib.c` and `loadlib.c` are not compiled.
* **Stack.** With scripting on, the worker threads get 256 KB instead of 64 KB (`USE_STACK_SIZE`):
  `handle_request` alone has a 17 KB frame. The engines' recursion limits are lowered to fit
  (`LUAI_MAXCCALLS=100`, and in `duk_config.h` the compiler, native call, regexp and JSON limits).
* **Not limited:** the memory a script allocates and the time it runs. Whoever has the web login can run a
  loop that never ends or use up the RAM of the board; the login is the protection.
* **Not done from the CivetWeb list:** CGI (RT-Thread has no `fork`/`exec`), HTTP/2 (needs TLS with ALPN,
  and the build has `NO_SSL`), Lua server pages and anything that reads a script from a file.
* Host builds for the tests: `make dataserver_c_script` (maps server pages with `mmap`) and
  `make dataserver_c_script_nommap` (reads them, like the board).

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

## Tests

The board C code is also built for the host and tested against both clients:

```
make -C rtthread/host                 # dataserver_c + upstream remoteClient
python3 -m unittest discover -s rtthread/tests -v
make -C rtthread/host asan            # then rerun the tests
make -C rtthread/host tsan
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
