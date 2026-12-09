import hashlib
import http.client
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
HOST_DIR = os.path.join(HERE, "..", "host")
BIN = os.environ.get("DSH_BIN") or os.path.join(HOST_DIR, "dataserver_http_c")
sys.path.insert(0, os.path.join(HERE, ".."))
import http_client


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class HttpServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST_DIR, "dataserver_http_c"],
                              stdout=subprocess.DEVNULL)
        cls.base = tempfile.mkdtemp(prefix="dsh_")
        cls.root = os.path.join(cls.base, "adas")
        os.makedirs(os.path.join(cls.root, "sub", "deep"))
        os.makedirs(os.path.join(cls.root, "empty_dir"))
        os.makedirs(os.path.join(cls.root, "\u65e5\u5fd7"))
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
        cls.port = free_port()
        cls.proc = subprocess.Popen([BIN, cls.root, str(cls.port)], stdout=subprocess.PIPE,
                                    stderr=subprocess.DEVNULL)
        cls.proc.stdout.readline()
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", cls.port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

    @classmethod
    def tearDownClass(cls):
        cls.proc.terminate()
        cls.proc.wait(5)
        cls.proc.stdout.close()
        shutil.rmtree(cls.base, ignore_errors=True)

    def req(self, method, path, headers=None, conn=None):
        c = conn or http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        c.request(method, path, headers=headers or {})
        r = c.getresponse()
        body = r.read()
        if conn is None:
            c.close()
        return r, body

    def test_index(self):
        r, body = self.req("GET", "/")
        self.assertEqual(r.status, 200)
        self.assertIn("files", json.loads(body))

    def test_list_recursive_matches_disk(self):
        r, body = self.req("GET", "/api/list?dir=")
        self.assertEqual(r.status, 200)
        data = json.loads(body.decode("utf-8"))
        got = {e["path"]: e["size"] for e in data["files"]}
        want = {k: len(v) for k, v in self.files.items()}
        self.assertEqual(got, want)
        self.assertEqual(data["skipped"], 0)
        self.assertTrue(all(isinstance(e["mtime"], int) for e in data["files"]))

    def test_list_subdirectory_paths_are_relative_to_root(self):
        r, body = self.req("GET", "/api/list?dir=sub")
        self.assertEqual(r.status, 200)
        self.assertEqual([e["path"] for e in json.loads(body)["files"]], ["sub/deep/x.log"])

    def test_list_empty_and_missing_directory(self):
        r, body = self.req("GET", "/api/list?dir=empty_dir")
        self.assertEqual(r.status, 200)
        self.assertEqual(json.loads(body)["files"], [])
        r, _ = self.req("GET", "/api/list?dir=nope")
        self.assertEqual(r.status, 404)
        r, _ = self.req("GET", "/api/list?dir=a.bin")
        self.assertEqual(r.status, 404)

    def test_list_rejects_traversal(self):
        for q in ("..", "../", "sub/../..", "%2e%2e", "sub/%2e%2e/%2e%2e", "/../", "sub\\x"):
            r, body = self.req("GET", "/api/list?dir=" + q)
            self.assertIn(r.status, (400, 404), q)
            self.assertNotIn(b"secret", body)

    def test_download_full_and_headers(self):
        r, body = self.req("GET", "/files/a.bin")
        self.assertEqual(r.status, 200)
        self.assertEqual(body, self.big)
        self.assertEqual(int(r.getheader("Content-Length")), len(self.big))
        self.assertEqual(r.getheader("Accept-Ranges"), "bytes")
        self.assertEqual(r.getheader("X-Content-Type-Options"), "nosniff")

    def test_download_unicode_and_quoted_names(self):
        r, body = self.req("GET", "/files/%E6%97%A5%E5%BF%97/%E4%BA%8B%E4%BB%B6.bin")
        self.assertEqual((r.status, body), (200, b"\x00\x01\x02" * 100))
        r, body = self.req("GET", "/files/we%22ird%20name.txt")
        self.assertEqual((r.status, body), (200, b"quoted"))

    def test_download_empty_file(self):
        r, body = self.req("GET", "/files/empty.bin")
        self.assertEqual((r.status, body), (200, b""))

    def test_range_requests(self):
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=1000-1999"})
        self.assertEqual(r.status, 206)
        self.assertEqual(body, self.big[1000:2000])
        self.assertEqual(r.getheader("Content-Range"), "bytes 1000-1999/%d" % len(self.big))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=%d-" % (len(self.big) - 10)})
        self.assertEqual((r.status, body), (206, self.big[-10:]))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=-25"})
        self.assertEqual((r.status, body), (206, self.big[-25:]))
        self.assertEqual(r.getheader("Content-Range"),
                         "bytes %d-%d/%d" % (len(self.big) - 25, len(self.big) - 1, len(self.big)))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=299990-999999"})
        self.assertEqual((r.status, body), (206, self.big[299990:]))
        self.assertEqual(int(r.getheader("Content-Length")), len(body))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=5-2"})
        self.assertEqual((r.status, body), (200, self.big))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=0-1,5-9"})
        self.assertEqual((r.status, body), (200, self.big))
        r, body = self.req("GET", "/files/a.bin", {"Range": "bytes=10-19", "If-Range": '"nomatch"'})
        self.assertEqual((r.status, body), (200, self.big))
        r, _ = self.req("GET", "/files/a.bin", {"Range": "bytes=%d-" % len(self.big)})
        self.assertEqual(r.status, 416)
        self.assertEqual(r.getheader("Content-Range"), "bytes */%d" % len(self.big))
        r, _ = self.req("GET", "/files/empty.bin", {"Range": "bytes=0-"})
        self.assertEqual(r.status, 416)
        r, _ = self.req("GET", "/files/a.bin", {"Range": "bytes=%d-" % (len(self.big) + 5)})
        self.assertEqual(r.status, 416)

    def test_head(self):
        r, body = self.req("HEAD", "/files/a.bin")
        self.assertEqual(r.status, 200)
        self.assertEqual(body, b"")
        self.assertEqual(int(r.getheader("Content-Length")), len(self.big))
        self.assertTrue(r.getheader("ETag"))

    def test_missing_directory_and_unknown_routes(self):
        for path in ("/files/nope.bin", "/files/sub", "/files/", "/files", "/etc/passwd",
                     "/index.html", "/api/other"):
            r, body = self.req("GET", path)
            self.assertEqual(r.status, 404, path)
            self.assertNotIn(b"root:", body)

    def test_methods(self):
        r, _ = self.req("POST", "/files/a.bin")
        self.assertEqual(r.status, 405)
        r, _ = self.req("DELETE", "/files/a.bin")
        self.assertEqual(r.status, 405)
        r, _ = self.req("POST", "/api/list?dir=")
        self.assertEqual(r.status, 405)

    def test_download_rejects_traversal(self):
        paths = ["/files/../secret.txt", "/files/sub/../../secret.txt", "/files/%2e%2e/secret.txt",
                 "/files/%2e%2e%2fsecret.txt", "/files/..%2fsecret.txt", "/files/sub/..%5c..%5csecret.txt",
                 "/files/./a.bin/../../secret.txt", "//files/../secret.txt"]
        for path in paths:
            r, body = self.req("GET", path)
            self.assertNotEqual(body, b"outside the root", path)
            self.assertIn(r.status, (301, 400, 403, 404), path)

    def test_keep_alive_after_chunked_list(self):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        try:
            for _ in range(3):
                r, body = self.req("GET", "/api/list?dir=", conn=c)
                self.assertEqual(r.status, 200)
                json.loads(body)
                r, body = self.req("GET", "/files/sub/deep/x.log", conn=c)
                self.assertEqual(body, b"line1\nline2\n")
        finally:
            c.close()

    def test_stats(self):
        r, body = self.req("GET", "/api/stats")
        self.assertEqual(r.status, 200)
        data = json.loads(body)
        self.assertIn("connections", json.dumps(data))

    def test_parallel_downloads(self):
        want = hashlib.sha256(self.big).hexdigest()
        results = []

        def worker():
            r, body = self.req("GET", "/files/a.bin")
            results.append((r.status, hashlib.sha256(body).hexdigest()))

        threads = [threading.Thread(target=worker) for _ in range(8)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(30)
        self.assertEqual(results, [(200, want)] * 8)

    def test_client_pull_and_resume(self):
        out = tempfile.mkdtemp(prefix="dsh_out_")
        try:
            os.makedirs(os.path.join(out, "x"))
            part = os.path.join(out, "a.bin")
            with open(part, "wb") as f:
                f.write(self.big[:123457])
            lines = []
            res = http_client.pull("127.0.0.1", self.port, "", out, log=lines.append)
            self.assertEqual(res["files"], len(self.files))
            self.assertEqual(res["skipped"], 0)
            for rel, data in self.files.items():
                with open(os.path.join(out, *rel.split("/")), "rb") as f:
                    self.assertEqual(f.read(), data, rel)
            self.assertEqual(res["bytes"], sum(len(v) for v in self.files.values()) - 123457)
            res = http_client.pull("127.0.0.1", self.port, "", out, log=lines.append)
            self.assertEqual(res["bytes"], 0)
        finally:
            shutil.rmtree(out, ignore_errors=True)

    def test_client_refuses_hostile_paths(self):
        for rel in ("../x", "/abs", "a//b", "a/./b", "a\\b", ""):
            with self.assertRaises(ValueError):
                http_client.local_path("/tmp/out", rel)

    def test_client_cli_reports_errors(self):
        self.assertEqual(http_client.main(["-i", "127.0.0.1", "-p", str(self.port), "-d", "nope",
                                           "-o", tempfile.gettempdir()]), 1)


class HttpServerLimitsTest(unittest.TestCase):
    def test_deep_tree_and_bad_names_are_counted_not_listed(self):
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
            subprocess.check_call(["make", "-C", HOST_DIR, "dataserver_http_c"], stdout=subprocess.DEVNULL)
            p = subprocess.Popen([BIN, base, str(port)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            p.stdout.readline()
            try:
                time.sleep(0.2)
                data = http_client.list_dir("127.0.0.1", port, "")
                self.assertEqual([e["path"] for e in data["files"]], ["ok.bin"])
                self.assertGreaterEqual(data["skipped"], 3)
            finally:
                p.terminate()
                p.wait(5)
                p.stdout.close()
        finally:
            shutil.rmtree(base, ignore_errors=True)

    def test_port_in_use_fails_cleanly(self):
        subprocess.check_call(["make", "-C", HOST_DIR, "dataserver_http_c"], stdout=subprocess.DEVNULL)
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        s.listen(1)
        port = s.getsockname()[1]
        try:
            r = subprocess.run([BIN, tempfile.gettempdir(), str(port)], capture_output=True, timeout=15)
            self.assertNotEqual(r.returncode, 0)
        finally:
            s.close()


if __name__ == "__main__":
    unittest.main()
