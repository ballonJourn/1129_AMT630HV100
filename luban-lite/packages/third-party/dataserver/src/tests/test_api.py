"""The JSON interface of the router modules under /api/router on the web server of the gateway (ds_api.c, ds_api_fw.c), against the
real server (host/dataserver_api: dataserver.c with the modules of esp32_nat_router behind it, on the core of lwIP): login and zones,
every route with what it accepts and what it refuses, settings that survive a restart, and many requests at once."""
import hashlib
import http.client
import json
import os
import re
import shutil
import socket
import subprocess
import tempfile
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
HOST = os.path.join(os.path.dirname(HERE), "host")
SERVER = os.environ.get("DS_API_SERVER") or os.path.join(HOST, "dataserver_api")
PASSWORD = "Passw0rdTest1"
LAN_LOOP = "127.0.0.0/8,10.99.0.0/24"   # loopback is the Ethernet side
AP_LOOP = "10.99.0.0/24,127.0.0.0/8"    # loopback is the hotspot side
AP_NET = "192.168.169"                  # the hotspot of the server (main_host.c)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def digest_header(method, uri, challenge):
    f = dict(re.findall(r'(\w+)=\"?([^\",]+)\"?', challenge))
    h = lambda x: hashlib.md5(x.encode()).hexdigest()
    ha1 = h("admin:%s:%s" % (f["realm"], PASSWORD))
    ha2 = h("%s:%s" % (method, uri))
    cn, nc = "0a4f113b", "00000001"
    resp = h("%s:%s:%s:%s:auth:%s" % (ha1, f["nonce"], nc, cn, ha2))
    return ('Digest username="admin", realm="%s", nonce="%s", uri="%s", qop=auth, nc=%s, cnonce="%s", response="%s"'
            % (f["realm"], f["nonce"], uri, nc, cn, resp))


class Server:
    def __init__(self, nvs, zones, stations, extra_env=None):
        self.base = os.path.dirname(nvs)
        self.port = free_port()
        env = dict(os.environ, DS_NVS_FILE=nvs, **(extra_env or {}))
        if stations:
            env["DS_TEST_STATIONS"] = stations
        args = [SERVER, "-p", str(free_port()), "-r", self.base, "-H", str(self.port), "-R", "-T", "4",
                "-C", os.path.join(self.base, "relay.json"), "-S", str(free_port()), "-L",
                "-P", os.path.join(self.base, "login"), "-W", PASSWORD, "-Z", zones]
        self.out = open(os.path.join(self.base, "server.out"), "w+")
        self.proc = subprocess.Popen(args, stdout=self.out, stderr=subprocess.STDOUT, text=True, env=env)
        for _ in range(100):  # the log lines of the modules come first, READY when the port is open
            self.out.seek(0)
            if "READY" in self.out.read():
                break
            if self.proc.poll() is not None:
                break
            time.sleep(0.1)
        self.out.seek(0)
        text = self.out.read()
        if "READY" not in text:
            raise RuntimeError("the server did not start: %s" % text[-800:])
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(timeout=10)
        self.out.close()


class ApiBase(unittest.TestCase):
    """a server of its own for every test, the settings in a file that a restart finds again, and calls with the digest login"""


    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, os.path.basename(SERVER)], stdout=subprocess.DEVNULL)

    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="dsapi_")
        self.addCleanup(shutil.rmtree, self.dir, True)
        self.nvs = os.path.join(self.dir, "nvs.dat")
        self.servers = []
        self.addCleanup(self.stop_all)
        self.srv = None

    def stop_all(self):
        for s in self.servers:
            s.stop()

    def start(self, zones=LAN_LOOP, stations=None, env=None):
        if self.srv is not None:
            self.srv.stop()
        self.srv = Server(self.nvs, zones, stations, env)
        self.servers.append(self.srv)
        return self.srv

    def restart(self, **kw):
        return self.start(**kw)

    def call(self, method, path, body=None, auth=True, ctype="application/json", port=None):
        """(status, answer): the login is asked for with a request without a body first, as an app must do"""
        port = port or self.srv.port
        data = None
        if body is not None:
            data = body if isinstance(body, (bytes, str)) else json.dumps(body)
            data = data.encode() if isinstance(data, str) else data
        hdrs = {"Content-Type": ctype} if data is not None else {}
        if auth:
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
            c.request(method, path)
            r = c.getresponse()
            r.read()
            c.close()
            if r.status == 401:
                hdrs["Authorization"] = digest_header(method, path, r.getheader("WWW-Authenticate"))
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=20)
        c.request(method, path, body=data, headers=hdrs)
        r = c.getresponse()
        raw = r.read()
        c.close()
        try:
            return r.status, json.loads(raw)
        except ValueError:
            return r.status, raw



class ApiTest(ApiBase):
    GET_ROUTES = ["/api/router", "/api/router/syslog", "/api/router/log", "/api/router/acl", "/api/router/portmap",
                  "/api/router/dhcp", "/api/router/dhcp/reservations", "/api/router/pcap", "/api/router/clients"]

    # ------------------------------------------------------------------ login and zones
    def test_every_route_needs_the_login(self):
        self.start()
        for path in self.GET_ROUTES:
            self.assertEqual(self.call("GET", path, auth=False)[0], 401, path)
            self.assertEqual(self.call("GET", path)[0], 200, path)

    def test_every_route_is_for_the_ethernet_side_only(self):
        self.start(zones=AP_LOOP)
        for path in self.GET_ROUTES:
            self.assertEqual(self.call("GET", path)[0], 403, path)
            self.assertEqual(self.call("POST", path, {"x": 1})[0], 403, path)
            self.assertEqual(self.call("DELETE", path + "?all=1")[0], 403, path)

    def test_a_wrong_password_is_no_login(self):
        self.start()
        c = http.client.HTTPConnection("127.0.0.1", self.srv.port, timeout=10)
        c.request("GET", "/api/router/acl")
        r = c.getresponse()
        r.read()
        c.close()
        bad = digest_header("GET", "/api/router/acl", r.getheader("WWW-Authenticate")).replace("response=\"", "response=\"0")
        c = http.client.HTTPConnection("127.0.0.1", self.srv.port, timeout=10)
        c.request("GET", "/api/router/acl", headers={"Authorization": bad})
        self.assertEqual(c.getresponse().status, 401)
        c.close()

    def test_a_change_needs_json_and_a_method_that_exists(self):
        self.start()
        for path in ("/api/router/acl", "/api/router/portmap", "/api/router/dhcp", "/api/router/dhcp/reservations", "/api/router/pcap",
                     "/api/router/clients", "/api/router/syslog", "/api/router/log"):
            self.assertEqual(self.call("POST", path, "enabled=1", ctype="application/x-www-form-urlencoded")[0], 415, path)
            self.assertEqual(self.call("POST", path, "not json")[0], 400, path)
            self.assertEqual(self.call("POST", path, "[1,2]")[0], 400, path)
            self.assertEqual(self.call("PUT", path, {"a": 1})[0], 405, path)
        self.assertEqual(self.call("POST", "/api/router", {"a": 1})[0], 405)
        self.assertEqual(self.call("DELETE", "/api/router/syslog")[0], 405)

    # ------------------------------------------------------------------ status
    def test_status_says_what_there_is(self):
        self.start()
        status, j = self.call("GET", "/api/router")
        self.assertEqual(status, 200)
        self.assertEqual(j["product"], "d211-adas gateway")
        self.assertGreaterEqual(j["uptime_s"], 0)
        self.assertIn("free_heap", j)
        self.assertEqual(j["hotspot"], {"up": True, "ip": AP_NET + ".1"})
        self.assertIs(j["nat"], False)
        self.assertEqual(j["forwards"], {"tcp": True, "udp": False})
        self.assertEqual(sorted(j["modules"]), ["clients", "dhcp", "firewall", "log", "pcap", "portmap", "syslog"])
        self.assertTrue(all(j["modules"].values()))

    # ------------------------------------------------------------------ syslog and log
    def test_syslog_is_set_and_kept(self):
        self.start()
        self.assertEqual(self.call("GET", "/api/router/syslog")[1], {"enabled": False, "server": "", "port": 514, "default_port": 514})
        status, j = self.call("POST", "/api/router/syslog", {"enabled": True, "server": "192.168.1.5", "port": 5514})
        self.assertEqual((status, j["enabled"], j["server"], j["port"]), (200, True, "192.168.1.5", 5514))
        self.restart()
        j = self.call("GET", "/api/router/syslog")[1]
        self.assertEqual((j["enabled"], j["server"], j["port"]), (True, "192.168.1.5", 5514))
        status, j = self.call("POST", "/api/router/syslog", {"enabled": False})
        self.assertEqual((status, j["enabled"]), (200, False))
        self.restart()
        self.assertIs(self.call("GET", "/api/router/syslog")[1]["enabled"], False)
        # the port is left out: the usual one
        self.assertEqual(self.call("POST", "/api/router/syslog", {"enabled": 1, "server": "logs.example"})[1]["port"], 514)

    def test_syslog_refuses_what_does_not_fit(self):
        self.start()
        for body in ({}, {"enabled": "maybe"}, {"enabled": True}, {"enabled": True, "server": ""}, {"enabled": True, "server": "a b"},
                     {"enabled": True, "server": "x" * 70}, {"enabled": True, "server": "h", "port": 0},
                     {"enabled": True, "server": "h", "port": 70000}, {"enabled": True, "server": "h", "port": "x"},
                     {"enabled": True, "server": "h;rm"}):
            self.assertEqual(self.call("POST", "/api/router/syslog", body)[0], 400, body)
        self.assertIs(self.call("GET", "/api/router/syslog")[1]["enabled"], False)

    def test_the_log_level_is_a_filter_that_is_kept(self):
        self.start()
        j = self.call("GET", "/api/router/log")[1]
        self.assertEqual(j["levels"], ["none", "error", "warn", "info", "debug", "verbose"])
        self.assertEqual(self.call("POST", "/api/router/log", {"level": "warn"})[1]["default"], "warn")
        self.assertEqual(self.call("POST", "/api/router/log", {"level": 4})[1]["default"], "debug")
        j = self.call("POST", "/api/router/log", {"level": "error", "tag": "gateway"})[1]
        self.assertEqual((j["tag"], j["level"], j["default"]), ("gateway", "error", "debug"))
        self.assertEqual(self.call("GET", "/api/router/log?tag=gateway")[1]["level"], "error")
        self.assertEqual(self.call("GET", "/api/router/log?tag=other")[1]["level"], "debug")
        self.restart()
        j = self.call("GET", "/api/router/log")[1]
        self.assertEqual(j["default"], "debug", "the level of all tags is kept")
        self.assertEqual(self.call("GET", "/api/router/log?tag=gateway")[1]["level"], "debug", "the level of one tag is not")
        for body in ({}, {"level": "loud"}, {"level": 9}, {"level": "info", "tag": ""}, {"level": "info", "tag": "x" * 30}, {"level": "info", "tag": "a b"}):
            self.assertEqual(self.call("POST", "/api/router/log", body)[0], 400, body)
        self.assertEqual(self.call("GET", "/api/router/log?tag=a%20b")[0], 400)

    # ------------------------------------------------------------------ firewall
    RULE = {"list": "to_ap", "proto": "TCP", "src": AP_NET + ".0/24", "dst": "192.168.1.2/32", "dport": 80, "action": "deny"}

    def acl(self):
        return {l["name"]: l for l in self.call("GET", "/api/router/acl")[1]["lists"]}

    def test_the_firewall_has_four_lists_and_none_has_rules(self):
        self.start()
        status, j = self.call("GET", "/api/router/acl")
        self.assertEqual((status, j["max_rules"]), (200, 16))
        self.assertEqual(sorted(l["name"] for l in j["lists"]), ["from_ap", "from_esp", "to_ap", "to_esp"])
        for l in j["lists"]:
            self.assertEqual((l["rules"], l["stats"]), ([], {"allowed": 0, "denied": 0, "no_match": 0}))

    def test_a_rule_is_added_as_typed_and_kept(self):
        self.start()
        status, j = self.call("POST", "/api/router/acl", self.RULE)
        self.assertEqual((status, j), (201, {"list": "to_ap", "index": 0, "count": 1}))
        r = self.acl()["to_ap"]["rules"][0]
        # the destination is an address and the source has no port: it was once read the other way round
        self.assertEqual(r, {"index": 0, "proto": "TCP", "src": AP_NET + ".0/24", "sport": 0, "dst": "192.168.1.2", "dport": 80,
                             "action": "deny", "monitor": False, "hits": 0})
        j = self.call("POST", "/api/router/acl", {"list": "from_esp", "proto": "udp", "src": "any", "dst": "192.168.4.0/24", "sport": 22,
                                                  "action": "ALLOW_MONITOR"})[1]
        self.assertEqual(j["index"], 0)
        r = self.acl()["from_esp"]["rules"][0]
        self.assertEqual((r["proto"], r["src"], r["sport"], r["dst"], r["dport"], r["action"], r["monitor"]),
                         ("UDP", "any", 22, "192.168.4.0/24", 0, "allow", True))
        self.restart()
        self.assertEqual(self.acl()["to_ap"]["rules"][0]["dport"], 80)
        self.assertEqual(self.acl()["from_esp"]["rules"][0]["sport"], 22)

    def test_rules_are_numbered_in_order_and_numbers_move_up_when_one_goes(self):
        self.start()
        for port in (1, 2, 3):
            self.assertEqual(self.call("POST", "/api/router/acl", dict(self.RULE, dport=port))[1]["index"], port - 1)
        self.assertEqual(self.call("DELETE", "/api/router/acl?list=to_ap&index=1")[0], 200)
        self.assertEqual([r["dport"] for r in self.acl()["to_ap"]["rules"]], [1, 3])
        self.assertEqual([r["index"] for r in self.acl()["to_ap"]["rules"]], [0, 1])
        self.assertEqual(self.call("DELETE", "/api/router/acl?list=to_ap&index=5")[0], 404)
        self.restart()
        self.assertEqual([r["dport"] for r in self.acl()["to_ap"]["rules"]], [1, 3], "the removal is kept")
        self.assertEqual(self.call("DELETE", "/api/router/acl?list=to_ap&all=1")[0], 200)
        self.assertEqual(self.acl()["to_ap"]["rules"], [])
        self.restart()
        self.assertEqual(self.acl()["to_ap"]["rules"], [])

    def test_the_firewall_refuses_what_does_not_fit_and_adds_nothing(self):
        self.start()
        bad = [dict(self.RULE, list="nowhere"), {k: v for k, v in self.RULE.items() if k != "list"},
               dict(self.RULE, proto="GRE"), {k: v for k, v in self.RULE.items() if k != "proto"},
               dict(self.RULE, src="300.1.1.1"), dict(self.RULE, dst="192.168.1.2/33"), dict(self.RULE, dst="nobody"),
               dict(self.RULE, dport=70000), dict(self.RULE, dport=-1), dict(self.RULE, sport="x"),
               dict(self.RULE, proto="ICMP"), dict(self.RULE, proto="IP", sport=5),
               {k: v for k, v in self.RULE.items() if k != "action"}, dict(self.RULE, action="maybe")]
        for body in bad:
            self.assertEqual(self.call("POST", "/api/router/acl", body)[0], 400, body)
        self.assertEqual(sum(len(l["rules"]) for l in self.acl().values()), 0)
        for q in ("", "?list=nowhere&index=0", "?list=to_ap", "?list=to_ap&index=x", "?list=to_ap&index=99", "?index=0", "?list=to_ap&all=0"):
            self.assertEqual(self.call("DELETE", "/api/router/acl" + q)[0], 400, q)

    def test_a_list_holds_sixteen_rules(self):
        self.start()
        for port in range(1, 17):
            self.assertEqual(self.call("POST", "/api/router/acl", dict(self.RULE, dport=port))[0], 201)
        self.assertEqual(self.call("POST", "/api/router/acl", dict(self.RULE, dport=17))[0], 507)
        self.assertEqual(len(self.acl()["to_ap"]["rules"]), 16)
        self.assertEqual(self.call("POST", "/api/router/acl", dict(self.RULE, list="from_ap"))[0], 201, "another list has its own room")

    def test_a_rule_may_name_a_fixed_address(self):
        self.start()
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:00:31", "ip": AP_NET + ".40", "name": "cam"})[0], 201)
        self.assertEqual(self.call("POST", "/api/router/acl", dict(self.RULE, src="cam", dst="any", dport=0))[0], 201)
        r = self.acl()["to_ap"]["rules"][0]
        self.assertEqual((r["src"], r["dst"]), (AP_NET + ".40", "any"))

    # ------------------------------------------------------------------ port maps
    MAP = {"proto": "TCP", "ext_port": 8080, "int_ip": AP_NET + ".5", "int_port": 80}

    def test_a_port_map_is_stored_and_says_that_it_does_not_forward_yet(self):
        self.start()
        self.assertEqual(self.call("GET", "/api/router/portmap")[1], {"forwarding": {"tcp": True, "udp": False}, "max": 32, "maps": []})
        status, j = self.call("POST", "/api/router/portmap", self.MAP)
        self.assertEqual((status, j), (201, {"stored": True, "forwarded": False}), "e0 has no address here: stored, not forwarding yet")
        self.assertEqual(self.call("GET", "/api/router/portmap")[1]["maps"],
                         [{"proto": "TCP", "ext_port": 8080, "int_ip": AP_NET + ".5", "int_port": 80, "iface": "uplink", "forwarded": False,
                           "accepted": 0, "refused": 0}])
        self.restart()
        self.assertEqual(len(self.call("GET", "/api/router/portmap")[1]["maps"]), 1, "kept")
        self.assertEqual(self.call("DELETE", "/api/router/portmap?proto=TCP&ext_port=8080")[0], 200)
        self.assertEqual(self.call("GET", "/api/router/portmap")[1]["maps"], [])
        self.assertEqual(self.call("DELETE", "/api/router/portmap?proto=TCP&ext_port=8080")[0], 404)
        self.restart()
        self.assertEqual(self.call("GET", "/api/router/portmap")[1]["maps"], [])

    def test_port_maps_refuse_what_does_not_fit(self):
        self.start()
        self.assertEqual(self.call("POST", "/api/router/portmap", self.MAP)[0], 201)
        self.assertEqual(self.call("POST", "/api/router/portmap", dict(self.MAP, int_port=81))[0], 409, "the same external port twice")
        self.assertEqual(self.call("POST", "/api/router/portmap", dict(self.MAP, proto="UDP", int_port=81))[0], 201, "UDP is another port")
        fresh = dict(self.MAP, ext_port=9001)  # a port that is not mapped yet: only the fault under test can be the reason
        for body in (dict(fresh, proto="SCTP"), dict(fresh, ext_port=0), dict(fresh, ext_port=65536), dict(fresh, int_port="x"),
                     dict(fresh, int_port=0), dict(fresh, int_ip="10.9.9.9"), dict(fresh, int_ip="nobody"),
                     {k: v for k, v in fresh.items() if k != "int_ip"}, {k: v for k, v in fresh.items() if k != "proto"}):
            self.assertEqual(self.call("POST", "/api/router/portmap", body)[0], 400, body)
        self.assertEqual(len(self.call("GET", "/api/router/portmap")[1]["maps"]), 2, "nothing of that was added")
        for q in ("", "?proto=TCP", "?ext_port=1", "?proto=XX&ext_port=1", "?proto=TCP&ext_port=0"):
            self.assertEqual(self.call("DELETE", "/api/router/portmap" + q)[0], 400, q)
        self.assertEqual(self.call("DELETE", "/api/router/portmap?all=1")[0], 200)
        self.assertEqual(self.call("GET", "/api/router/portmap")[1]["maps"], [])

    # ------------------------------------------------------------------ DHCP
    def reservations(self):
        return self.call("GET", "/api/router/dhcp/reservations")[1]["reservations"]

    def test_a_fixed_address_is_added_changed_and_removed(self):
        self.start()
        self.assertEqual(self.reservations(), [])
        res = {"mac": "02:00:00:00:00:21", "ip": AP_NET + ".50", "name": "phone-1"}
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", res)[0], 201)
        self.assertEqual(self.reservations(), [{"mac": "02:00:00:00:00:21", "ip": AP_NET + ".50", "name": "phone-1", "blocked": False}])
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", dict(res, ip=AP_NET + ".51"))[0], 200, "the same MAC again changes the entry")
        self.assertEqual(self.reservations()[0]["ip"], AP_NET + ".51")
        self.restart()
        self.assertEqual(self.reservations()[0]["name"], "phone-1", "kept")
        self.assertEqual(self.call("DELETE", "/api/router/dhcp/reservations?mac=02:00:00:00:00:21")[0], 200)
        self.assertEqual(self.reservations(), [])
        self.assertEqual(self.call("DELETE", "/api/router/dhcp/reservations?mac=02:00:00:00:00:21")[0], 404)
        self.restart()
        self.assertEqual(self.reservations(), [])

    def test_a_client_can_be_blocked(self):
        self.start()
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02-00-00-00-00-22", "blocked": True, "name": "intruder"})[0], 201)
        self.assertEqual(self.reservations(), [{"mac": "02:00:00:00:00:22", "ip": None, "name": "intruder", "blocked": True}])
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:00:23", "blocked": True, "ip": AP_NET + ".9"})[0], 400)

    def test_fixed_addresses_refuse_what_does_not_fit(self):
        self.start()
        ok = {"mac": "02:00:00:00:00:21", "ip": AP_NET + ".50"}
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", ok)[0], 201)
        bad = [{"ip": AP_NET + ".51"}, dict(ok, mac="02:00:00:00"), dict(ok, mac="zz:00:00:00:00:21"), dict(ok, mac="02:00:00:00:00:2"),
               {"mac": "02:00:00:00:00:24"}, dict(ok, mac="02:00:00:00:00:24", ip="10.9.9.9"), dict(ok, mac="02:00:00:00:00:24", ip="1.2.3"),
               dict(ok, mac="02:00:00:00:00:24", ip="0.0.0.0"), dict(ok, mac="02:00:00:00:00:24", ip=AP_NET + ".51", name="a b"),
               dict(ok, mac="02:00:00:00:00:24", ip=AP_NET + ".51", name="n" * 40), dict(ok, mac="02:00:00:00:00:24", ip=AP_NET + ".51", blocked="x")]
        for body in bad:
            self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", body)[0], 400, body)
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", dict(ok, mac="02:00:00:00:00:24"))[0], 409, "kept for another client")
        self.assertEqual(len(self.reservations()), 1)
        for q in ("", "?mac=nonsense", "?mac="):
            self.assertEqual(self.call("DELETE", "/api/router/dhcp/reservations" + q)[0], 400, q)

    def test_the_table_of_fixed_addresses_has_a_limit_and_says_which(self):
        self.start()
        room = self.call("GET", "/api/router/dhcp/reservations")[1]["max"]
        self.assertEqual(room, self.call("GET", "/api/router/dhcp")[1]["max_reservations"])
        self.assertGreaterEqual(room, 5)
        for i in range(room):
            self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:01:%02x" % i, "ip": AP_NET + ".%d" % (60 + i)})[0], 201)
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:01:ff", "ip": AP_NET + ".99"})[0], 507)
        self.assertEqual(self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:01:03", "ip": AP_NET + ".98"})[0], 200, "a change needs no place")
        self.assertEqual(len(self.reservations()), room)

    def test_dhcp_shows_the_table_and_the_setting_known_clients_only(self):
        self.start()
        j = self.call("GET", "/api/router/dhcp")[1]
        self.assertEqual((j["known_only"], j["leases"], j["reservations"]), (False, [], []))
        self.assertGreaterEqual(j["max_reservations"], 5)
        self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:00:21", "ip": AP_NET + ".50"})
        self.assertEqual(len(self.call("GET", "/api/router/dhcp")[1]["reservations"]), 1)
        self.assertIs(self.call("POST", "/api/router/dhcp", {"known_only": True})[1]["known_only"], True)
        self.restart()
        self.assertIs(self.call("GET", "/api/router/dhcp")[1]["known_only"], True, "kept")
        self.assertIs(self.call("POST", "/api/router/dhcp", {"known_only": 0})[1]["known_only"], False)
        for body in ({}, {"known_only": "maybe"}, {"known_only": 2}):
            self.assertEqual(self.call("POST", "/api/router/dhcp", body)[0], 400, body)

    # ------------------------------------------------------------------ capture
    def test_the_capture_is_set_and_says_how_it_stands(self):
        self.start()
        j = self.call("GET", "/api/router/pcap")[1]
        self.assertEqual((j["mode"], j["port"], j["client_connected"], j["captured"], j["dropped"]), ("off", 19000, False, 0, 0))
        self.assertEqual(j["snaplen"], 96)
        j = self.call("POST", "/api/router/pcap", {"snaplen": 128})[1]
        self.assertEqual((j["snaplen"], j["mode"]), (128, "off"))
        j = self.call("POST", "/api/router/pcap", {"mode": "acl"})[1]
        self.assertEqual((j["mode"], j["snaplen"]), ("acl-monitor", 128))
        j = self.call("POST", "/api/router/pcap", {"mode": "promisc", "snaplen": 200})[1]
        self.assertEqual((j["mode"], j["snaplen"]), ("promiscuous", 200))
        self.assertEqual(self.call("POST", "/api/router/pcap", {"mode": "off"})[1]["mode"], "off")

    def test_the_capture_refuses_what_does_not_fit(self):
        self.start()
        for body in ({}, {"mode": "all"}, {"mode": 1}, {"snaplen": 10}, {"snaplen": 5000}, {"snaplen": "x"}, {"mode": "acl", "snaplen": 1}):
            self.assertEqual(self.call("POST", "/api/router/pcap", body)[0], 400, body)
        j = self.call("GET", "/api/router/pcap")[1]
        self.assertEqual((j["mode"], j["snaplen"]), ("off", 96), "a request that is refused changes nothing, not even half of it")

    # ------------------------------------------------------------------ clients of the hotspot
    def test_the_clients_of_the_hotspot_and_their_counters(self):
        self.start(stations="02:00:00:00:00:41=-40,02:00:00:00:00:42=-71")
        self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:00:41", "ip": AP_NET + ".50", "name": "dashcam"})
        j = self.call("GET", "/api/router/clients")[1]
        self.assertIs(j["stats_enabled"], False)
        by_mac = {c["mac"]: c for c in j["clients"]}
        self.assertEqual(sorted(by_mac), ["02:00:00:00:00:41", "02:00:00:00:00:42"])
        self.assertEqual((by_mac["02:00:00:00:00:41"]["rssi"], by_mac["02:00:00:00:00:41"]["name"]), (-40, "dashcam"))
        self.assertEqual((by_mac["02:00:00:00:00:42"]["rssi"], by_mac["02:00:00:00:00:42"]["name"]), (-71, ""))
        self.assertNotIn("bytes_sent", by_mac["02:00:00:00:00:41"])
        self.assertIs(self.call("POST", "/api/router/clients", {"stats": True})[1]["stats_enabled"], True)
        self.restart(stations="02:00:00:00:00:41=-40")
        self.assertIs(self.call("GET", "/api/router/clients")[1]["stats_enabled"], True, "kept")
        self.assertEqual(len(self.call("GET", "/api/router/clients")[1]["clients"]), 1)
        self.assertEqual(self.call("POST", "/api/router/clients", {"reset": True})[0], 200)
        self.assertEqual(self.call("POST", "/api/router/clients", {"stats": False})[1]["stats_enabled"], False)
        for body in ({}, {"stats": "maybe"}, {"reset": 0}):
            self.assertEqual(self.call("POST", "/api/router/clients", body)[0], 400, body)

    def test_the_address_of_a_client_of_the_hotspot_comes_from_the_arp_table(self):
        # the hotspot has the DHCP server of the SDK, whose leases the gateway does not see: lwIP knows the neighbour by its ARP entry
        self.start(stations="02:00:00:00:00:61=-45@%s.23,02:00:00:00:00:62=-70" % AP_NET)
        by_mac = {c["mac"]: c for c in self.call("GET", "/api/router/clients")[1]["clients"]}
        self.assertEqual(by_mac["02:00:00:00:00:61"]["ip"], AP_NET + ".23")
        self.assertEqual(by_mac["02:00:00:00:00:61"]["rssi"], -45)
        self.assertIsNone(by_mac["02:00:00:00:00:62"]["ip"], "a client that lwIP has not met has no address")

    # ------------------------------------------------------------------ many at once
    def test_many_requests_at_once_leave_the_tables_whole(self):
        self.start()
        failures = []
        statuses = set()

        def worker(n):
            try:
                for i in range(20):
                    port = 1 + (n * 20 + i) % 60
                    st = self.call("POST", "/api/router/acl", dict(self.RULE, dport=port, list=("to_ap", "from_ap")[n % 2]))[0]
                    statuses.add(st)
                    self.call("GET", "/api/router/acl")
                    self.call("DELETE", "/api/router/acl?list=%s&index=0" % ("to_ap", "from_ap")[n % 2])
                    st = self.call("POST", "/api/router/dhcp/reservations", {"mac": "02:00:00:00:02:%02x" % (n * 20 + i), "ip": AP_NET + ".%d" % (100 + n)})[0]
                    statuses.add(st)
                    self.call("DELETE", "/api/router/dhcp/reservations?mac=02:00:00:00:02:%02x" % (n * 20 + i))
                    self.call("GET", "/api/router/portmap")
                    self.call("POST", "/api/router/pcap", {"snaplen": 64 + i})
            except Exception as e:  # pragma: no cover
                failures.append(repr(e))
        threads = [threading.Thread(target=worker, args=(n,)) for n in range(6)]
        for t in threads:
            t.start()
        for t in threads:
            t.join(timeout=120)
        self.assertEqual(failures, [])
        self.assertTrue(statuses <= {201, 200, 409, 507}, statuses)
        j = self.call("GET", "/api/router/acl")[1]
        for l in j["lists"]:
            self.assertEqual([r["index"] for r in l["rules"]], list(range(len(l["rules"]))), "the numbers have no gap")
        self.assertEqual(self.call("DELETE", "/api/router/acl?list=to_ap&all=1")[0], 200)
        self.restart()
        j = self.call("GET", "/api/router/acl")[1]
        self.assertEqual(sum(len(l["rules"]) for l in j["lists"] if l["name"] == "to_ap"), 0, "what was saved last is what is there after the restart")


if __name__ == "__main__":
    unittest.main()
