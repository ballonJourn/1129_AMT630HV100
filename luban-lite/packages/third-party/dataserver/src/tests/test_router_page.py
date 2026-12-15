"""The page /router: what the server sends for it, that the C header is the page, and the page worked in jsdom against the real server."""
import os
import re
import subprocess
import tempfile
import unittest
import urllib.request

import test_api
from test_api import AP_LOOP, LAN_LOOP, ApiBase

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.dirname(HERE)
PAGE = open(os.path.join(SRC, "router_page.html"), "rb").read()


def jsdom_ready():
    if os.path.isdir(os.path.join(HERE, "node_modules", "jsdom")):
        return True
    try:
        subprocess.run(["npm", "install", "--no-audit", "--no-fund", "--silent"], cwd=HERE, timeout=240, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.SubprocessError):
        return False
    return os.path.isdir(os.path.join(HERE, "node_modules", "jsdom"))


class RouterPageTest(ApiBase):
    def test_the_header_is_the_page(self):
        self.assertEqual(subprocess.call(["python3", os.path.join(SRC, "gen_router_page.py"), "--check"]), 0,
                         "ds_router_page.h is not made from router_page.html: run gen_router_page.py")

    def test_the_page_has_nothing_that_turns_text_into_markup(self):
        text = PAGE.decode()
        for bad in ("innerHTML", "outerHTML", "insertAdjacentHTML", "document.write", "eval(", "new Function", "setTimeout(\"", "javascript:"):
            self.assertNotIn(bad, text)
        self.assertNotRegex(text, r"<(script|link|img|iframe)[^>]+\b(src|href)=\"https?:")  # nothing is loaded from elsewhere

    def test_the_page_is_for_the_ethernet_side_and_needs_the_login(self):
        self.start()
        self.assertEqual(self.call("GET", "/router", auth=False)[0], 401)
        status, body = self.call("GET", "/router")
        self.assertEqual((status, body), (200, PAGE))
        self.assertEqual(self.call("POST", "/router", {"a": 1})[0], 405)
        self.start(zones=AP_LOOP)
        self.assertEqual(self.call("GET", "/router")[0], 403)

    def test_the_page_is_sent_with_headers_that_keep_it_to_itself(self):
        import http.client
        self.start()
        c = http.client.HTTPConnection("127.0.0.1", self.srv.port, timeout=10)
        c.request("GET", "/router")
        r = c.getresponse()
        r.read()
        c.close()
        hdr = test_api.digest_header("GET", "/router", r.getheader("WWW-Authenticate"))
        c = http.client.HTTPConnection("127.0.0.1", self.srv.port, timeout=10)
        c.request("GET", "/router", headers={"Authorization": hdr})
        r = c.getresponse()
        r.read()
        h = {k.lower(): v for k, v in r.getheaders()}
        c.close()
        self.assertTrue(h["content-type"].startswith("text/html"))
        csp = h["content-security-policy"]
        for part in ("default-src 'none'", "connect-src 'self'", "frame-ancestors 'none'", "base-uri 'none'", "form-action 'none'"):
            self.assertIn(part, csp)
        self.assertEqual((h["x-frame-options"], h["x-content-type-options"], h["cache-control"]), ("DENY", "nosniff", "no-store"))
        self.assertEqual(int(h["content-length"]), len(PAGE))

    @unittest.skipUnless(subprocess.call(["which", "node"], stdout=subprocess.DEVNULL) == 0, "node is not here")
    def test_the_page_works_against_the_real_server(self):
        if not jsdom_ready():
            self.skipTest("jsdom is not installed and could not be (npm install in src/tests)")
        self.start(stations="02:00:00:00:00:41=-40,02:00:00:00:00:42=-71")
        r = subprocess.run(["node", os.path.join(HERE, "router_page_test.js"), "http://127.0.0.1:%d" % self.srv.port, test_api.PASSWORD],
                           capture_output=True, text=True, timeout=240, cwd=HERE)
        self.assertEqual(r.returncode, 0, r.stdout[-3000:] + r.stderr[-1500:])
        self.assertIn("FAILED: 0", r.stdout)


if __name__ == "__main__":
    unittest.main()
