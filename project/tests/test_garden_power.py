"""Integration coverage for garden-wide power controls; uses only temporary data."""
from contextlib import contextmanager
from pathlib import Path
import socket
import socketserver
import subprocess
import tempfile
import threading
import time
import unittest

from test_garden_resources import PROJECT, free_port, request


def control(directory, devices, action="2", confirm="y"):
    data = Path(directory) / "data"
    data.mkdir(exist_ok=True)
    (data / "app_id").write_text("POWER-APP\n")
    (data / "gardens.txt").write_text("G|Test|Local\nG|Other|Other\n" + "".join(
        f"D|{garden}|{device_id}|{kind}|127.0.0.1|{port}|{token}\n"
        for garden, device_id, kind, port, token in devices))
    result = subprocess.run([str(PROJECT / "bin/controller"), "-d", str(data)],
                            input=f"1\n9\n1\n{action}\n{confirm}\n0\n0\n", text=True,
                            capture_output=True, timeout=15, check=True)
    return result.stdout, (data / "gardens.txt").read_text()


@contextmanager
def device_response(info, power="200 OK"):
    commands = []

    class Handler(socketserver.StreamRequestHandler):
        def handle(self):
            for raw in self.rfile:
                command = raw.decode().strip()
                commands.append(command)
                if command == "QUIT":
                    return
                response = info if command.startswith("INFO ") else power
                self.wfile.write((response + "\r\n").encode())
                self.wfile.flush()

    with socketserver.TCPServer(("127.0.0.1", 0), Handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield server.server_address[1], commands
        finally:
            server.shutdown()
            thread.join(timeout=2)


class GardenPowerTests(unittest.TestCase):
    def test_real_devices_and_other_garden(self):
        with tempfile.TemporaryDirectory(prefix="garden-power-") as directory:
            work = Path(directory)
            ports = set()
            while len(ports) < 5:
                ports.add(free_port())
            definitions = list(zip(["PUMP-A", "FERT-A", "LIGHT-A", "SENSOR-A", "PUMP-B"],
                                   ["pump", "fertilizer", "light", "sensor", "pump"], ports))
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
                            request(definitions[0][2], "CONNECT POWER-APP password")
                            break
                        except OSError:
                            self.assertLess(time.monotonic(), deadline, "Simulator did not start")
                            time.sleep(0.05)
                    devices = []
                    for device_id, kind, port in definitions:
                        token = request(port, "CONNECT POWER-APP password").split()[0]
                        devices.append(("Other" if device_id == "PUMP-B" else "Test",
                                        device_id, kind.upper(), port, token))
                    initial = {d[1]: dict(pair.split("=", 1) for pair in
                                         request(d[3], f"INFO {d[4]}").split()) for d in devices}
                    for action, expected in [("2", "OFF"), ("1", "ON")]:
                        output, _ = control(work, devices, action)
                        self.assertIn("4 thanh cong, 0 that bai, 0 bo qua / 4 thiet bi", output)
                        for garden, device_id, kind, port, token in devices:
                            info = dict(pair.split("=", 1) for pair in request(port, f"INFO {token}").split())
                            self.assertEqual(info["power"], "ON" if garden == "Other" else expected)
                            keys = {"PUMP": ["hmin", "hmax", "vol", "times"],
                                    "FERTILIZER": ["nmin", "pmin", "kmin", "conc", "vol"],
                                    "LIGHT": ["watt", "times"], "SENSOR": ["interval"]}[kind]
                            for key in keys:
                                self.assertEqual(info[key], initial[device_id][key])
                finally:
                    sim.terminate()
                    sim.wait(timeout=5)

    def test_cancel_sends_nothing(self):
        with tempfile.TemporaryDirectory(prefix="garden-power-cancel-") as directory:
            with device_response("200 id=PUMP-A type=PUMP") as (port, commands):
                devices = [("Test", "PUMP-A", "PUMP", port, "token")]
                output, _ = control(directory, devices, confirm="n")
                self.assertIn("Da huy bat/tat vuon", output)
                control(directory, devices, action="0")
                control(directory, devices, action="3")
            self.assertEqual(commands, [])

    def test_failure_does_not_stop_other_devices(self):
        with tempfile.TemporaryDirectory(prefix="garden-power-partial-") as directory:
            with device_response("200 id=PUMP-A type=PUMP") as (good, commands):
                with device_response("200 id=LIGHT-A type=LIGHT", "401 Token het han") as (expired, _):
                    with socket.socket() as offline:
                        offline.bind(("127.0.0.1", 0))
                        devices = [
                            ("Test", "SENSOR-A", "SENSOR", offline.getsockname()[1], "token"),
                            ("Test", "LIGHT-A", "LIGHT", expired, "expired-token"),
                            ("Test", "FERT-A", "FERTILIZER", good, "-"),
                            ("Test", "PUMP-A", "PUMP", good, "valid"),
                        ]
                        output, saved = control(directory, devices)
                self.assertIn("1 thanh cong, 2 that bai, 1 bo qua / 4 thiet bi", output)
                self.assertIn("POWER valid OFF", commands)
                self.assertNotIn("expired-token", saved)

    def test_identity_mismatch_never_sends_power(self):
        for info in ["200 id=OTHER type=PUMP", "200 id=PUMP-A type=LIGHT", "401 Invalid token"]:
            with self.subTest(info=info), tempfile.TemporaryDirectory(prefix="garden-power-id-") as directory:
                with device_response(info) as (port, commands):
                    output, _ = control(directory, [("Test", "PUMP-A", "PUMP", port, "token")])
                self.assertIn("0 thanh cong, 1 that bai, 0 bo qua / 1 thiet bi", output)
                self.assertFalse(any(command.startswith("POWER ") for command in commands))

    def test_empty_garden(self):
        with tempfile.TemporaryDirectory(prefix="garden-power-empty-") as directory:
            output, _ = control(directory, [])
            self.assertIn("Vuon chua co thiet bi.", output)
            self.assertNotIn("Xac nhan thuc hien?", output)


if __name__ == "__main__":
    unittest.main()
