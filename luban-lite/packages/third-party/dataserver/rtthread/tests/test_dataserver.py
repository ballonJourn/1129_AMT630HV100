#!/usr/bin/env python3
import filecmp
import hashlib
import http.client
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import base64
import urllib.error
import urllib.request
import re

HERE = os.path.dirname(os.path.abspath(__file__))
RTT = os.path.dirname(HERE)
HOST = os.path.join(RTT, "host")
sys.path.insert(0, RTT)

import remote_client

SERVER = os.path.join(HOST, "dataserver_c")
CPP_CLIENT = os.path.join(HOST, "remoteClient")
BLOCK = 512
POOL = 2
QUEUE = 3

def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]

def tree_files(root):
    out = []
    for d, _dirs, files in os.walk(root):
        for f in files:
            out.append(os.path.relpath(os.path.join(d, f), root).replace(os.sep, "/"))
    return sorted(out)

class DataServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (os.path.exists(SERVER) and os.path.exists(CPP_CLIENT)):
            subprocess.check_call(["make", "-C", HOST])
        cls.work = tempfile.mkdtemp(prefix="ds_")
        cls.root = os.path.join(cls.work, "root")
        cls.make_tree(cls.root)
        cls.port = free_port()
        cls.proc = subprocess.Popen(
            [SERVER, "-p", str(cls.port), "-s", str(POOL), "-q", str(QUEUE),
             "-b", str(BLOCK), "-r", cls.root],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        line = cls.proc.stdout.readline()
        if not line.startswith("READY"):
            raise RuntimeError("server did not start: " + cls.proc.stderr.read())

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=10)
        log = cls.proc.stderr.read()
        cls.proc.stdout.close()
        cls.proc.stderr.close()
        shutil.rmtree(cls.work, ignore_errors=True)
        for marker in ("Sanitizer", "runtime error:"):
            if marker in log:
                raise AssertionError("server reported a sanitizer issue:\n" + log)

    @staticmethod
    def make_tree(root):
        def put(rel, n):
            p = os.path.join(root, *rel.split("/"))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p, "wb") as f:
                f.write(os.urandom(n))
        for n in (0, 1, BLOCK - 1, BLOCK, BLOCK + 1, BLOCK // 2, 2 * BLOCK, 7 * BLOCK + 3, 250_000):
            put("log/f_%d.bin" % n, n)
        put("log/2026-11-05/clip_a.bin", 33_333)
        put("log/2026-11-05/deep/er/than/that.bin", 1234)
        put("calib/front/cam0.yaml", 40)
        put("calib/rear/cam1.yaml", 41)
        for i in range(25):
            put("event/burst/e_%02d.bin" % i, 3000 + i)
        os.makedirs(os.path.join(root, "empty"), exist_ok=True)

    def out_dir(self):
        d = tempfile.mkdtemp(prefix="out_", dir=self.work)
        return d

    def assert_same_tree(self, rel, out):
        src = os.path.join(self.root, rel)
        got = os.path.join(out, rel)
        self.assertEqual(tree_files(src), tree_files(got))
        for f in tree_files(src):
            self.assertTrue(filecmp.cmp(os.path.join(src, f), os.path.join(got, f), shallow=False), f)

    def run_cpp(self, directory, cwd, timeout=60):
        return subprocess.run([CPP_CLIENT, "-i", "127.0.0.1", "-p", str(self.port), "-d", directory],
                              cwd=cwd, capture_output=True, text=True, timeout=timeout)

    def test_upstream_cpp_client_edge_sizes(self):
        out = self.out_dir()
        r = self.run_cpp("log", out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assert_same_tree("log", os.path.join(out, "results"))

    def test_python_client_edge_sizes(self):
        out = self.out_dir()
        files = remote_client.fetch("127.0.0.1", self.port, "log", out, verbose=False)
        self.assertEqual(len(files), len(tree_files(os.path.join(self.root, "log"))))
        self.assert_same_tree("log", out)

    def test_python_cli(self):
        out = self.out_dir()
        r = subprocess.run([sys.executable, os.path.join(RTT, "remote_client.py"), "-i", "127.0.0.1",
                            "-p", str(self.port), "-d", "calib", "-o", out, "-q"],
                           capture_output=True, text=True, timeout=30)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("2 files", r.stdout)
        self.assert_same_tree("calib", out)

    def test_subdirectory_request(self):
        out = self.out_dir()
        remote_client.fetch("127.0.0.1", self.port, "log/2026-11-05", out, verbose=False)
        self.assert_same_tree("log/2026-11-05", out)

    def test_block_size_announced(self):
        with socket.create_connection(("127.0.0.1", self.port), timeout=10) as s:
            (block,) = struct.unpack("<i", remote_client.read_data(s, 4))
            self.assertEqual(block, BLOCK)

    def test_empty_and_missing_dirs_return(self):
        for d in ("empty", "does/not/exist"):
            out = self.out_dir()
            t0 = time.time()
            self.assertEqual(remote_client.fetch("127.0.0.1", self.port, d, out, verbose=False), [])
            self.assertLess(time.time() - t0, 5, d)
            r = self.run_cpp(d, out, timeout=10)
            self.assertEqual(r.returncode, 0, d)

    def test_traversal_rejected(self):
        secret = os.path.join(self.work, "secret.txt")
        with open(secret, "w") as f:
            f.write("not for clients")
        for d in ("..", "../root/..", "log/../..", "/../.."):
            out = self.out_dir()
            self.assertEqual(remote_client.fetch("127.0.0.1", self.port, d, out, verbose=False), [], d)
            self.assertEqual(tree_files(out), [], d)

    def test_absolute_request_is_relative_to_root(self):
        out = self.out_dir()
        remote_client.fetch("127.0.0.1", self.port, "/calib", out, verbose=False)
        self.assert_same_tree("calib", out)

    def test_parallel_clients_small_queue(self):
        errors = []

        def job(i):
            try:
                out = os.path.join(self.work, "par_%d" % i)
                if i % 2:
                    r = self.run_cpp("event", self.out_dir_for(out))
                    if r.returncode:
                        errors.append("cpp %d rc %d" % (i, r.returncode))
                    self.assert_same_tree("event", os.path.join(out, "results"))
                else:
                    remote_client.fetch("127.0.0.1", self.port, "event", out, verbose=False)
                    self.assert_same_tree("event", out)
            except Exception as e:
                errors.append("%d: %r" % (i, e))

        threads = [threading.Thread(target=job, args=(i,)) for i in range(6)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(120)
        self.assertEqual(errors, [])

    @staticmethod
    def out_dir_for(path):
        os.makedirs(path, exist_ok=True)
        return path

    def test_client_disconnect_mid_transfer(self):
        s = socket.create_connection(("127.0.0.1", self.port), timeout=10)
        remote_client.read_data(s, 4)
        remote_client.send_data(s, b"log" + b"\x00" * 509)
        remote_client.read_data(s, 512)
        s.close()
        time.sleep(0.5)
        out = self.out_dir()
        remote_client.fetch("127.0.0.1", self.port, "log", out, verbose=False)
        self.assert_same_tree("log", out)
        self.assertIsNone(self.proc.poll(), "server died")

    def test_garbage_ack_closes_only_that_client(self):
        s = socket.create_connection(("127.0.0.1", self.port), timeout=10)
        recv = remote_client.recv_exact(s, 4)
        self.assertEqual(len(recv), 4)
        s.sendall(b"XXXX")
        s.settimeout(5)
        self.assertEqual(s.recv(1), b"")
        s.close()
        out = self.out_dir()
        remote_client.fetch("127.0.0.1", self.port, "calib", out, verbose=False)
        self.assert_same_tree("calib", out)

    def test_many_sequential_requests(self):
        for i in range(30):
            out = self.out_dir()
            remote_client.fetch("127.0.0.1", self.port, "calib", out, verbose=False)
            self.assert_same_tree("calib", out)
        self.assertIsNone(self.proc.poll())


class HttpTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)
        cls.base = tempfile.mkdtemp(prefix="dsh_")
        cls.root = os.path.join(cls.base, "adas")
        for d in ("sub/deep", "empty_dir", "\u65e5\u5fd7"):
            os.makedirs(os.path.join(cls.root, d))
        cls.big = os.urandom(300000)
        cls.files = {
            "a.bin": cls.big,
            "empty.bin": b"",
            "sub/deep/x.log": b"line1\nline2\n",
            "\u65e5\u5fd7/\u4e8b\u4ef6.bin": b"\x00\x01\x02" * 100,
            'we"ird name.txt': b"quoted",
        }
        for rel, data in cls.files.items():
            with open(os.path.join(cls.root, rel), "wb") as f:
                f.write(data)
        with open(os.path.join(cls.base, "secret.txt"), "wb") as f:
            f.write(b"outside the root")
        cls.http_port = free_port()
        cls.proc = subprocess.Popen(
            [SERVER, "-p", str(free_port()), "-r", cls.root, "-H", str(cls.http_port)],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if not cls.proc.stdout.readline().startswith("READY"):
            raise RuntimeError("server did not start: " + cls.proc.stderr.read())
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", cls.http_port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=10)
        log = cls.proc.stderr.read()
        cls.proc.stdout.close()
        cls.proc.stderr.close()
        shutil.rmtree(cls.base, ignore_errors=True)
        for marker in ("Sanitizer", "runtime error:"):
            if marker in log:
                raise AssertionError("server reported a sanitizer issue:\n" + log)

    def req(self, method, path, headers=None, conn=None):
        c = conn or http.client.HTTPConnection("127.0.0.1", self.http_port, timeout=10)
        c.request(method, path, headers=headers or {})
        r = c.getresponse()
        body = r.read()
        if conn is None:
            c.close()
        return r, body

    def test_index(self):
        r, body = self.req("GET", "/api")
        self.assertEqual(r.status, 200)
        self.assertIn("files", json.loads(body))

    def test_list_recursive_matches_disk(self):
        r, body = self.req("GET", "/api/list?dir=")
        self.assertEqual(r.status, 200)
        data = json.loads(body.decode("utf-8"))
        self.assertEqual({e["path"]: e["size"] for e in data["files"]},
                         {k: len(v) for k, v in self.files.items()})
        self.assertEqual(data["skipped"], 0)

    def test_list_subdirectory_and_missing(self):
        r, body = self.req("GET", "/api/list?dir=sub")
        self.assertEqual([e["path"] for e in json.loads(body)["files"]], ["sub/deep/x.log"])
        r, body = self.req("GET", "/api/list?dir=empty_dir")
        self.assertEqual((r.status, json.loads(body)["files"]), (200, []))
        for q in ("nope", "a.bin"):
            r, _ = self.req("GET", "/api/list?dir=" + q)
            self.assertEqual(r.status, 404, q)

    def test_list_rejects_traversal(self):
        for q in ("..", "../", "sub/../..", "%2e%2e", "sub/%2e%2e/%2e%2e", "/../", "sub\\x"):
            r, body = self.req("GET", "/api/list?dir=" + q)
            self.assertIn(r.status, (400, 404), q)
            self.assertNotIn(b"secret", body)

    def test_download_full_unicode_empty(self):
        r, body = self.req("GET", "/files/a.bin")
        self.assertEqual((r.status, body), (200, self.big))
        self.assertEqual(int(r.getheader("Content-Length")), len(self.big))
        r, body = self.req("GET", "/files/%E6%97%A5%E5%BF%97/%E4%BA%8B%E4%BB%B6.bin")
        self.assertEqual((r.status, body), (200, b"\x00\x01\x02" * 100))
        r, body = self.req("GET", "/files/we%22ird%20name.txt")
        self.assertEqual((r.status, body), (200, b"quoted"))
        r, body = self.req("GET", "/files/empty.bin")
        self.assertEqual((r.status, body), (200, b""))

    def test_range_requests(self):
        n = len(self.big)
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=1000-1999"})
        self.assertEqual((r.status, body), (206, self.big[1000:2000]))
        self.assertEqual(r.getheader("Content-Range"), "bytes 1000-1999/%d" % n)
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=%d-" % (n - 10)})
        self.assertEqual((r.status, body), (206, self.big[-10:]))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=-25"})
        self.assertEqual((r.status, body), (206, self.big[-25:]))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=299990-999999"})
        self.assertEqual((r.status, body), (206, self.big[299990:]))
        self.assertEqual(int(r.getheader("Content-Length")), len(body))
        for h in ({"Range": "bytes=5-2"}, {"Range": "bytes=0-1,5-9"},
                  {"Range": "bytes=10-19", "If-Range": '"nomatch"'}):
            r, body = self.req("GET", "/files/a.bin", h)
            self.assertEqual((r.status, body), (200, self.big), h)
        r, _ = self.req("GET", "/files/a.bin", {"Range": "bytes=%d-" % n})
        self.assertEqual(r.status, 416)
        self.assertEqual(r.getheader("Content-Range"), "bytes */%d" % n)
        r, _ = self.req("GET", "/files/empty.bin", {"Range": "bytes=0-"})
        self.assertEqual(r.status, 416)

    def test_head(self):
        r, body = self.req("HEAD", "/files/a.bin")
        self.assertEqual((r.status, body), (200, b""))
        self.assertEqual(int(r.getheader("Content-Length")), len(self.big))

    def test_unknown_routes_and_methods(self):
        for path in ("/files/nope.bin", "/files/sub", "/files/", "/files", "/etc/passwd", "/index.html"):
            r, body = self.req("GET", path)
            self.assertEqual(r.status, 404, path)
            self.assertNotIn(b"root:", body)
        for m, path in (("POST", "/files/a.bin"), ("DELETE", "/files/a.bin"), ("POST", "/api/list?dir=")):
            r, _ = self.req(m, path)
            self.assertEqual(r.status, 405, (m, path))

    def test_download_rejects_traversal(self):
        for path in ("/files/../secret.txt", "/files/sub/../../secret.txt", "/files/%2e%2e/secret.txt",
                     "/files/%2e%2e%2fsecret.txt", "/files/..%2fsecret.txt", "/files/sub/..%5c..%5csecret.txt",
                     "/files/./a.bin/../../secret.txt", "//files/../secret.txt"):
            r, body = self.req("GET", path)
            self.assertNotEqual(body, b"outside the root", path)
            self.assertIn(r.status, (301, 400, 403, 404), path)

    def test_keep_alive_after_chunked_list(self):
        c = http.client.HTTPConnection("127.0.0.1", self.http_port, timeout=10)
        try:
            for _ in range(3):
                r, body = self.req("GET", "/api/list?dir=", conn=c)
                self.assertEqual(r.status, 200)
                json.loads(body)
                r, body = self.req("GET", "/files/sub/deep/x.log", conn=c)
                self.assertEqual(body, b"line1\nline2\n")
        finally:
            c.close()

    def test_netmon_endpoint(self):
        r, body = self.req("GET", "/api/netmon")
        self.assertEqual(r.status, 200)
        self.assertIn("v", json.loads(body))

    def test_stats(self):
        r, body = self.req("GET", "/api/stats")
        self.assertEqual(r.status, 200)
        data = json.loads(body)
        self.assertEqual(set(data), {"dataserver", "http", "rate"})
        self.assertIn("files_sent", data["dataserver"])

    def test_parallel_downloads(self):
        want = hashlib.sha256(self.big).hexdigest()
        results = []

        def worker():
            r, body = self.req("GET", "/files/a.bin")
            results.append((r.status, hashlib.sha256(body).hexdigest()))

        threads = [threading.Thread(target=worker) for _ in range(8)]
        for th in threads:
            th.start()
        for th in threads:
            th.join(30)
        self.assertEqual(results, [(200, want)] * 8)

    def test_deep_tree_and_bad_names_are_skipped_and_counted(self):
        base = tempfile.mkdtemp(prefix="dsh_lim_")
        try:
            deep = os.path.join(base, *["d"] * 10)
            os.makedirs(deep)
            for name, data in ((os.path.join(deep, "too_deep.bin"), b"x"),
                               (os.path.join(base, "ok.bin"), b"ok"),
                               (os.path.join(base, "bad\\name.bin"), b"x"),
                               (os.path.join(os.fsencode(base), b"latin\xe9.bin"), b"x")):
                with open(name, "wb") as f:
                    f.write(data)
            port = free_port()
            p = subprocess.Popen([SERVER, "-p", str(free_port()), "-r", base, "-H", str(port)],
                                 stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
            try:
                p.stdout.readline()
                time.sleep(0.2)
                c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
                c.request("GET", "/api/list?dir=")
                data = json.loads(c.getresponse().read())
                c.close()
                self.assertEqual([e["path"] for e in data["files"]], ["ok.bin"])
                self.assertGreaterEqual(data["skipped"], 3)
            finally:
                p.terminate()
                p.wait(5)
                p.stdout.close()
        finally:
            shutil.rmtree(base, ignore_errors=True)

    def test_busy_http_port_does_not_stop_the_block_protocol(self):
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        s.listen(1)
        base = tempfile.mkdtemp(prefix="dsh_busy_")
        try:
            p = subprocess.Popen([SERVER, "-p", str(free_port()), "-r", base, "-H", str(s.getsockname()[1])],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            try:
                self.assertTrue(p.stdout.readline().startswith("READY"))
            finally:
                p.terminate()
                p.wait(5)
                err = p.stderr.read()
                p.stdout.close()
                p.stderr.close()
            self.assertIn("not started", err)
            self.assertIn("http not started:", err)
        finally:
            s.close()
            shutil.rmtree(base, ignore_errors=True)


class HttpRelayTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)
        cls.base = tempfile.mkdtemp(prefix="dsr_")
        cls.root = os.path.join(cls.base, "adas")
        os.makedirs(cls.root)
        with open(os.path.join(cls.root, "secret.bin"), "wb") as f:
            f.write(b"must not be served")
        cls.http_port = free_port()
        cls.stat_port = free_port()
        cls.proc = subprocess.Popen(
            [SERVER, "-p", str(free_port()), "-r", cls.root, "-H", str(cls.http_port),
             "-S", str(cls.stat_port), "-L", "-R"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if not cls.proc.stdout.readline().startswith("READY"):
            raise RuntimeError("server did not start: " + cls.proc.stderr.read())
        for port in (cls.http_port, cls.stat_port):
            for _ in range(50):
                try:
                    socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                    break
                except OSError:
                    time.sleep(0.1)

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=10)
        log = cls.proc.stderr.read()
        cls.proc.stdout.close()
        cls.proc.stderr.close()
        shutil.rmtree(cls.base, ignore_errors=True)
        for marker in ("Sanitizer", "runtime error:"):
            if marker in log:
                raise AssertionError("server reported a sanitizer issue:\n" + log)

    def get(self, path):
        c = http.client.HTTPConnection("127.0.0.1", self.http_port, timeout=10)
        c.request("GET", path)
        r = c.getresponse()
        body = r.read()
        c.close()
        return r, body

    def test_index_says_relay_and_lists_no_file_routes(self):
        r, body = self.get("/api")
        self.assertEqual(r.status, 200)
        data = json.loads(body)
        self.assertEqual(data["mode"], "relay")
        self.assertNotIn("files", data)
        self.assertNotIn("list", data)

    def test_file_routes_do_not_exist(self):
        for path in ("/api/list?dir=", "/files/secret.bin", "/files/", "/secret.bin"):
            r, body = self.get(path)
            self.assertEqual(r.status, 404, path)
            self.assertNotIn(b"must not be served", body)

    def test_stats_has_zero_file_server_counters(self):
        r, body = self.get("/api/stats")
        self.assertEqual(r.status, 200)
        data = json.loads(body)
        self.assertEqual(set(data), {"dataserver", "http", "rate"})
        self.assertEqual(data["dataserver"]["files_sent"], 0)
        self.assertEqual(data["dataserver"]["bytes_sent"], 0)

    def test_netmon_matches_the_stats_port(self):
        r, body = self.get("/api/netmon")
        self.assertEqual(r.status, 200)
        web = json.loads(body)
        with socket.create_connection(("127.0.0.1", self.stat_port), timeout=5) as s:
            raw = b""
            while not raw.endswith(b"\n"):
                chunk = s.recv(4096)
                if not chunk:
                    break
                raw += chunk
        port = json.loads(raw)
        self.assertEqual(set(web), set(port))
        self.assertEqual(web["v"], port["v"])
        self.assertGreater(len(web.get("ifs", web.get("interfaces", []))), 0)


class HeapAlignmentTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c_misalign"], stdout=subprocess.DEVNULL)
        cls.binary = os.path.join(HOST, "dataserver_c_misalign")

    def serve(self, args, root, client):
        proc = subprocess.Popen([self.binary] + args, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)
        try:
            self.assertTrue(proc.stdout.readline().startswith("READY"))
            time.sleep(0.5)
            client()
        finally:
            proc.terminate()
            proc.wait(timeout=10)
        err = proc.stderr.read()
        proc.stdout.close()
        proc.stderr.close()
        self.assertNotIn("misaligned", err)
        self.assertNotIn("runtime error", err)

    def test_relay_mode_on_a_heap_aligned_to_four_bytes(self):
        base = tempfile.mkdtemp(prefix="dsa_")
        hp, sp = free_port(), free_port()

        def client():
            for path in ("/", "/api/stats", "/api/netmon"):
                c = http.client.HTTPConnection("127.0.0.1", hp, timeout=10)
                c.request("GET", path)
                self.assertEqual(c.getresponse().status, 200, path)
                c.close()

        try:
            self.serve(["-p", str(free_port()), "-r", base, "-H", str(hp), "-S", str(sp), "-L", "-R"],
                       base, client)
        finally:
            shutil.rmtree(base, ignore_errors=True)

    def test_file_server_on_a_heap_aligned_to_four_bytes(self):
        base = tempfile.mkdtemp(prefix="dsa_")
        os.makedirs(os.path.join(base, "sub"))
        for rel, n in (("a.bin", 70000), ("sub/b.bin", 5000)):
            with open(os.path.join(base, *rel.split("/")), "wb") as f:
                f.write(os.urandom(n))
        port, hp = free_port(), free_port()

        def client():
            out = tempfile.mkdtemp(prefix="dsa_out_")
            try:
                remote_client.fetch("127.0.0.1", port, "", out, verbose=False)
                self.assertEqual(tree_files(out), ["a.bin", "sub/b.bin"])
            finally:
                shutil.rmtree(out, ignore_errors=True)
            c = http.client.HTTPConnection("127.0.0.1", hp, timeout=10)
            c.request("GET", "/files/a.bin")
            r = c.getresponse()
            self.assertEqual((r.status, len(r.read())), (200, 70000))
            c.close()

        try:
            self.serve(["-p", str(port), "-r", base, "-H", str(hp)], base, client)
        finally:
            shutil.rmtree(base, ignore_errors=True)


class HttpAclTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def serve(self, acl):
        base = tempfile.mkdtemp(prefix="dsacl_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-R"]
        if acl is not None:
            args += ["-A", acl]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            proc.terminate()
            proc.wait(timeout=10)
            proc.stdout.close()
            proc.stderr.close()

        self.addCleanup(stop)
        return port, proc

    def get(self, port, path="/"):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        try:
            c.request("GET", path)
            r = c.getresponse()
            r.read()
            return r.status
        finally:
            c.close()

    def test_listed_network_is_served(self):
        port, _ = self.serve("-0.0.0.0/0,+127.0.0.0/8")
        self.assertEqual(self.get(port), 200)

    def test_other_networks_are_refused(self):
        port, _ = self.serve("-0.0.0.0/0,+192.0.2.0/24")
        with self.assertRaises((http.client.HTTPException, OSError)):
            self.get(port)

    def test_a_later_rule_for_another_host_does_not_block_this_one(self):
        port, _ = self.serve("-0.0.0.0/0,+127.0.0.0/8,-127.0.0.2/32")
        self.assertEqual(self.get(port), 200)

    def test_no_acl_admits_everyone(self):
        port, _ = self.serve(None)
        self.assertEqual(self.get(port), 200)
        self.assertEqual(self.get(port, "/api/stats"), 200)


class HttpAuthTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def serve(self, extra=()):
        base = tempfile.mkdtemp(prefix="dsau_")
        self.addCleanup(shutil.rmtree, base, True)
        self.passwd = os.path.join(base, "passwd")
        port = free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-R"] + list(extra)
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            proc.terminate()
            proc.wait(timeout=10)
            proc.stdout.close()
            proc.stderr.close()

        self.addCleanup(stop)
        return port, proc

    def fetch(self, port, path, user=None, password=None, body=None, ctype="application/json"):
        url = "http://127.0.0.1:%d%s" % (port, path)
        handlers = []
        if user is not None:
            mgr = urllib.request.HTTPPasswordMgrWithDefaultRealm()
            mgr.add_password(None, url, user, password)
            handlers.append(urllib.request.HTTPDigestAuthHandler(mgr))
        opener = urllib.request.build_opener(*handlers)
        headers = {"Content-Type": ctype} if body is not None else {}
        data = body.encode() if isinstance(body, str) else body
        req = urllib.request.Request(url, data=data, headers=headers)
        try:
            with opener.open(req, timeout=5) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def bad_attempt(self, port, user="admin"):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        c.request("GET", "/api/auth")
        r = c.getresponse()
        r.read()
        nonce = re.search(r'nonce="([^"]+)"', r.getheader("WWW-Authenticate", "")).group(1)
        c.close()
        auth = ('Digest username="%s", realm="d211-relay", nonce="%s", uri="/api/auth", '
                'qop=auth, nc=00000001, cnonce="abc", response="%s"' % (user, nonce, "0" * 32))
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        c.request("GET", "/api/auth", headers={"Authorization": auth})
        r = c.getresponse()
        r.read()
        c.close()
        return r.status

    def test_the_login_route_asks_for_credentials(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        c.request("GET", "/api/auth")
        r = c.getresponse()
        r.read()
        c.close()
        self.assertEqual(r.status, 401)
        self.assertTrue(r.getheader("WWW-Authenticate", "").startswith("Digest"))

    def test_correct_credentials_are_accepted(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        status, body = self.fetch(port, "/api/auth", "admin", "secret-pass-1")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {"user": "admin"})

    def test_a_wrong_password_is_refused(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        self.assertEqual(self.bad_attempt(port, "admin"), 401)
        self.assertEqual(self.bad_attempt(port, "root"), 401)
        self.assertEqual(self.fetch(port, "/api/auth", "admin", "secret-pass-1")[0], 200)

    def test_without_a_login_file_the_protected_routes_stay_closed(self):
        port, _ = self.serve()
        self.assertEqual(self.fetch(port, "/api/auth", "admin", "anything")[0], 503)
        self.assertEqual(self.fetch(port, "/api/password", "admin", "anything", '{"password":"abcdefgh1"}')[0], 503)

    def test_the_first_start_creates_and_logs_a_password(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        passwd = os.path.join(base, "passwd")
        port, proc = self.serve(["-P", passwd])
        line = proc.stderr.readline()
        m = re.search(r"password: (\S+)", line)
        self.assertIsNotNone(m, line)
        password = m.group(1)
        self.assertEqual(len(password), 12)
        self.assertTrue(os.path.exists(passwd))
        self.assertEqual(self.fetch(port, "/api/auth", "admin", password)[0], 200)

    def test_the_password_can_be_changed(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        status, body = self.fetch(port, "/api/password", "admin", "secret-pass-1", '{"password":"another-pass-2"}')
        self.assertEqual((status, json.loads(body)), (200, {"ok": True}))
        self.assertEqual(self.fetch(port, "/api/auth", "admin", "another-pass-2")[0], 200)
        self.assertIn(self.fetch(port, "/api/auth", "admin", "secret-pass-1")[0], (401, 429))

    def test_bad_password_requests_are_rejected(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        creds = ("admin", "secret-pass-1")
        for body in ('{"password":"short"}', '{"password":"has:colon-1234"}', '{"password":"x y z 12345"}',
                     '{"password":"abcdefgh1"', '{"password":"abcdefgh1"} trailing', '[]', '',
                     '{"password":"abcdefgh1","password":"abcdefgh2"}', '{"other":"abcdefgh1"}',
                     '{"password":"abc\\u0041defgh"}'):
            self.assertEqual(self.fetch(port, "/api/password", *creds, body)[0], 400, body)
        self.assertEqual(self.fetch(port, "/api/password", *creds, '{"password":"abcdefgh1"}', "text/plain")[0], 415)
        self.assertEqual(self.fetch(port, "/api/auth", *creds)[0], 200)

    def test_malformed_bodies_never_crash_the_server(self):
        import random
        rnd = random.Random(20261209)
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, proc = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        seeds = ['{"password":"abc"}', '{"password":"a\\"b"}', '{ "a" : 1 , "b" : -2 }', '{}', '{"password":""}']
        alphabet = '{}[]":,\\ -0123456789abcxyz\r\n\t\x00\x7f\xc3\xa9'
        for _ in range(250):
            body = list(rnd.choice(seeds))
            for _ in range(rnd.randint(0, 4)):
                op = rnd.choice(("ins", "del", "rep"))
                pos = rnd.randrange(len(body) + 1)
                if op == "ins":
                    body.insert(pos, rnd.choice(alphabet))
                elif body and op == "del":
                    del body[min(pos, len(body) - 1)]
                elif body:
                    body[min(pos, len(body) - 1)] = rnd.choice(alphabet)
            if rnd.random() < 0.1:
                body = list("{" + '"k":"' + "x" * rnd.randint(90, 400) + '"}')
            status, _ = self.fetch(port, "/api/password", "admin", "secret-pass-1", "".join(body).encode("latin-1"))
            self.assertEqual(status, 400, "".join(body))
        self.assertIsNone(proc.poll())
        self.assertEqual(self.fetch(port, "/api/auth", "admin", "secret-pass-1")[0], 200)

    def test_guessing_is_throttled(self):
        base = tempfile.mkdtemp(prefix="dsau_pw_")
        self.addCleanup(shutil.rmtree, base, True)
        port, _ = self.serve(["-P", os.path.join(base, "passwd"), "-W", "secret-pass-1"])
        statuses = []
        for _ in range(7):
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
            c.request("GET", "/api/auth")
            r = c.getresponse()
            r.read()
            challenge = r.getheader("WWW-Authenticate", "")
            if r.status == 401:
                nonce = re.search(r'nonce="([^"]+)"', challenge).group(1)
                auth = ('Digest username="admin", realm="d211-relay", nonce="%s", uri="/api/auth", '
                        'qop=auth, nc=00000001, cnonce="abc", response="%s"' % (nonce, "0" * 32))
                c.close()
                c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
                c.request("GET", "/api/auth", headers={"Authorization": auth})
                r = c.getresponse()
                r.read()
            statuses.append(r.status)
            c.close()
        self.assertEqual(statuses[:4], [401, 401, 401, 401])
        self.assertIn(429, statuses)
        status, _ = self.fetch(port, "/api/auth", "admin", "secret-pass-1")
        self.assertEqual(status, 429)


class HttpLiveTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def serve(self, threads=3):
        base = tempfile.mkdtemp(prefix="dslv_")
        self.addCleanup(shutil.rmtree, base, True)
        port, sport = free_port(), free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-S", str(sport), "-L", "-R",
                "-T", str(threads)]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for p in (port, sport):
            for _ in range(50):
                try:
                    socket.create_connection(("127.0.0.1", p), timeout=0.2).close()
                    break
                except OSError:
                    time.sleep(0.1)

        def stop():
            proc.terminate()
            proc.wait(timeout=10)
            proc.stdout.close()
            proc.stderr.close()

        self.addCleanup(stop)
        return port

    def ws_open(self, port, origin=None):
        s = socket.create_connection(("127.0.0.1", port), timeout=5)
        key = base64.b64encode(os.urandom(16)).decode()
        req = ("GET /ws/netmon HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\n"
               "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n" % (port, key))
        if origin is not None:
            req += "Origin: %s\r\n" % origin
        s.sendall((req + "\r\n").encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = s.recv(1)
            if not chunk:
                break
            head += chunk
        m = re.search(rb"\b(\d{3})\b", head)
        status = int(m.group(1)) if m else 0
        return s, status

    def ws_frame(self, s):
        def exact(n):
            data = b""
            while len(data) < n:
                chunk = s.recv(n - len(data))
                if not chunk:
                    raise ConnectionError("closed")
                data += chunk
            return data
        b0, b1 = exact(2)
        length = b1 & 0x7F
        if length == 126:
            length = struct.unpack(">H", exact(2))[0]
        elif length == 127:
            length = struct.unpack(">Q", exact(8))[0]
        return b0 & 0x0F, exact(length)

    def test_a_frame_arrives_at_once_and_then_every_second(self):
        port = self.serve()
        s, status = self.ws_open(port)
        self.addCleanup(s.close)
        self.assertEqual(status, 101)
        t0 = time.time()
        op, payload = self.ws_frame(s)
        first = time.time() - t0
        self.assertEqual(op, 1)
        self.assertLess(first, 0.8)
        data = json.loads(payload)
        self.assertEqual(data["cpu"], -1)
        self.assertEqual(data["netmon"]["v"], 1)
        self.assertGreater(len(data["netmon"].get("ifs", data["netmon"].get("interfaces", []))), 0)
        t1 = time.time()
        op, payload = self.ws_frame(s)
        gap = time.time() - t1
        self.assertGreater(gap, 0.5)
        self.assertLess(gap, 2.0)
        self.assertGreater(json.loads(payload)["t"], data["t"])

    def test_a_page_from_another_origin_cannot_listen(self):
        port = self.serve()
        s, status = self.ws_open(port, "http://evil.example")
        s.close()
        self.assertNotEqual(status, 101)
        s, status = self.ws_open(port, "http://127.0.0.1:%d" % port)
        s.close()
        self.assertEqual(status, 101)

    def test_clients_are_limited_and_the_slot_is_freed_when_one_leaves(self):
        port = self.serve(threads=2)
        a, status = self.ws_open(port)
        self.addCleanup(a.close)
        self.assertEqual(status, 101)
        b, status = self.ws_open(port)
        b.close()
        self.assertNotEqual(status, 101)
        a.close()
        deadline = time.time() + 5
        status = 0
        while time.time() < deadline and status != 101:
            c, status = self.ws_open(port)
            c.close()
            if status != 101:
                time.sleep(0.2)
        self.assertEqual(status, 101)

    def test_ordinary_requests_are_served_while_a_dashboard_is_open(self):
        port = self.serve(threads=3)
        s, status = self.ws_open(port)
        self.addCleanup(s.close)
        self.assertEqual(status, 101)
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        c.request("GET", "/api/netmon")
        r = c.getresponse()
        r.read()
        c.close()
        self.assertEqual(r.status, 200)

    def test_one_thread_means_no_live_page(self):
        port = self.serve(threads=1)
        s, status = self.ws_open(port)
        s.close()
        self.assertNotEqual(status, 101)


class RatePolicerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def serve(self, mbit, pps):
        base = tempfile.mkdtemp(prefix="dsrt_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-R", "-M", str(mbit), "-F", str(pps)]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            proc.terminate()
            proc.wait(timeout=10)
            proc.stdout.close()
            proc.stderr.close()

        self.addCleanup(stop)
        return port

    def rate(self, port):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
        c.request("GET", "/api/stats")
        data = json.loads(c.getresponse().read())["rate"]
        c.close()
        return data

    def measure(self, port, seconds=3.0):
        a = self.rate(port)
        t0 = time.time()
        time.sleep(seconds)
        b = self.rate(port)
        dt = time.time() - t0
        return (b["passed_bytes"] - a["passed_bytes"]) * 8 / dt / 1e6, b["dropped_packets"] - a["dropped_packets"], b

    def test_forwarded_traffic_is_held_to_the_limit(self):
        port = self.serve(6, 2000)
        passed, dropped, state = self.measure(port)
        self.assertEqual(state["limit_mbit"], 6)
        self.assertGreater(passed, 6 * 0.7)
        self.assertLess(passed, 6 * 1.3)
        self.assertGreater(dropped, 0)

    def test_below_the_limit_nothing_is_dropped(self):
        port = self.serve(50, 2000)
        passed, dropped, _ = self.measure(port, 2.0)
        self.assertEqual(dropped, 0)
        self.assertGreater(passed, 20)

    def test_zero_means_no_limit(self):
        port = self.serve(0, 2000)
        passed, dropped, state = self.measure(port, 2.0)
        self.assertEqual((dropped, state["limit_mbit"]), (0, 0))
        self.assertGreater(passed, 20)


class HttpConfigTest(unittest.TestCase):
    PASS = "secret-pass-1"

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def serve(self, base=None, extra=()):
        if base is None:
            base = tempfile.mkdtemp(prefix="dscf_")
            self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-R",
                "-P", os.path.join(base, "passwd"), "-W", self.PASS,
                "-C", os.path.join(base, "relay.json")] + list(extra)
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)
            proc.stdout.close()
            proc.stderr.close()

        self.addCleanup(stop)
        return port, proc, base

    def call(self, port, path, body=None, login=True, ctype="application/json"):
        url = "http://127.0.0.1:%d%s" % (port, path)
        handlers = []
        if login:
            mgr = urllib.request.HTTPPasswordMgrWithDefaultRealm()
            mgr.add_password(None, url, "admin", self.PASS)
            handlers.append(urllib.request.HTTPDigestAuthHandler(mgr))
        data = body.encode() if isinstance(body, str) else body
        req = urllib.request.Request(url, data=data, headers={"Content-Type": ctype} if data is not None else {})
        try:
            with urllib.request.build_opener(*handlers).open(req, timeout=5) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def current(self, port):
        status, body = self.call(port, "/api/config")
        self.assertEqual(status, 200)
        return json.loads(body)

    def test_everything_needs_a_login(self):
        port, _, _ = self.serve()
        for path, body in (("/api/config", None), ("/api/config", '{"rate_mbit":5}'), ("/api/reboot", "{}")):
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
            c.request("POST" if body else "GET", path, body=body, headers={"Content-Type": "application/json"})
            r = c.getresponse()
            r.read()
            c.close()
            self.assertEqual(r.status, 401, path)

    def test_first_start_has_defaults_and_never_shows_the_password(self):
        port, proc, base = self.serve()
        line = proc.stderr.readline() + proc.stderr.readline()
        m = re.search(r"hotspot password generated: (\S+)", line)
        self.assertIsNotNone(m, line)
        cfg = self.current(port)
        self.assertEqual(cfg, {"ssid": "ADAS_HOST", "channel": 0, "rate_mbit": 0, "eth_ip": "192.168.1.1",
                               "eth_mask": "255.255.255.0", "ap_ip": "192.168.169.1", "password_set": True,
                               "reboot_required": False})
        saved = json.load(open(os.path.join(base, "relay.json")))
        self.assertEqual(saved["password"], m.group(1))
        self.assertEqual(len(saved["password"]), 12)

    def test_changes_are_saved_and_say_whether_a_reboot_is_needed(self):
        port, _, base = self.serve()
        status, body = self.call(port, "/api/config", '{"ssid":"My Relay","channel":36,"rate_mbit":10}')
        self.assertEqual(status, 200)
        cfg = self.current(port)
        self.assertEqual((cfg["ssid"], cfg["channel"], cfg["rate_mbit"], cfg["reboot_required"]),
                         ("My Relay", 36, 10, True))
        saved = json.load(open(os.path.join(base, "relay.json")))
        self.assertEqual((saved["ssid"], saved["channel"], saved["rate_mbit"]), ("My Relay", 36, 10))

    def test_the_rate_limit_applies_at_once_without_a_reboot(self):
        port, _, _ = self.serve()
        status, _ = self.call(port, "/api/config", '{"rate_mbit":8}')
        self.assertEqual(status, 200)
        self.assertFalse(self.current(port)["reboot_required"])
        status, body = self.call(port, "/api/stats", login=False)
        self.assertEqual(json.loads(body)["rate"]["limit_mbit"], 8)

    def test_settings_survive_a_restart_and_the_password_is_kept(self):
        port, proc, base = self.serve()
        self.call(port, "/api/config", '{"ssid":"Kept","channel":6,"rate_mbit":3,"eth_ip":"10.20.30.1","eth_mask":"255.255.255.0"}')
        first = json.load(open(os.path.join(base, "relay.json")))
        proc.terminate()
        proc.wait(timeout=10)
        port2, proc2, _ = self.serve(base)
        cfg = self.current(port2)
        self.assertEqual((cfg["ssid"], cfg["channel"], cfg["rate_mbit"], cfg["eth_ip"], cfg["reboot_required"]),
                         ("Kept", 6, 3, "10.20.30.1", False))
        self.assertEqual(json.load(open(os.path.join(base, "relay.json")))["password"], first["password"])
        proc2.terminate()
        proc2.wait(timeout=10)
        self.assertNotIn("password generated", proc2.stderr.read())

    def test_bad_values_change_nothing(self):
        port, _, base = self.serve()
        before = self.current(port)
        saved = open(os.path.join(base, "relay.json")).read()
        bad = ['{"ssid":""}', '{"ssid":"%s"}' % ("a" * 33), '{"ssid":"say \\"hi\\""}', '{"ssid":" lead"}',
               '{"password":"short"}', '{"password":"has space 123"}', '{"channel":15}', '{"channel":200}',
               '{"channel":-1}', '{"rate_mbit":1001}', '{"rate_mbit":-5}', '{"rate_mbit":"x"}',
               '{"eth_ip":"300.1.1.1"}', '{"eth_ip":"127.0.0.1"}', '{"eth_ip":"224.0.0.1"}', '{"eth_ip":"01.2.3.4"}',
               '{"eth_ip":"192.168.1.0"}', '{"eth_ip":"192.168.1.255"}', '{"eth_ip":"1.2.3"}',
               '{"eth_mask":"255.0.255.0"}', '{"eth_mask":"0.0.0.0"}', '{"eth_mask":"255.255.255.255"}',
               '{"unknown":1}', '{"ssid":"ok","ssid":"dup"}', '{"ssid":"fine","rate_mbit":99999}', '[]', '']
        for body in bad:
            self.assertEqual(self.call(port, "/api/config", body)[0], 400, body)
        self.assertEqual(self.call(port, "/api/config", '{"rate_mbit":5}', ctype="text/plain")[0], 415)
        self.assertEqual(self.current(port), before)
        self.assertEqual(open(os.path.join(base, "relay.json")).read(), saved)

    def test_the_ethernet_network_may_not_overlap_the_hotspot_network(self):
        port, _, _ = self.serve()
        for body in ('{"eth_ip":"192.168.169.5"}', '{"eth_ip":"192.168.0.1","eth_mask":"255.255.0.0"}',
                     '{"eth_ip":"192.168.169.1","eth_mask":"255.255.255.0"}'):
            self.assertEqual(self.call(port, "/api/config", body)[0], 400, body)
        self.assertEqual(self.call(port, "/api/config", '{"eth_ip":"172.16.5.1","eth_mask":"255.255.0.0"}')[0], 200)

    def test_a_lost_main_file_is_restored_from_the_temporary_one(self):
        base = tempfile.mkdtemp(prefix="dscf_")
        self.addCleanup(shutil.rmtree, base, True)
        with open(os.path.join(base, "relay.json.tmp"), "w") as f:
            f.write('{"ssid":"FromTmp","password":"tmp-password-1","channel":11,"rate_mbit":2,'
                    '"eth_ip":"192.168.1.1","eth_mask":"255.255.255.0"}')
        port, _, _ = self.serve(base)
        cfg = self.current(port)
        self.assertEqual((cfg["ssid"], cfg["channel"], cfg["rate_mbit"]), ("FromTmp", 11, 2))
        self.assertTrue(os.path.exists(os.path.join(base, "relay.json")))

    def test_a_corrupt_file_is_set_aside_and_the_defaults_are_used(self):
        base = tempfile.mkdtemp(prefix="dscf_")
        self.addCleanup(shutil.rmtree, base, True)
        with open(os.path.join(base, "relay.json"), "w") as f:
            f.write('{"ssid": broken')
        port, _, _ = self.serve(base)
        self.assertEqual(self.current(port)["ssid"], "ADAS_HOST")
        self.assertEqual(open(os.path.join(base, "relay.json.bad")).read(), '{"ssid": broken')
        json.load(open(os.path.join(base, "relay.json")))

    def test_the_reboot_route(self):
        port, proc, _ = self.serve()
        self.assertEqual(self.call(port, "/api/reboot")[0], 405)
        status, body = self.call(port, "/api/reboot", "{}")
        self.assertEqual((status, json.loads(body)), (200, {"ok": True}))
        self.assertEqual(proc.stdout.readline().strip(), "REBOOT")

    def test_mutated_bodies_never_crash_the_server(self):
        import random
        rnd = random.Random(7)
        port, proc, _ = self.serve()
        seeds = ['{"ssid":"abc","channel":6,"rate_mbit":5}', '{"eth_ip":"10.1.1.1","eth_mask":"255.255.0.0"}',
                 '{"password":"abcdefgh1"}', '{}']
        alphabet = '{}[]":,\\ -0123456789abcxyz.\r\n\t\x00\x7f\xc3\xa9'
        for _ in range(250):
            body = list(rnd.choice(seeds))
            for _ in range(rnd.randint(0, 4)):
                pos = rnd.randrange(len(body) + 1)
                op = rnd.choice(("ins", "del", "rep"))
                if op == "ins":
                    body.insert(pos, rnd.choice(alphabet))
                elif body and op == "del":
                    del body[min(pos, len(body) - 1)]
                elif body:
                    body[min(pos, len(body) - 1)] = rnd.choice(alphabet)
            status, _ = self.call(port, "/api/config", "".join(body).encode("latin-1"))
            self.assertIn(status, (200, 400), "".join(body))
        self.assertIsNone(proc.poll())
        self.assertEqual(self.call(port, "/api/config")[0], 200)


class HttpPageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)
        base = tempfile.mkdtemp(prefix="dspg_")
        cls.base = base
        cls.port = free_port()
        cls.proc = subprocess.Popen(
            [SERVER, "-p", str(free_port()), "-r", base, "-H", str(cls.port), "-R"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if not cls.proc.stdout.readline().startswith("READY"):
            raise RuntimeError("server did not start")
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", cls.port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)
        c = http.client.HTTPConnection("127.0.0.1", cls.port, timeout=5)
        c.request("GET", "/")
        cls.resp = c.getresponse()
        cls.body = cls.resp.read().decode("utf-8")
        c.close()
        m = re.search(r"<script>(.*)</script>", cls.body, re.S)
        cls.script = m.group(1) if m else ""

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(timeout=10)
        cls.proc.stdout.close()
        cls.proc.stderr.close()
        shutil.rmtree(cls.base, ignore_errors=True)

    def test_the_root_serves_a_page_with_strict_headers(self):
        r = self.resp
        self.assertEqual(r.status, 200)
        self.assertEqual(r.getheader("Content-Type"), "text/html; charset=utf-8")
        self.assertIn("default-src 'none'", r.getheader("Content-Security-Policy"))
        self.assertIn("frame-ancestors 'none'", r.getheader("Content-Security-Policy"))
        self.assertEqual(r.getheader("X-Content-Type-Options"), "nosniff")
        self.assertEqual(r.getheader("X-Frame-Options"), "DENY")
        self.assertEqual(r.getheader("Cache-Control"), "no-store")
        self.assertEqual(int(r.getheader("Content-Length")), len(self.body.encode("utf-8")))

    def test_the_page_needs_nothing_from_outside(self):
        self.assertNotRegex(self.body, r"(?i)\b(src|href|action)\s*=\s*[\"']?(https?:)?//")
        self.assertNotRegex(self.body, r"(?i)@import|url\(")
        self.assertNotRegex(self.script, r"https?://")
        self.assertLess(len(self.body.encode("utf-8")), 16384)
        self.assertIn("/ws/netmon", self.script)
        for route in ("/api/config", "/api/reboot", "/api/password", "/api/stats"):
            self.assertIn(route, self.script)

    def test_data_from_the_board_is_never_inserted_as_markup(self):
        for bad in ("innerHTML", "outerHTML", "insertAdjacentHTML", "document.write", "eval(", "new Function"):
            self.assertNotIn(bad, self.script)

    def test_the_json_directory_moved_to_api(self):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        c.request("GET", "/api")
        r = c.getresponse()
        data = json.loads(r.read())
        c.close()
        self.assertEqual((r.status, data["mode"], data["live"]), (200, "relay", "/ws/netmon"))

    @unittest.skipUnless(shutil.which("node"), "node is not installed")
    def test_the_script_parses_and_computes_the_rates(self):
        js = os.path.join(self.base, "page.js")
        runner = os.path.join(self.base, "run.js")
        with open(js, "w", encoding="utf-8") as f:
            f.write(self.script)
        with open(runner, "w", encoding="utf-8") as f:
            f.write("""
const fs = require('fs'), vm = require('vm');
const stub = new Proxy(function () {}, {get: (t, k) => k === 'tBodies' ? [stub] : k === 'firstChild' ? null : stub,
                                         apply: () => stub, set: () => true});
const ctx = {window: {__relay_test: true}, document: stub, location: {protocol: 'http:', host: 'x'},
             fetch: () => Promise.resolve(), WebSocket: function () {}, setTimeout: () => {},
             setInterval: () => {}, confirm: () => false};
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(process.argv[2], 'utf8'), ctx);
const r = ctx.window.relay;
const a = {t: 1000, netmon: {ifs: [{name: 'e0', rx_bytes: 4294967000, tx_bytes: 0, rx_pkts: 4294967290, tx_pkts: 0}], ip_forwarded: 4294967290}};
const b = {t: 3000, netmon: {ifs: [{name: 'e0', rx_bytes: 2500000 - 296, tx_bytes: 500000, rx_pkts: 10, tx_pkts: 200}, {name: 'new', rx_bytes: 1, tx_bytes: 1, rx_pkts: 1, tx_pkts: 1}], ip_forwarded: 6}};
console.log(JSON.stringify({rates: r.rates(a, b), none: r.rates(b, a), uptime: [r.uptime(3723000), r.uptime(59000)],
                            fmt: [r.fmt(0.456), r.fmt(12.34)], delta: r.delta(4294967290, 5)}));
""")
        check = subprocess.run(["node", "--check", js], capture_output=True, text=True)
        self.assertEqual(check.returncode, 0, check.stderr)
        out = subprocess.run(["node", runner, js], capture_output=True, text=True, timeout=30)
        self.assertEqual(out.returncode, 0, out.stderr)
        res = json.loads(out.stdout)
        e0 = res["rates"]["ifs"]["e0"]
        self.assertAlmostEqual(e0["rx"], 10.0, places=2)
        self.assertAlmostEqual(e0["tx"], 2.0, places=2)
        self.assertAlmostEqual(e0["rxp"], 8.0, places=2)
        self.assertAlmostEqual(e0["txp"], 100.0, places=2)
        self.assertNotIn("new", res["rates"]["ifs"])
        self.assertAlmostEqual(res["rates"]["fwd"], 6.0, places=2)
        self.assertIsNone(res["none"])
        self.assertEqual(res["uptime"], ["1:02:03", "0:00:59"])
        self.assertEqual(res["fmt"], ["0.46", "12.3"])
        self.assertEqual(res["delta"], 11)


class HttpLogTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def run_server(self, level, client, acl=None):
        base = tempfile.mkdtemp(prefix="dslog_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(port), "-R",
                "-V", str(level), "-C", os.path.join(base, "relay.json"),
                "-P", os.path.join(base, "login")]
        if acl is not None:
            args += ["-A", acl]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)
        try:
            client(port)
            time.sleep(0.3)
        finally:
            proc.terminate()
            proc.wait(timeout=10)
        err = proc.stderr.read()
        proc.stdout.close()
        proc.stderr.close()
        return [l for l in err.splitlines() if "http: " in l]

    @staticmethod
    def get(port, path, headers=None):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        c.request("GET", path, headers=headers or {})
        r = c.getresponse()
        r.read()
        c.close()
        return r.status

    def test_level_0_prints_nothing_even_for_a_refused_client(self):
        def client(port):
            with self.assertRaises(Exception):
                self.get(port, "/api/stats")
        self.assertEqual(self.run_server(0, client, "-0.0.0.0/0"), [])

    def test_level_1_prints_the_error_but_no_access_lines(self):
        def refused(port):
            with self.assertRaises(Exception):
                self.get(port, "/api/stats")
        lines = self.run_server(1, refused, "-0.0.0.0/0")
        self.assertTrue(any("not allowed to connect" in l for l in lines), lines)

        def allowed(port):
            for _ in range(3):
                self.assertEqual(self.get(port, "/api/stats"), 200)
        lines = self.run_server(1, allowed)
        self.assertFalse(any("GET " in l for l in lines), lines)

    def test_level_2_prints_access_lines_without_query_or_authorization(self):
        def client(port):
            self.assertEqual(self.get(port, "/api/stats?dir=SECRETQUERY",
                                      {"Authorization": "Basic U0VDUkVUVE9LRU4="}), 200)
        lines = self.run_server(2, client)
        text = "\n".join(lines)
        self.assertIn('"GET /api/stats? HTTP/1.1" 200', text)
        self.assertNotIn("SECRETQUERY", text)
        self.assertNotIn("SECRETTOKEN", text)
        self.assertNotIn("U0VDUkVUVE9LRU4", text)

    def test_control_characters_in_a_request_never_reach_the_log(self):
        answers = []

        def client(port):
            for ua in (b"a\tb\x1bc", b"a\x01b"):
                s = socket.create_connection(("127.0.0.1", port), timeout=5)
                s.sendall(b"GET /api/stats HTTP/1.1\r\nHost: x\r\nUser-Agent: " + ua +
                          b"\r\nConnection: close\r\n\r\n")
                answers.append(s.recv(64))
                s.close()
        lines = self.run_server(2, client)
        self.assertTrue(all(a.startswith(b"HTTP/1.") for a in answers), answers)
        for l in lines:
            self.assertTrue(all(32 <= ord(ch) < 127 for ch in l), repr(l))

    def test_a_flood_is_limited_to_ten_lines_a_second_and_the_rest_is_counted(self):
        sent = 41

        def client(port):
            for _ in range(sent - 1):
                self.get(port, "/api/stats")
            time.sleep(1.2)
            self.get(port, "/api/stats")
        lines = self.run_server(2, client)
        access = [l for l in lines if "GET /api/stats" in l]
        suppressed = [int(re.search(r"http: (\d+) log lines suppressed", l).group(1))
                      for l in lines if "log lines suppressed" in l]
        self.assertTrue(suppressed, lines)
        self.assertLessEqual(len(access), 30)
        self.assertEqual(len(access) + sum(suppressed), sent)


class HotspotPasswordTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def boot(self, base, ap_pass=None):
        cfg = os.path.join(base, "relay.json")
        args = [SERVER, "-p", str(free_port()), "-r", base, "-H", str(free_port()), "-R",
                "-C", cfg, "-P", os.path.join(base, "login")]
        if ap_pass is not None:
            args += ["-K", ap_pass]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        proc.terminate()
        proc.wait(timeout=10)
        err = proc.stderr.read()
        proc.stdout.close()
        proc.stderr.close()
        with open(cfg) as f:
            return err, json.load(f)["password"]

    def setUp(self):
        self.base = tempfile.mkdtemp(prefix="dswp_")
        self.addCleanup(shutil.rmtree, self.base, True)

    def test_a_typed_password_is_saved_and_survives_a_restart(self):
        err, pw = self.boot(self.base, "bench1234")
        self.assertIn("hotspot password rc=0", err)
        self.assertEqual(pw, "bench1234")
        err, pw = self.boot(self.base)
        self.assertNotIn("hotspot password generated", err)
        self.assertEqual(pw, "bench1234")

    def test_a_bad_password_is_refused_and_the_old_one_stays(self):
        _, first = self.boot(self.base)
        self.assertEqual(len(first), 12)
        for bad in ("short", "has space1", 'quo"te1234', "back\\slash1", "x" * 64):
            err, pw = self.boot(self.base, bad)
            self.assertIn("hotspot password rc=-1", err, bad)
            self.assertEqual(pw, first, bad)

    def test_the_length_limits_are_8_and_63(self):
        for good in ("12345678", "y" * 63):
            err, pw = self.boot(self.base, good)
            self.assertIn("hotspot password rc=0", err)
            self.assertEqual(pw, good)


class HttpScriptTest(unittest.TestCase):
    """Scripts held in memory (Lua, Duktape): pushed by PUT after the login, run
    from /x/, never written to disk and never read back. Run against both host
    builds: the one that maps server pages and the one that reads them into
    memory, which is what the board does."""
    BINARIES = ("dataserver_c_script", "dataserver_c_script_nommap")
    HDR = 'mg.write("HTTP/1.0 200 OK\\r\\nContent-Type: text/plain\\r\\nConnection: close\\r\\n\\r\\n")\n'
    JHDR = 'conn.write("HTTP/1.0 200 OK\\r\\nContent-Type: text/plain\\r\\nConnection: close\\r\\n\\r\\n");\n'
    HELLO = HDR + 'mg.write("lua says " .. (1 + 2))\n'
    SANDBOX = (HDR + 'for _, n in ipairs({"os","io","package","dofile","loadfile","require",'
               '"string","table","math","utf8","coroutine","debug"}) do mg.write(n .. "=" .. type(_G[n]) .. "\\n") end\n'
               'for _, n in ipairs({"getinfo","sethook","getlocal","setmetatable","getregistry","traceback"}) do '
               'mg.write("debug." .. n .. "=" .. type(debug[n]) .. "\\n") end\n')

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c", "dataserver_c_script",
                               "dataserver_c_script_nommap"], stdout=subprocess.DEVNULL)

    def start(self, binary, base=None):
        base = base or tempfile.mkdtemp(prefix="dsscr_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        args = [os.path.join(HOST, binary), "-p", str(free_port()), "-r", base, "-H", str(port), "-R",
                "-C", os.path.join(base, "relay.json"), "-S", str(free_port()), "-L",
                "-P", os.path.join(base, "login"), "-W", "Passw0rdTest1"]
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)
                proc.stdout.close()
                proc.stderr.close()
        self.addCleanup(stop)
        return port, base, stop

    @staticmethod
    def req(port, method, path, body=None, auth=True):
        url = "http://127.0.0.1:%d%s" % (port, path)
        handlers = []
        if auth:
            mgr = urllib.request.HTTPPasswordMgrWithDefaultRealm()
            mgr.add_password(None, url, "admin", "Passw0rdTest1")
            handlers.append(urllib.request.HTTPDigestAuthHandler(mgr))
        data = body.encode() if isinstance(body, str) else body
        r = urllib.request.Request(url, data=data, method=method)
        try:
            with urllib.request.build_opener(*handlers).open(r, timeout=15) as resp:
                return resp.status, resp.read().decode("utf-8", "replace")
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode("utf-8", "replace")

    def put(self, port, name, text, auth=True):
        return self.req(port, "PUT", "/api/script/" + name, text, auth)[0]

    def exe(self, port, name):
        return self.req(port, "GET", "/x/" + name)

    def each(self, fn):
        for b in self.BINARIES:
            with self.subTest(binary=b):
                fn(b)

    def test_push_run_replace_and_delete(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO), 200)
            self.assertEqual(self.exe(port, "hello.lua"), (200, "lua says 3"))
            self.assertEqual(self.req(port, "POST", "/x/hello.lua", b"ignored")[0], 200)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO.replace("1 + 2", "2 + 2")), 200)
            self.assertEqual(self.exe(port, "hello.lua"), (200, "lua says 4"))
            self.assertEqual(self.put(port, "x.js", self.JHDR + 'conn.write("duk says " + (6 * 7));\n'), 200)
            self.assertEqual(self.exe(port, "x.js"), (200, "duk says 42"))
            self.assertEqual(self.req(port, "DELETE", "/api/script/hello.lua")[0], 200)
            self.assertEqual(self.exe(port, "hello.lua")[0], 404)
            self.assertEqual(self.req(port, "DELETE", "/api/script/hello.lua")[0], 404)
        self.each(run)

    def test_nothing_can_be_done_without_the_login(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO, auth=False), 401)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO), 200)
            self.assertEqual(self.req(port, "GET", "/api/script", auth=False)[0], 401)
            self.assertEqual(self.req(port, "GET", "/x/hello.lua", auth=False)[0], 401)
            self.assertEqual(self.req(port, "POST", "/x/hello.lua", b"x", auth=False)[0], 401)
            self.assertEqual(self.req(port, "DELETE", "/api/script/hello.lua", auth=False)[0], 401)
            self.assertEqual(self.exe(port, "hello.lua"), (200, "lua says 3"))
        self.each(run)

    def test_the_list_has_names_and_sizes_and_never_the_text(self):
        def run(b):
            port, _, _ = self.start(b)
            text = self.HELLO + "-- SECRETMARK\n"
            self.assertEqual(self.put(port, "hello.lua", text), 200)
            status, body = self.req(port, "GET", "/api/script")
            self.assertEqual(status, 200)
            data = json.loads(body)
            self.assertEqual(data["scripts"], [{"name": "hello.lua", "bytes": len(text)}])
            self.assertEqual((data["max_count"], data["max_bytes"]), (8, 16384))
            self.assertNotIn("SECRETMARK", body)
            self.assertNotIn("SECRETMARK", self.exe(port, "hello.lua")[1])
        self.each(run)

    def test_a_script_cannot_be_read_back_and_nothing_else_is_served(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO + "-- SECRETMARK\n"), 200)
            for method in ("GET", "HEAD", "POST"):
                status, body = self.req(port, method, "/api/script/hello.lua")
                self.assertEqual(status, 405, method)
                self.assertNotIn("SECRETMARK", body)
            self.assertEqual(self.req(port, "GET", "/api/script/")[0], 400)
            for path in ("/hello.lua", "/x/", "/x", "/x/hello", "/x/hello.txt", "/www/hello.lua"):
                status, body = self.req(port, "GET", path)
                self.assertEqual(status, 404, path)
                self.assertNotIn("SECRETMARK", body)
        self.each(run)

    def test_a_script_is_kept_in_memory_only(self):
        def run(b):
            port, base, stop = self.start(b)
            self.assertEqual(self.put(port, "hello.lua", self.HELLO + "-- SECRETMARK\n"), 200)
            self.assertEqual(self.put(port, "x.js", self.JHDR + "// SECRETMARK\n"), 200)
            stop()
            for dirpath, _, names in os.walk(base):
                for n in names:
                    with open(os.path.join(dirpath, n), "rb") as f:
                        self.assertNotIn(b"SECRETMARK", f.read(), os.path.join(dirpath, n))
            port, _, _ = self.start(b, base)
            self.assertEqual(json.loads(self.req(port, "GET", "/api/script")[1])["scripts"], [])
            self.assertEqual(self.exe(port, "hello.lua")[0], 404)
        self.each(run)

    def test_limits_and_names(self):
        def run(b):
            port, _, _ = self.start(b)
            pad = lambda n: "--" + "x" * (n - 3) + "\n"
            self.assertEqual(self.put(port, "big.lua", pad(16384)), 200)
            self.assertEqual(self.put(port, "big.lua", pad(16385)), 413)
            self.assertEqual(self.put(port, "empty.lua", ""), 413)
            self.assertEqual(self.put(port, "nul.lua", b"a\x00b"), 400)
            for bad in ("x.txt", ".lua", "a%20b.lua", ("a" * 33) + ".lua", "a.b.lua", "x.LUA", "%C3%A9.lua", "x",
                        "a%2Fb.lua", "a%00b.lua"):
                self.assertEqual(self.put(port, bad, "x"), 400, bad)
            for i in range(7):
                self.assertEqual(self.put(port, "s%d.lua" % i, "--"), 200)
            self.assertEqual(self.put(port, "ninth.lua", "--"), 507)
            self.assertEqual(self.put(port, "s3.lua", "-- replaced"), 200)
            self.assertEqual(self.req(port, "DELETE", "/api/script/s0.lua")[0], 200)
            self.assertEqual(self.put(port, "ninth.lua", "--"), 200)
            self.assertEqual(len(json.loads(self.req(port, "GET", "/api/script")[1])["scripts"]), 8)
        self.each(run)

    def test_a_lua_script_has_no_io_os_package_dofile_loadfile_and_only_debug_traceback(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "sandbox.lua", self.SANDBOX), 200)
            status, body = self.exe(port, "sandbox.lua")
            self.assertEqual(status, 200)
            got = dict(l.split("=") for l in body.split())
            for gone in ("os", "io", "package", "dofile", "loadfile", "require", "debug.getinfo", "debug.sethook",
                         "debug.getlocal", "debug.setmetatable", "debug.getregistry"):
                self.assertEqual(got[gone], "nil", gone)
            self.assertEqual(got["debug"], "table")
            self.assertEqual(got["debug.traceback"], "function")
            for kept in ("string", "table", "math", "utf8", "coroutine"):
                self.assertEqual(got[kept], "table", kept)
        self.each(run)

    def test_broken_scripts_are_a_500_and_the_server_goes_on(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "ok.lua", self.HELLO), 200)
            self.assertEqual(self.put(port, "bad.lua", "this is not lua\n"), 200)
            self.assertEqual(self.put(port, "bad.js", "this is not javascript\n"), 200)
            self.assertEqual(self.put(port, "bytecode.lua", b"\x1bLuaT"), 200)
            for name in ("bad.lua", "bad.js", "bytecode.lua"):
                self.assertEqual(self.exe(port, name)[0], 500, name)
                self.assertEqual(self.exe(port, "ok.lua"), (200, "lua says 3"), name)
            self.assertEqual(self.put(port, "real.lua", b"\x1bLua\x54\x00\x19\x93\r\n\x1a\n"), 400)
        self.each(run)

    def test_a_script_that_nests_or_recurses_too_deep_fails_and_the_server_goes_on(self):
        scripts = {
            "deep_parse.lua": "local x = " + "(" * 1000 + "1" + ")" * 1000 + "\n",
            "deep_call.lua": "local function f() return f() + 1 end\nf()\n",
            "deep_call.js": "function f() { return f() + 1; }\nf();\n",
            "deep_json.js": 'JSON.parse(new Array(5001).join("[") + new Array(5001).join("]"));\n',
            "deep_regexp.js": 'new RegExp(new Array(2001).join("(") + "a" + new Array(2001).join(")"));\n',
            "deep_nesting.js": "var s = '1'; for (var i = 0; i < 3000; i++) { s = '(' + s + ')'; }\neval(s);\n",
        }

        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.put(port, "ok.lua", self.HELLO), 200)
            for name, text in scripts.items():
                self.assertEqual(self.put(port, name, text), 200, name)
                self.assertEqual(self.exe(port, name)[0], 500, name)
                self.assertEqual(self.exe(port, "ok.lua"), (200, "lua says 3"), name)
        self.each(run)

    def test_the_management_routes_and_the_websocket_work_as_before(self):
        def run(b):
            port, _, _ = self.start(b)
            self.assertEqual(self.req(port, "GET", "/api/stats", auth=False)[0], 200)
            self.assertEqual(self.req(port, "GET", "/api/config", auth=False)[0], 401)
            status, body = self.req(port, "GET", "/api/config")
            self.assertEqual(status, 200)
            self.assertIn("ssid", body)
            s = socket.create_connection(("127.0.0.1", port), timeout=5)
            key = base64.b64encode(os.urandom(16)).decode()
            s.sendall(("GET /ws/netmon HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\n"
                       "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n"
                       % (port, key)).encode())
            head = b""
            while b"\r\n\r\n" not in head:
                chunk = s.recv(1)
                if not chunk:
                    break
                head += chunk
            self.assertIn(b" 101 ", head)
            s.close()
        self.each(run)

    def test_a_build_without_the_engines_has_no_script_routes(self):
        port, _, _ = self.start("dataserver_c")
        self.assertIn(self.put(port, "hello.lua", self.HELLO), (404, 405))
        self.assertEqual(self.req(port, "GET", "/x/hello.lua")[0], 404)
        self.assertEqual(self.req(port, "GET", "/api/script")[0], 404)
        self.assertEqual(self.req(port, "GET", "/api/config")[0], 200)


import http.server
import urllib.parse
import random


class FakePc1(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass

    def __init__(self):
        self.seen = []
        self.uploads = []
        rnd = random.Random(7)
        self.song = bytes(rnd.getrandbits(8) for _ in range(3 * 1024 * 1024))
        self.small = b"A" * 1000 + b"B" * 1000
        super().__init__(("127.0.0.1", 0), Pc1Handler)


class Pc1Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    server_version = "SECRETPC1"

    def log_message(self, *a):
        pass

    def _send(self, code, body=b"", ctype="application/octet-stream", extra=()):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Set-Cookie", "sid=SECRETCOOKIE")
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET()

    def do_PUT(self):
        n = int(self.headers.get("Content-Length", "-1"))
        raw = self.path
        path = urllib.parse.unquote(raw)
        self.server.seen.append((self.command, raw, self.headers.get("Host"), self.headers.get("Range")))
        if path == "/slowup":
            time.sleep(2.0)
        data = self.rfile.read(n) if n >= 0 else b""
        self.server.uploads.append((self.command, path, n, hashlib.sha256(data).hexdigest(),
                                    self.headers.get("Content-Type"), len(data)))
        if path == "/upload-boom":
            return self._send(500, b"boom")
        if path == "/upload-conflict":
            return self._send(409, b'{"error":"busy"}', "application/json")
        return self._send(201, json.dumps({"ok": True, "bytes": len(data)}).encode(), "application/json")

    do_POST = do_PUT

    def do_GET(self):
        raw = self.path
        self.server.seen.append((self.command, raw, self.headers.get("Host"), self.headers.get("Range")))
        path = urllib.parse.unquote(raw)
        if path in ("/", "/dir/"):
            body = ('<html><body><a href="song.bin">song.bin</a> <a href="%E6%AD%8C.mp3">歌.mp3</a> '
                    '<a href="small.txt">small.txt</a></body></html>').encode()
            return self._send(200, body, "text/html; charset=utf-8")
        if path == "/dir":
            return self._send(301, b"", extra=[("Location", "/dir/")])
        if path in ("/song.bin", "/small.txt", "/歌.mp3"):
            data = self.server.song if path == "/song.bin" else self.server.small
            rng = self.headers.get("Range")
            if rng:
                a, b = rng[len("bytes="):].split("-")
                a = int(a)
                b = int(b) if b else len(data) - 1
                if a >= len(data):
                    return self._send(416, b"", extra=[("Content-Range", "bytes */%d" % len(data))])
                part = data[a:b + 1]
                return self._send(206, part, "audio/mpeg",
                                  [("Content-Range", "bytes %d-%d/%d" % (a, a + len(part) - 1, len(data))),
                                   ("Accept-Ranges", "bytes")])
            return self._send(200, data, "audio/mpeg", [("Accept-Ranges", "bytes"), ("Last-Modified", "Mon, 01 Jan 2024 00:00:00 GMT")])
        if path == "/boom":
            return self._send(500, b"boom")
        if path == "/bighead":
            return self._send(200, b"x", extra=[("X-Big", "a" * 8000)])
        if path == "/slow":
            self.send_response(200)
            self.send_header("Content-Length", "100")
            self.end_headers()
            try:
                for _ in range(100):
                    self.wfile.write(b"z")
                    self.wfile.flush()
                    time.sleep(0.1)
            except OSError:
                pass
            return
        return self._send(404, b"not here", "text/plain")


class MusicRelayTest(unittest.TestCase):
    """The hotspot side reaches PC1's music through the board, and nothing else of PC1."""
    AP = "10.99.0.0/24"   # a "hotspot" subnet no test client is in
    LOOP = "127.0.0.0/8"

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)

    def setUp(self):
        self.pc1 = FakePc1()
        t = threading.Thread(target=self.pc1.serve_forever, daemon=True)
        t.start()
        self.addCleanup(self.pc1.server_close)
        self.addCleanup(self.pc1.shutdown)

    def start(self, zones, pc1=True, extra=()):
        base = tempfile.mkdtemp(prefix="dsmusic_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        self.stat_port = free_port()
        args = [os.path.join(HOST, "dataserver_c"), "-p", str(free_port()), "-r", base, "-H", str(port), "-R",
                "-T", "4", "-C", os.path.join(base, "relay.json"), "-S", str(self.stat_port), "-L",
                "-P", os.path.join(base, "login"), "-W", "Passw0rdTest1"]
        if zones is not None:
            args += ["-Z", zones]
        if pc1:
            args += ["-O", "127.0.0.1:%d" % self.pc1.server_address[1]]
        args += list(extra)
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

        def stop():
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)
                proc.stdout.close()
                proc.stderr.close()
        self.addCleanup(stop)
        return port

    def login(self, port, method, path, body=None, headers=None):
        """The same request with the digest login of the management routes. The login is asked for
        with a small request first and the one with the body carries the answer: a server that
        says 401 and closes cannot be sent a firmware file before it knows who sends it."""
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=30)
        c.request(method, path)
        r = c.getresponse()
        data = r.read()
        c.close()
        if r.status != 401:
            return r.status, data
        hdrs = dict(headers or {})
        hdrs["Authorization"] = self.digest_header(method, path, r.getheader("WWW-Authenticate"))
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=30)
        c.request(method, path, body=body, headers=hdrs)
        r = c.getresponse()
        data = r.read()
        c.close()
        return r.status, data

    def get(self, port, path, method="GET", headers=None):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
        c.request(method, path, headers=headers or {})
        r = c.getresponse()
        body = r.read()
        hdrs = {k.lower(): v for k, v in r.getheaders()}
        c.close()
        return r.status, hdrs, body

    def hotspot(self, **kw):
        """loopback is the hotspot side: the Ethernet subnet is somewhere else"""
        return self.start(self.AP + "," + self.LOOP, **kw)

    def test_the_list_and_a_file_come_through_unchanged(self):
        port = self.hotspot()
        status, h, body = self.get(port, "/music/")
        self.assertEqual(status, 200)
        self.assertIn(b"song.bin", body)
        self.assertTrue(h["content-type"].startswith("text/html"))
        status, h, body = self.get(port, "/music/song.bin")
        self.assertEqual(status, 200)
        self.assertEqual(hashlib.sha256(body).digest(), hashlib.sha256(self.pc1.song).digest())
        self.assertEqual(int(h["content-length"]), len(self.pc1.song))
        self.assertEqual(h["content-type"], "audio/mpeg")
        self.assertEqual(h["accept-ranges"], "bytes")

    def test_a_range_is_answered_with_206_and_head_has_no_body(self):
        port = self.hotspot()
        status, h, body = self.get(port, "/music/small.txt", headers={"Range": "bytes=995-1004"})
        self.assertEqual(status, 206)
        self.assertEqual(body, b"AAAAABBBBB")
        self.assertEqual(h["content-range"], "bytes 995-1004/2000")
        self.assertEqual(self.get(port, "/music/small.txt", headers={"Range": "bytes=5000-"})[0], 416)
        status, h, body = self.get(port, "/music/small.txt", method="HEAD")
        self.assertEqual((status, body, int(h["content-length"])), (200, b"", 2000))
        self.assertEqual(self.get(port, "/music/small.txt", headers={"Range": "bytes=0-1;evil"})[0], 200)
        self.assertIsNone(self.pc1.seen[-1][3])

    def test_what_pc1_adds_is_not_passed_on_and_the_page_is_sandboxed(self):
        port = self.hotspot()
        status, h, body = self.get(port, "/music/")
        text = repr(h)
        self.assertNotIn("SECRETCOOKIE", text)
        self.assertNotIn("SECRETPC1", text)
        self.assertNotIn("set-cookie", h)
        self.assertNotIn("server", h)
        self.assertIn("sandbox", h["content-security-policy"])
        self.assertEqual(h["x-content-type-options"], "nosniff")

    def test_names_with_unicode_and_a_directory_without_slash(self):
        port = self.hotspot()
        status, _, body = self.get(port, "/music/" + urllib.parse.quote("歌.mp3"))
        self.assertEqual((status, body), (200, self.pc1.small))
        status, h, _ = self.get(port, "/music/dir")
        self.assertEqual((status, h["location"]), (301, "/music/dir/"))
        self.assertEqual(self.get(port, "/music")[0], 301)
        self.assertEqual(self.get(port, "/music/nothing.mp3")[0], 404)

    def test_only_get_and_head_and_only_clean_paths_reach_pc1(self):
        port = self.hotspot()
        for method in ("POST", "PUT", "DELETE", "PATCH"):
            self.assertEqual(self.get(port, "/music/song.bin", method=method)[0], 405, method)
        before = len(self.pc1.seen)
        for bad in ("/music/a%5Cb", "/music/a%01b", "/music/%2e%2e/x", "/music/a/../../x",
                    "/music/" + "a" * 500, "/music/x%00y"):
            status = self.get(port, bad)[0]
            self.assertIn(status, (400, 403, 404), bad)
        for _, raw, host, _ in self.pc1.seen[before:]:
            # what civetweb cleaned up may still reach PC1, but never anything unclean
            self.assertTrue(raw.startswith("/"), raw)
            self.assertNotIn("..", raw)
            self.assertNotIn("//", raw)
            self.assertNotIn("\\", raw)
            self.assertNotIn("%5C", raw.upper())
            self.assertFalse(any(ord(ch) < 0x21 or ord(ch) == 0x7f for ch in raw), raw)
            self.assertLess(len(raw), 700)
        self.assertEqual(self.get(port, "/music//song.bin")[0], 200)
        self.assertEqual(self.pc1.seen[-1][1], "/song.bin")

    def test_pc1_is_reached_at_the_one_configured_address_and_only_asked_for_the_path(self):
        port = self.hotspot()
        self.get(port, "/music/song.bin", headers={"Host": "evil.example", "X-Forwarded-For": "1.2.3.4",
                                                    "Authorization": "Basic eDp5", "Cookie": "a=b"})
        self.assertEqual(self.pc1.seen[-1][0:3], ("GET", "/song.bin", "pc1"))

    def test_a_bad_answer_from_pc1_is_a_502(self):
        port = self.hotspot()
        self.assertEqual(self.get(port, "/music/boom")[0], 502)
        self.assertEqual(self.get(port, "/music/bighead")[0], 502)
        self.assertEqual(self.get(port, "/music/song.bin", headers={"Range": "bytes=0-9"})[0], 206)

    def test_pc1_off_is_a_502_and_not_configured_is_a_404(self):
        port = self.hotspot()
        self.pc1.shutdown()
        self.pc1.socket.close()
        self.assertEqual(self.get(port, "/music/song.bin")[0], 502)
        port2 = self.hotspot(pc1=False)
        self.assertEqual(self.get(port2, "/music/")[0], 404)

    def test_at_most_two_files_at_a_time(self):
        port = self.hotspot()
        socks = []
        for _ in range(2):
            s = socket.create_connection(("127.0.0.1", port), timeout=10)
            s.sendall(b"GET /music/slow HTTP/1.1\r\nHost: x\r\n\r\n")
            socks.append(s)
        time.sleep(0.6)
        status = self.get(port, "/music/small.txt")[0]
        for s in socks:
            s.close()
        self.assertEqual(status, 503)
        time.sleep(1.5)
        self.assertEqual(self.get(port, "/music/small.txt")[0], 200)

    def test_the_hotspot_side_gets_the_music_and_nothing_of_the_management(self):
        port = self.hotspot()
        status, h, _ = self.get(port, "/")
        self.assertEqual((status, h["location"]), (302, "/music/"))
        for path in ("/api", "/api/stats", "/api/netmon", "/api/config", "/api/auth", "/api/script", "/api/list",
                     "/files/x", "/x/a.lua"):
            self.assertIn(self.get(port, path)[0], (403, 404), path)
        for method, path in (("POST", "/api/password"), ("POST", "/api/config"), ("POST", "/api/reboot"),
                             ("PUT", "/api/script/a.lua")):
            self.assertIn(self.get(port, path, method=method)[0], (403, 404, 405), path)
        s = socket.create_connection(("127.0.0.1", port), timeout=5)
        key = base64.b64encode(os.urandom(16)).decode()
        s.sendall(("GET /ws/netmon HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                   "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % key).encode())
        s.settimeout(3)
        try:
            head = s.recv(300)
        except OSError:
            head = b""
        s.close()
        self.assertNotIn(b" 101 ", head)

    def test_the_ethernet_side_keeps_the_management_and_may_use_the_music_too(self):
        port = self.start(self.LOOP + "," + self.AP)
        self.assertEqual(self.get(port, "/")[0], 200)
        self.assertEqual(self.get(port, "/api/stats")[0], 200)
        self.assertEqual(self.get(port, "/api/config")[0], 401)
        self.assertEqual(self.get(port, "/music/small.txt")[2], self.pc1.small)

    def test_a_client_in_neither_zone_gets_nothing(self):
        port = self.start("10.1.0.0/24,10.2.0.0/24")
        for path in ("/", "/api/stats", "/api/config", "/music/", "/music/song.bin", "/music"):
            self.assertEqual(self.get(port, path)[0], 403, path)

    def test_uploads_are_refused_unless_they_are_switched_on(self):
        port = self.hotspot()
        for method in ("PUT", "POST"):
            self.assertEqual(self.get(port, "/music/fw/app.bin", method=method)[0], 405)
        self.assertEqual(self.pc1.uploads, [])

    def test_an_upload_needs_the_login_and_reaches_pc1_unchanged(self):
        port = self.hotspot(extra=["-N", "4194304"])
        body = os.urandom(300000)
        self.assertEqual(self.get(port, "/music/fw/app.bin", method="PUT")[0], 401)
        self.assertEqual(self.pc1.uploads, [])
        status, answer = self.login(port, "PUT", "/music/fw/app.bin", body, {"Content-Type": "application/octet-stream"})
        self.assertEqual(status, 201)
        self.assertEqual(json.loads(answer), {"ok": True, "bytes": 300000})
        self.assertEqual(self.pc1.uploads[-1], ("PUT", "/fw/app.bin", 300000, hashlib.sha256(body).hexdigest(),
                                               "application/octet-stream", 300000))
        status, answer = self.login(port, "POST", "/music/fw/meta", b'{"v":1}', {"Content-Type": "application/json"})
        self.assertEqual(status, 201)
        self.assertEqual(self.pc1.uploads[-1][0:3], ("POST", "/fw/meta", 7))
        self.assertEqual(self.pc1.seen[-1][2], "pc1")

    def test_an_upload_has_a_size_limit_and_needs_a_length(self):
        port = self.hotspot(extra=["-N", "1000"])
        self.assertEqual(self.login(port, "PUT", "/music/a.bin", b"x" * 1000)[0], 201)
        before = len(self.pc1.uploads)
        # too large: the answer comes before the body, so the body is not even sent
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        c.request("PUT", "/music/a.bin")
        challenge = c.getresponse()
        challenge.read()
        c.close()
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        c.putrequest("PUT", "/music/a.bin")
        c.putheader("Content-Length", "1001")
        c.putheader("Authorization", self.digest_header("PUT", "/music/a.bin", challenge.getheader("WWW-Authenticate")))
        c.endheaders()
        self.assertEqual(c.getresponse().status, 413)
        c.close()
        self.assertEqual(len(self.pc1.uploads), before)
        # chunked: no Content-Length, so no way to know the size beforehand
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        c.request("PUT", "/music/a.bin")
        challenge = c.getresponse()
        challenge.read()
        auth = self.digest_header("PUT", "/music/a.bin", challenge.getheader("WWW-Authenticate"))
        c.close()
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        try:
            c.request("PUT", "/music/a.bin", body=iter([b"abc", b"def"]), encode_chunked=True,
                      headers={"Authorization": auth, "Transfer-Encoding": "chunked"})
        except (BrokenPipeError, ConnectionResetError):
            pass  # the answer came before the body was sent, which is the point
        self.assertEqual(c.getresponse().status, 411)
        c.close()
        self.assertEqual(len(self.pc1.uploads), before)

    @staticmethod
    def digest_header(method, uri, challenge):
        f = dict(re.findall(r'(\w+)="?([^",]+)"?', challenge))
        h = lambda x: hashlib.md5(x.encode()).hexdigest()
        ha1 = h("admin:%s:Passw0rdTest1" % f["realm"])
        ha2 = h("%s:%s" % (method, uri))
        cn, nc = "0a4f113b", "00000001"
        resp = h("%s:%s:%s:%s:auth:%s" % (ha1, f["nonce"], nc, cn, ha2))
        return ('Digest username="admin", realm="%s", nonce="%s", uri="%s", qop=auth, nc=%s, cnonce="%s", '
                'response="%s"' % (f["realm"], f["nonce"], uri, nc, cn, resp))

    def test_what_pc1_answers_to_an_upload_is_passed_on(self):
        port = self.hotspot(extra=["-N", "4194304"])
        self.assertEqual(self.login(port, "PUT", "/music/upload-boom", b"x")[0], 502)
        status, answer = self.login(port, "PUT", "/music/upload-conflict", b"x")
        self.assertEqual((status, json.loads(answer)), (409, {"error": "busy"}))

    def test_only_one_upload_at_a_time(self):
        port = self.hotspot(extra=["-N", "8388608"])
        first = []
        t = threading.Thread(target=lambda: first.append(self.login(port, "PUT", "/music/slowup", os.urandom(1000000))[0]))
        t.start()
        time.sleep(0.7)
        self.assertEqual(self.login(port, "PUT", "/music/other", b"x")[0], 503)
        t.join(timeout=30)
        self.assertEqual(first, [201])
        self.assertEqual(self.login(port, "PUT", "/music/other", b"x")[0], 201)

    def test_uploads_get_the_same_path_checks_as_downloads(self):
        port = self.hotspot(extra=["-N", "4194304"])
        before = len(self.pc1.uploads)
        for bad in ("/music/a%5Cb", "/music/a%01b", "/music/" + "a" * 500, "/music/a%2e%2e/x", "/music/x%00y"):
            self.assertIn(self.login(port, "PUT", bad, b"x")[0], (201, 400, 404), bad)
        for _, raw, n, _, _, _ in self.pc1.uploads[before:]:
            # civetweb may tidy a path up (a backslash becomes a slash); what reaches PC1 is always clean
            self.assertTrue(raw.startswith("/"), raw)
            self.assertNotIn("..", raw)
            self.assertNotIn("//", raw)
            self.assertNotIn("\\", raw)
            self.assertFalse(any(ord(ch) < 0x21 or ord(ch) == 0x7f for ch in raw), raw)
            self.assertLess(len(raw), 700)

    def test_the_relay_login_can_be_demanded_for_downloads_too(self):
        port = self.hotspot(extra=["-Y", "1"])
        self.assertEqual(self.get(port, "/music/small.txt")[0], 401)
        self.assertEqual(self.get(port, "/music/")[0], 401)
        self.assertEqual(self.login(port, "GET", "/music/small.txt"), (200, self.pc1.small))
        self.assertEqual(self.pc1.seen[-1][1], "/small.txt")

    def stats_bytes(self):
        s = socket.create_connection(("127.0.0.1", self.stat_port), timeout=5)
        s.settimeout(3)
        data = b""
        try:
            while True:
                chunk = s.recv(4096)
                if not chunk:
                    break
                data += chunk
        except OSError:
            pass
        s.close()
        return data

    def test_the_statistics_port_is_for_the_ethernet_side_only(self):
        self.hotspot()
        self.assertEqual(self.stats_bytes(), b"")
        self.start(self.LOOP + "," + self.AP)
        self.assertTrue(self.stats_bytes().startswith(b"{"))
        self.start("10.1.0.0/24,10.2.0.0/24")
        self.assertEqual(self.stats_bytes(), b"")
        self.start("garbage")
        self.assertEqual(self.stats_bytes(), b"")
        self.start(None)
        self.assertTrue(self.stats_bytes().startswith(b"{"))

    def test_zones_that_cannot_be_read_leave_everything_closed(self):
        port = self.start("garbage")
        for path in ("/", "/api/stats", "/api/config", "/music/"):
            self.assertEqual(self.get(port, path)[0], 403, path)


@unittest.skipUnless(shutil.which("node"), "node is not installed")
class MusicServerNodeTest(unittest.TestCase):
    """music-server.js, the PC1 side of the music relay, alone and behind the board."""
    SCRIPT = os.path.join(os.path.dirname(HOST), "music-server.js")

    def setUp(self):
        self.base = tempfile.mkdtemp(prefix="dsnode_")
        self.addCleanup(shutil.rmtree, self.base, True)
        self.music = os.path.join(self.base, "m")
        outside = os.path.join(self.base, "out")
        os.makedirs(os.path.join(self.music, "sub"))
        os.makedirs(outside)
        rnd = random.Random(3)
        self.song = bytes(rnd.getrandbits(8) for _ in range(300000))
        files = {"a.mp3": self.song, "sub/b.flac": b"FLAC" * 100, "notes.txt": b"secret notes", "setup.exe": b"MZ",
                 ".secret.mp3": b"dot", "sub/c.txt": b"txt", "歌 1.mp3": b"unicode"}
        for name, data in files.items():
            with open(os.path.join(self.music, name), "wb") as f:
                f.write(data)
        with open(os.path.join(outside, "outside.mp3"), "wb") as f:
            f.write(b"outside")
        os.symlink(outside, os.path.join(self.music, "link"))
        os.symlink(os.path.join(outside, "outside.mp3"), os.path.join(self.music, "linkfile.mp3"))
        self.port = free_port()

    def node(self, *extra):
        proc = subprocess.Popen(["node", self.SCRIPT, self.music, "--port", str(self.port), "--bind", "127.0.0.1",
                                 *extra], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(lambda: (proc.terminate(), proc.wait(timeout=10), proc.stdout.close(), proc.stderr.close()))
        for _ in range(60):
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.2).close()
                return proc
            except OSError:
                time.sleep(0.1)
        self.fail("node did not start")

    def get(self, path, method="GET", headers=None, port=None):
        c = http.client.HTTPConnection("127.0.0.1", port or self.port, timeout=15)
        c.request(method, path, headers=headers or {})
        r = c.getresponse()
        body = r.read()
        hdrs = {k.lower(): v for k, v in r.getheaders()}
        c.close()
        return r.status, hdrs, body

    def test_only_the_allowed_address_may_ask(self):
        self.node()
        self.assertEqual(self.get("/a.mp3")[0], 403)
        self.assertEqual(self.get("/")[0], 403)

    def test_the_list_shows_music_and_folders_only(self):
        self.node("--allow", "127.0.0.1")
        status, h, body = self.get("/")
        text = body.decode()
        self.assertEqual(status, 200)
        self.assertIn("a.mp3", text)
        self.assertIn('href="sub/"', text)
        self.assertIn("%E6%AD%8C%201.mp3", text)
        for hidden in ("notes.txt", "setup.exe", ".secret.mp3", "linkfile", "link/"):
            self.assertNotIn(hidden, text)
        self.assertIn("b.flac", self.get("/sub/")[2].decode())
        self.assertNotIn("c.txt", self.get("/sub/")[2].decode())
        self.assertEqual(self.get("/sub")[0:2][0], 301)

    def test_files_ranges_and_head(self):
        self.node("--allow", "127.0.0.1")
        status, h, body = self.get("/a.mp3")
        self.assertEqual((status, body, h["content-type"], h["accept-ranges"]), (200, self.song, "audio/mpeg", "bytes"))
        status, h, body = self.get("/a.mp3", headers={"Range": "bytes=100-199"})
        self.assertEqual((status, body, h["content-range"]), (206, self.song[100:200], "bytes 100-199/300000"))
        self.assertEqual(self.get("/a.mp3", headers={"Range": "bytes=-50"})[2], self.song[-50:])
        self.assertEqual(self.get("/a.mp3", headers={"Range": "bytes=299990-"})[2], self.song[-10:])
        self.assertEqual(self.get("/a.mp3", headers={"Range": "bytes=999999-"})[0], 416)
        status, h, body = self.get("/a.mp3", method="HEAD")
        self.assertEqual((status, body, int(h["content-length"])), (200, b"", 300000))
        self.assertEqual(self.get("/" + urllib.parse.quote("歌 1.mp3"))[2], b"unicode")
        for method in ("POST", "PUT", "DELETE"):
            self.assertEqual(self.get("/a.mp3", method=method)[0], 405)

    def test_nothing_outside_the_music_files_of_the_folder_is_served(self):
        self.node("--allow", "127.0.0.1")
        for path in ("/notes.txt", "/setup.exe", "/.secret.mp3", "/sub/c.txt", "/link/outside.mp3", "/linkfile.mp3",
                     "/../out/outside.mp3", "/%2e%2e/out/outside.mp3", "/sub/..%2f..%2fout/outside.mp3",
                     "/sub/../../out/outside.mp3", "/a.mp3%00.txt", "/sub%5C..%5Cnotes.txt", "/a.mp3/", "/nothing.mp3"):
            status, _, body = self.get(path)
            self.assertIn(status, (400, 404), path)
            self.assertNotIn(b"outside", body, path)
            self.assertNotIn(b"secret notes", body, path)

    def test_through_the_board(self):
        self.node("--allow", "127.0.0.1")
        base = tempfile.mkdtemp(prefix="dsboard_")
        self.addCleanup(shutil.rmtree, base, True)
        port = free_port()
        subprocess.check_call(["make", "-C", HOST, "dataserver_c"], stdout=subprocess.DEVNULL)
        proc = subprocess.Popen([os.path.join(HOST, "dataserver_c"), "-p", str(free_port()), "-r", base, "-H", str(port),
                                 "-R", "-T", "4", "-C", os.path.join(base, "r.json"), "-S", str(free_port()), "-L",
                                 "-P", os.path.join(base, "l"), "-W", "Passw0rdTest1",
                                 "-Z", "10.99.0.0/24,127.0.0.0/8", "-O", "127.0.0.1:%d" % self.port],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(lambda: (proc.terminate(), proc.wait(timeout=10), proc.stdout.close(), proc.stderr.close()))
        self.assertTrue(proc.stdout.readline().startswith("READY"))
        time.sleep(0.5)
        status, h, body = self.get("/music/", port=port)
        self.assertEqual(status, 200)
        self.assertIn(b"a.mp3", body)
        self.assertNotIn(b"notes.txt", body)
        status, h, body = self.get("/music/a.mp3", port=port)
        self.assertEqual((status, hashlib.sha256(body).digest()), (200, hashlib.sha256(self.song).digest()))
        status, h, body = self.get("/music/a.mp3", port=port, headers={"Range": "bytes=1000-1999"})
        self.assertEqual((status, body), (206, self.song[1000:2000]))
        self.assertEqual(self.get("/music/notes.txt", port=port)[0], 404)
        self.assertEqual(self.get("/music/sub", port=port)[0:2][0], 301)
        self.assertEqual(self.get("/music/" + urllib.parse.quote("歌 1.mp3"), port=port)[2], b"unicode")


class TrngTest(unittest.TestCase):
    """ds_trng_read() against a stand-in for the crypto engine (tests/test_trng.c)"""

    def build(self, *extra):
        exe = os.path.join(tempfile.mkdtemp(prefix="dstrng_"), "test_trng")
        self.addCleanup(shutil.rmtree, os.path.dirname(exe), True)
        rt = os.path.dirname(HOST)
        hal = os.path.join(rt, "..", "..", "..", "..", "bsp", "artinchip", "include", "hal")
        subprocess.check_call(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", *extra,
                               "-I" + os.path.join(rt, "tests", "fake_ce"), "-I" + hal, "-I" + rt, "-pthread",
                               "-o", exe, os.path.join(rt, "tests", "test_trng.c"), os.path.join(rt, "trng.c")])
        return exe

    def test_tasks_errors_and_the_health_check(self):
        out = subprocess.run([self.build()], capture_output=True, text=True, timeout=120)
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assertIn("ALL OK", out.stdout)

    def test_the_same_under_the_sanitizers(self):
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
        out = subprocess.run([self.build("-fsanitize=address,undefined")], capture_output=True, text=True, timeout=120, env=env)
        self.assertEqual(out.returncode, 0, out.stdout + out.stderr)
        self.assertIn("ALL OK", out.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
