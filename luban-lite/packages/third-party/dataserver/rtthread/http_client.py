import argparse
import http.client
import json
import os
import sys
import urllib.parse


def list_dir(host, port, directory="", timeout=10):
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.request("GET", "/api/list?dir=" + urllib.parse.quote(directory, safe=""))
        resp = conn.getresponse()
        body = resp.read()
        if resp.status != 200:
            raise RuntimeError("list %r: HTTP %d" % (directory, resp.status))
        return json.loads(body.decode("utf-8"))
    finally:
        conn.close()


def local_path(out, rel):
    parts = rel.split("/")
    if rel.startswith("/") or "\\" in rel or any(p in ("", ".", "..") for p in parts):
        raise ValueError("refusing path %r" % rel)
    return os.path.join(out, *parts)


def fetch_file(host, port, rel, dest, size, block=65536, timeout=30):
    exists = os.path.exists(dest)
    have = os.path.getsize(dest) if exists else 0
    if have > size:
        have = 0
    if exists and have == size:
        return 0
    headers = {"Range": "bytes=%d-" % have} if have else {}
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.request("GET", "/files/" + urllib.parse.quote(rel, safe="/"), headers=headers)
        resp = conn.getresponse()
        if resp.status == 206 and have:
            mode = "ab"
        elif resp.status == 200:
            mode, have = "wb", 0
        else:
            resp.read()
            raise RuntimeError("%s: HTTP %d" % (rel, resp.status))
        os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
        written = 0
        with open(dest, mode) as f:
            while True:
                chunk = resp.read(block)
                if not chunk:
                    break
                f.write(chunk)
                written += len(chunk)
    finally:
        conn.close()
    if have + written != size:
        raise RuntimeError("%s: got %d of %d bytes" % (rel, have + written, size))
    return written


def pull(host, port, directory, out, log=print):
    listing = list_dir(host, port, directory)
    files = listing["files"]
    total = 0
    for entry in files:
        dest = local_path(out, entry["path"])
        got = fetch_file(host, port, entry["path"], dest, entry["size"])
        total += got
        log("%s  %d bytes%s" % (entry["path"], entry["size"], "" if got else "  (already complete)"))
    return {"files": len(files), "bytes": total, "skipped": listing.get("skipped", 0)}


def main(argv=None):
    ap = argparse.ArgumentParser(description="pull a directory from the dataServer HTTP service")
    ap.add_argument("-i", "--host", required=True)
    ap.add_argument("-p", "--port", type=int, default=8080)
    ap.add_argument("-d", "--dir", default="")
    ap.add_argument("-o", "--out", default=".")
    args = ap.parse_args(argv)
    try:
        res = pull(args.host, args.port, args.dir, args.out)
    except (OSError, RuntimeError, ValueError) as e:
        print("error:", e, file=sys.stderr)
        return 1
    print("done: %(files)d files, %(bytes)d bytes, %(skipped)d skipped" % res)
    return 0


if __name__ == "__main__":
    sys.exit(main())
