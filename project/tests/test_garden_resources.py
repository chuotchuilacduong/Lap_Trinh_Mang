"""Run after make all: python3 tests/test_garden_resources.py."""
from contextlib import contextmanager
from pathlib import Path
import socket
import socketserver
import subprocess
import tempfile
import threading
import time
import unittest

PROJECT = Path(__file__).resolve().parents[1]


def free_port(kind=socket.SOCK_STREAM):
    with socket.socket(socket.AF_INET, kind) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def request(port, command):
    with socket.create_connection(("127.0.0.1", port), timeout=2) as sock:
        sock.sendall((command + "\r\n").encode())
        with sock.makefile("r") as response:
            line = response.readline().strip()
    assert line.startswith("200 "), line
    return line[4:]


def report(directory, devices, garden="Test"):
    data = Path(directory) / "data"
    data.mkdir(exist_ok=True)
    (data / "app_id").write_text("REPORT-APP\n")
    (data / "gardens.txt").write_text("G|Test|Local\nG|Other|Other\n" + "".join(
        f"D|{g}|{device_id}|{kind}|127.0.0.1|{port}|{token}\n"
        for g, device_id, kind, port, token in devices))
    selection = 1 if garden == "Test" else 2
    result = subprocess.run([str(PROJECT / "bin/controller"), "-d", str(data)],
                            input=f"1\n8\n{selection}\n0\n0\n", text=True,
                            capture_output=True, timeout=15, check=True)
    return result.stdout, (data / "gardens.txt").read_text()


@contextmanager
def fake_device(response):
    # Deterministic malformed INFO responses are difficult to produce with a valid simulator.
    class Handler(socketserver.StreamRequestHandler):
        def handle(self):
            for command in self.rfile:
                if command.startswith(b"INFO "):
                    self.wfile.write((response + "\r\n").encode())
                    self.wfile.flush()
                elif command.startswith(b"QUIT"):
                    return

    with socketserver.TCPServer(("127.0.0.1", 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield server.server_address[1]
        finally:
            server.shutdown()
            thread.join(timeout=2)


class GardenResourcesTests(unittest.TestCase):
    def test_real_devices_and_garden_filter(self):
        with tempfile.TemporaryDirectory(prefix="garden-resources-") as directory:
            work = Path(directory)
            ports = set()
            while len(ports) < 5:
                ports.add(free_port())
            definitions = list(zip(["PUMP-A", "PUMP-B", "FERT-A", "LIGHT-A", "SENSOR-A"],
                                   ["pump", "pump", "fertilizer", "light", "sensor"], ports))
            config = work / "sim.conf"
            config.write_text(f"speed 1\nscan_port {free_port(socket.SOCK_DGRAM)}\n" + "".join(
                f"{kind} {device_id} password {port}\n" for device_id, kind, port in definitions))
            with (work / "sim.log").open("w") as log:
                sim = subprocess.Popen([str(PROJECT / "bin/garden_sim"), str(config)],
                                       cwd=work, stdout=log, stderr=log)
                try:
                    deadline = time.monotonic() + 5
                    while True:
                        try:
                            request(definitions[0][2], "CONNECT REPORT-APP password")
                            break
                        except OSError:
                            self.assertLess(time.monotonic(), deadline, "Simulator did not start")
                            time.sleep(0.05)
                    devices = []
                    for device_id, kind, port in definitions:
                        token = request(port, "CONNECT REPORT-APP password").split()[0]
                        if kind == "pump":
                            request(port, f"SET {token} hmin=0 hmax=100 times=none")
                            request(port, f"RUN {token} {'2' if device_id == 'PUMP-A' else '3'}")
                        elif kind == "fertilizer":
                            request(port, f"SET {token} nmin=0 pmin=0 kmin=0 conc=2")
                            request(port, f"RUN {token} 4")
                        elif kind == "light":
                            request(port, f"SET {token} times=none")
                        devices.append(("Test", device_id, kind.upper(), port, token))
                    output, _ = report(work, devices)
                    self.assertIn("Doc duoc thong tin: 5/5 thiet bi.", output)
                    self.assertIn("Nuoc tu cac bom tuoi: 5.0 lit (2/2 thiet bi)", output)
                    self.assertIn("Phan bon NPK: 8.0 g (1/1 thiet bi)", output)
                    self.assertIn("Dien den quang hop: 0.0 Wh (1/1 thiet bi)", output)
                    # The other garden's pump must not contribute to this report.
                    changed = [("Other" if d[1] == "PUMP-B" else d[0], *d[1:]) for d in devices]
                    output, _ = report(work, changed)
                    self.assertIn("Doc duoc thong tin: 4/4 thiet bi.", output)
                    self.assertIn("Nuoc tu cac bom tuoi: 2.0 lit (1/1 thiet bi)", output)
                finally:
                    sim.terminate()
                    sim.wait(timeout=5)

    def test_partial_report_and_token_expiry(self):
        with tempfile.TemporaryDirectory(prefix="garden-partial-") as directory:
            with fake_device("200 id=PUMP-A type=PUMP total_water=4.5") as pump:
                with fake_device("401 Token khong hop le") as expired:
                    # Hold an unused TCP port without listening to ensure connection refusal.
                    with socket.socket() as offline:
                        offline.bind(("127.0.0.1", 0))
                        devices = [
                            ("Test", "PUMP-A", "PUMP", pump, "valid"),
                            ("Test", "PUMP-B", "PUMP", offline.getsockname()[1], "offline"),
                            ("Test", "LIGHT-A", "LIGHT", expired, "expired"),
                            ("Test", "FERT-A", "FERTILIZER", pump, "-"),
                        ]
                        output, saved = report(directory, devices)
            self.assertIn("Doc duoc thong tin: 1/4 thiet bi.", output)
            self.assertIn("Nuoc tu cac bom tuoi: 4.5 lit (1/2 thiet bi) - CHUA DAY DU", output)
            self.assertIn("Phan bon NPK: chua co du lieu (0/1 thiet bi).", output)
            self.assertIn("Dien den quang hop: chua co du lieu (0/1 thiet bi).", output)
            self.assertIn("FERT-A: chua xac thuc", output)
            self.assertNotIn("expired", saved)

    def test_invalid_resource_and_wrong_identity(self):
        responses = [f"200 id=PUMP-A type=PUMP total_water={value}"
                     for value in ["nan", "inf", "-1", "1e999", "12abc"]]
        responses += ["200 id=PUMP-A type=PUMP", "200 id=OTHER type=PUMP total_water=9",
                      "200 id=PUMP-A type=LIGHT total_water=9"]
        with tempfile.TemporaryDirectory(prefix="garden-invalid-") as directory:
            for response in responses:
                with self.subTest(response=response), fake_device(response) as port:
                    output, _ = report(directory, [("Test", "PUMP-A", "PUMP", port, "token")])
                    self.assertIn("Nuoc tu cac bom tuoi: chua co du lieu (0/1 thiet bi).", output)

    def test_empty_garden(self):
        with tempfile.TemporaryDirectory(prefix="garden-empty-") as directory:
            output, _ = report(directory, [])
            self.assertIn("Vuon chua co thiet bi.", output)
            self.assertNotIn("Nuoc tu cac bom tuoi: 0.0", output)


if __name__ == "__main__":
    unittest.main()
