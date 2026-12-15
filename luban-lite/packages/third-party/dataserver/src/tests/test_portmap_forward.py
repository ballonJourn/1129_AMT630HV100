"""A TCP port map is carried out by the gateway: it listens on the address of e0 and connects to a client of the hotspot. Against the real server
(host/dataserver_api): e0 is 127.0.0.1, the hotspot is 127.0.0.2, the client of the hotspot is an echo server on 127.0.0.5."""
import os
import socket
import socketserver
import threading
import time
import unittest

from test_api import AP_LOOP, LAN_LOOP, ApiBase, free_port

ENV = {"DS_TEST_AP_IP": "127.0.0.2", "DS_TEST_UPLINK_IP": "127.0.0.1"}
CLIENT_IP = "127.0.0.5"


class Echo(socketserver.ThreadingTCPServer):
    """a client of the hotspot: it sends back what it gets, and when the other side has finished writing it finishes"""
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self, port):
        self.connections = 0
        super().__init__((CLIENT_IP, port), EchoHandler)
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def handle_error(self, request, client_address):
        pass


class EchoHandler(socketserver.BaseRequestHandler):
    def handle(self):
        self.server.connections += 1
        while True:
            try:
                d = self.request.recv(65536)
            except OSError:
                return
            if not d:
                return
            self.request.sendall(d)


def closed(sock, wait=4):
    sock.settimeout(wait)
    try:
        return sock.recv(10) == b""
    except ConnectionResetError:
        return True
    except socket.timeout:
        return False


class PortForwardTest(ApiBase):
    def setUp(self):
        super().setUp()
        self.echo_port = free_port()
        self.echo = Echo(self.echo_port)
        self.addCleanup(self.echo.server_close)
        self.addCleanup(self.echo.shutdown)
        self.ext = free_port()

    def map(self, **kw):
        body = {"proto": "TCP", "ext_port": self.ext, "int_ip": CLIENT_IP, "int_port": self.echo_port}
        body.update(kw)
        return self.call("POST", "/api/router/portmap", body)

    def connect(self, port=None):
        s = socket.create_connection(("127.0.0.1", port or self.ext), timeout=6)
        self.addCleanup(s.close)
        return s

    def roundtrip(self, data):
        s = self.connect()
        got = bytearray()

        def reader():
            while len(got) < len(data):
                d = s.recv(65536)
                if not d:
                    break
                got.extend(d)
        t = threading.Thread(target=reader)
        t.start()
        s.sendall(data)
        t.join(timeout=30)
        s.close()
        return bytes(got)

    def one_map(self):
        return self.call("GET", "/api/router/portmap")[1]["maps"][0]

    def test_a_tcp_map_passes_the_bytes_both_ways_unchanged(self):
        self.start(env=ENV)
        self.assertEqual(self.map(), (201, {"stored": True, "forwarded": True}))
        m = self.one_map()
        self.assertEqual((m["forwarded"], m["accepted"], m["refused"]), (True, 0, 0))
        data = os.urandom(400000)
        self.assertEqual(self.roundtrip(data), data)
        m = self.one_map()
        self.assertEqual((m["forwarded"], m["accepted"], m["refused"]), (True, 1, 0))
        self.assertEqual(self.echo.connections, 1)

    def test_the_client_that_finishes_writing_still_gets_the_rest(self):
        self.start(env=ENV)
        self.map()
        s = self.connect()
        s.sendall(b"hello")
        s.shutdown(socket.SHUT_WR)
        s.settimeout(6)
        got = b""
        while True:
            d = s.recv(100)
            if not d:
                break
            got += d
        self.assertEqual(got, b"hello")

    def test_deleting_the_map_closes_the_port(self):
        self.start(env=ENV)
        self.map()
        self.assertEqual(self.roundtrip(b"x"), b"x")
        self.assertEqual(self.call("DELETE", "/api/router/portmap?proto=TCP&ext_port=%d" % self.ext)[0], 200)
        time.sleep(0.4)
        with self.assertRaises(ConnectionRefusedError):
            socket.create_connection(("127.0.0.1", self.ext), timeout=3)

    def test_a_map_is_carried_out_again_after_a_restart(self):
        self.start(env=ENV)
        self.map()
        self.start(env=ENV)  # no POST this time: the table of the store is applied when e0 has its address
        self.assertEqual(self.one_map()["forwarded"], True)
        self.assertEqual(self.roundtrip(b"after the restart"), b"after the restart")

    def test_only_the_ethernet_side_is_let_in(self):
        self.start(env=ENV)
        self.map()
        # the same board, but now this machine is on the hotspot side: the map is carried out and turns the connection away at once
        self.start(zones=AP_LOOP, env=ENV)
        before = self.echo.connections
        s = self.connect()
        self.assertTrue(closed(s))
        time.sleep(0.3)
        self.assertEqual(self.echo.connections, before, "the client of the hotspot never saw it")
        self.start(zones=LAN_LOOP, env=ENV)
        self.assertEqual(self.roundtrip(b"back on the cable"), b"back on the cable")

    def test_the_connections_through_the_forwards_are_limited(self):
        self.start(env=ENV)
        self.map()
        held = []
        for _ in range(4):
            s = self.connect()
            s.sendall(b"x")
            s.settimeout(6)
            self.assertEqual(s.recv(1), b"x")
            held.append(s)
        fifth = self.connect()
        self.assertTrue(closed(fifth), "the fifth is turned away at once")
        self.assertEqual(self.one_map()["refused"], 1)
        held.pop().close()
        deadline = time.time() + 5
        ok = False
        while time.time() < deadline and not ok:  # the slot is free when the board has seen the close
            s = self.connect()
            s.sendall(b"y")
            s.settimeout(2)
            try:
                ok = s.recv(1) == b"y"
            except (socket.timeout, ConnectionResetError):
                ok = False
            s.close()
            time.sleep(0.1)
        self.assertTrue(ok, "after one is closed another is taken")

    def test_a_client_that_does_not_answer_closes_the_connection(self):
        self.start(env=ENV)
        self.map(int_port=free_port())  # nothing listens there
        s = self.connect()
        self.assertTrue(closed(s, 8))

    def test_a_port_that_is_taken_is_stored_and_not_forwarded(self):
        self.start(env=ENV)
        taker = socket.socket()
        taker.bind(("127.0.0.1", self.ext))
        taker.listen(1)
        self.addCleanup(taker.close)
        self.assertEqual(self.map(), (201, {"stored": True, "forwarded": False}))
        self.assertIs(self.one_map()["forwarded"], False)

    def test_a_udp_map_is_stored_and_not_forwarded(self):
        self.start(env=ENV)
        self.assertEqual(self.map(proto="UDP"), (201, {"stored": True, "forwarded": False}))
        j = self.call("GET", "/api/router/portmap")[1]
        self.assertEqual(j["forwarding"], {"tcp": True, "udp": False})
        self.assertEqual((j["maps"][0]["proto"], j["maps"][0]["forwarded"]), ("UDP", False))

    def test_several_maps_each_to_its_own_client(self):
        second = Echo(free_port())
        self.addCleanup(second.server_close)
        self.addCleanup(second.shutdown)
        self.start(env=ENV)
        ext2 = free_port()
        self.map()
        self.assertEqual(self.map(ext_port=ext2, int_port=second.server_address[1])[0], 201)
        self.assertEqual(self.roundtrip(b"one"), b"one")
        s = self.connect(ext2)
        s.sendall(b"two")
        s.settimeout(5)
        self.assertEqual(s.recv(3), b"two")
        self.assertEqual((self.echo.connections, second.connections), (1, 1))
        self.assertEqual(self.call("DELETE", "/api/router/portmap?all=1")[0], 200)
        time.sleep(0.4)
        for p in (self.ext, ext2):
            with self.assertRaises(ConnectionRefusedError):
                socket.create_connection(("127.0.0.1", p), timeout=3)


if __name__ == "__main__":
    unittest.main()
