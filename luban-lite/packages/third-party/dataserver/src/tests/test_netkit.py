"""Host tests of the modules taken over from esp32_nat_router, run on the core of lwIP 2.1.2 of the SDK."""
import os
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
HOST = os.path.join(HERE, "..", "host")


class DhcpServerTest(unittest.TestCase):
    """The DHCP server of the cable side: offer, acknowledgement, the route in option 121, no gateway and no DNS,
    leases that run out, a port that is taken, settings that cannot be used (test_dhcps.c)."""

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "test_dhcps"], stdout=subprocess.DEVNULL)

    def test_the_server_on_the_core_of_lwip(self):
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, DS_NVS_FILE=os.path.join(d, "nvs.dat"))
            r = subprocess.run([os.path.join(HOST, "test_dhcps")], capture_output=True, text=True, env=env, timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout[-2000:])
        self.assertIn("FAILED: 0", r.stdout)


class CompatLayerAndModulesTest(unittest.TestCase):
    """ds_compat.c (what stands in for ESP-IDF) and the modules on it: the ring buffer of the packet capture, the
    fixed DHCP addresses, the firewall rules (test_netkit.c)."""

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "test_netkit"], stdout=subprocess.DEVNULL)

    def run_bench(self, nvs_file, *args):
        env = dict(os.environ, DS_NVS_FILE=nvs_file)
        return subprocess.run([os.path.join(HOST, "test_netkit")] + list(args), capture_output=True, text=True, env=env, timeout=120)

    def test_all_of_it(self):
        with tempfile.TemporaryDirectory() as d:
            r = self.run_bench(os.path.join(d, "nvs.dat"))
        self.assertEqual(r.returncode, 0, r.stdout[-2000:])
        self.assertIn("FAILED: 0", r.stdout)

    def test_the_store_survives_a_new_process(self):
        with tempfile.TemporaryDirectory() as d:
            f = os.path.join(d, "nvs.dat")
            w = self.run_bench(f, "nvs_write")
            self.assertEqual(w.returncode, 0, w.stdout[-1000:])
            r = self.run_bench(f, "nvs_read")
        self.assertEqual(r.returncode, 0, r.stdout[-1000:])
        self.assertIn("FAILED: 0", r.stdout)


class SyslogClientTest(unittest.TestCase):
    """The syslog client on the layer of ds_compat.c: log lines through the hook, the queue and the sender task to a
    UDP listener; levels; nothing while it is off or while the hotspot is down (test_syslog.c)."""

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "test_syslog"], stdout=subprocess.DEVNULL)

    def test_log_lines_reach_a_syslog_server(self):
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, DS_NVS_FILE=os.path.join(d, "nvs.dat"))
            r = subprocess.run([os.path.join(HOST, "test_syslog")], capture_output=True, text=True, env=env, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout[-2000:])
        self.assertIn("FAILED: 0", r.stdout)


class PacketCaptureTest(unittest.TestCase):
    """The packet capture: a client on port 19000 gets a pcap stream; modes off, ACL monitor, everything; the snap
    length; what happens when the client goes (test_pcap.c)."""

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "test_pcap"], stdout=subprocess.DEVNULL)

    def test_a_wireshark_client_gets_the_packets(self):
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, DS_NVS_FILE=os.path.join(d, "nvs.dat"))
            r = subprocess.run([os.path.join(HOST, "test_pcap")], capture_output=True, text=True, env=env, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout[-2000:])
        self.assertIn("FAILED: 0", r.stdout)


class ConsoleTest(unittest.TestCase):
    """The argtable subset and the table of console commands that stand in for esp_console (test_console.c), and the
    commands of cmd_router.c run by name against the modules behind them (test_router.c)."""

    @classmethod
    def setUpClass(cls):
        subprocess.check_call(["make", "-C", HOST, "test_console", "test_router"], stdout=subprocess.DEVNULL)

    def run_bench(self, name):
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, DS_NVS_FILE=os.path.join(d, "nvs.dat"))
            return subprocess.run([os.path.join(HOST, name)], capture_output=True, text=True, env=env, timeout=120)

    def test_argtable_and_the_table_of_commands(self):
        r = self.run_bench("test_console")
        self.assertEqual(r.returncode, 0, r.stdout[-2000:])
        self.assertIn("FAILED: 0", r.stdout)

    def test_the_commands_of_the_router_console(self):
        r = self.run_bench("test_router")
        self.assertEqual(r.returncode, 0, r.stdout[-2500:])
        self.assertIn("FAILED: 0", r.stdout)


if __name__ == "__main__":
    unittest.main()
