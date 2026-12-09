# dataServer HTTP service

The block protocol on port 9000 is unchanged. Beside it, `DATASERVER_HTTP` starts a web server
built from `src/d211adasweb.c` (CivetWeb 1.17) on `DATASERVER_HTTP_PORT` (default 8080).
All paths are below `DATASERVER_ROOT` (default `/data/adas`).

| Request | Answer |
|---|---|
| `GET /api/list?dir=D` | JSON `{"dir","files":[{"path","size","mtime"}],"skipped"}`, recursive, paths relative to the root, sent chunked |
| `GET /files/PATH` | the file; `Range: bytes=a-b`, `a-`, `-n` give 206, an unsatisfiable range gives 416 |
| `HEAD /files/PATH` | headers with ETag and length |
| `GET /api/stats` | web server counters (connections, requests, bytes) |
| `GET /` | index |

Everything else is 404, other methods 405. A name with a control character, a backslash or invalid UTF-8,
a path longer than 383 bytes, or a directory deeper than 8 levels is not listed and counts in `skipped`.
`..` segments are refused (400/404) before the path is joined to the root.

A request with a `Range` header is answered by `dataserver_http.c` itself, because the CivetWeb static
file path answers `bytes=999-5000` on a 1000 byte file with a length it cannot deliver. A `Range` with
several ranges, a malformed one, or an `If-Range` gets the whole file with 200.

## Memory

Each worker thread needs `DATASERVER_HTTP_STACK` bytes (default 65536). `handle_request` alone uses
about 17 KB of stack on x86-64 and the error path adds about 8 KB; 32768 was too small.

## PC client

    python3 http_client.py -i 192.168.169.1 -p 8080 -d log -o D:\pull

Resumes a partial file with a Range request, creates empty files, refuses paths with `..`.

## Tests

    python3 -m unittest discover -s tests -v

`tests/test_http.py` builds `host/dataserver_http_c` (the same `dataserver_http.c` and `d211adasweb.c`
on the host) and checks listing, download, Range, traversal, keep-alive, limits, 8 parallel downloads
and the client. It was also run under AddressSanitizer and UBSan without findings.

Board build, checked as far as possible without the Xuantie toolchain: the seven firmware sources
(`dataserver*.c`, `dsstat.c`, `netmon.c`, `dataserver_civet.c`) were compiled for RV64 (`-march=rv64gc`,
GNU gcc 13) against the RT-Thread headers of this tree, with `rtconfig.h` generated from the D211 defconfig
and the defines `RT_USING_NEWLIB`, `RT_USING_LIBC`, `_POSIX_C_SOURCE=1` that the newlib SConscript adds.
No errors, no new warnings. Every undefined symbol is provided by RT-Thread (dfs_posix, pthreads, SAL,
delay, ctime) or by libc. Size at `-Os`: about 84 KB text for the web server, 14 KB for the rest.

`dataserver_civet.c` adapts `d211adasweb.c` to RT-Thread without editing it, except one line (the
`HAVE_SOCKETPAIR` default, so the loopback fallback is used): `shim/` holds `sys/utsname.h`, `sys/wait.h`,
`grp.h`, `pwd.h`; `uname`, `getnameinfo`, `fchmod`, `sigaction`, `popen`, `setuid` and friends are
replaced by local functions or no-op macros; `struct linger` and the `*_OK` constants are defined.

Not checked: linking and running on the board, and the AP channel code against the aic8800 driver.
`src/third_party` (Lua, Duktape, ...) is not used by the build and can be left out of a firmware tree.
