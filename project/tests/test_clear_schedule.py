"""Integration test: python3 tests/test_clear_schedule.py after make all."""
from pathlib import Path
import socket
import subprocess
import tempfile
import time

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


def info(port, token):
    return dict(pair.split("=", 1) for pair in request(port, f"INFO {token}").split())


with tempfile.TemporaryDirectory(prefix="clear-schedule-test-") as directory:
    work = Path(directory)
    ports = set()
    while len(ports) < 3:
        ports.add(free_port())
    pump, light, sensor = ports
    config = work / "test.conf"
    config.write_text(f"speed 1\nscan_port {free_port(socket.SOCK_DGRAM)}\n"
                      f"pump PUMP-TEST password {pump}\n"
                      f"light LIGHT-TEST password {light}\n"
                      f"sensor SENSOR-TEST password {sensor}\n")
    with (work / "sim.log").open("w") as log:
        simulator = subprocess.Popen([str(PROJECT / "bin/garden_sim"), str(config)],
                                     cwd=work, stdout=log, stderr=log)
        try:
            deadline = time.monotonic() + 5
            while True:
                try:
                    request(pump, "CONNECT TEST password")
                    break
                except OSError:
                    assert time.monotonic() < deadline, "Simulator did not start"
                    time.sleep(0.05)
            for port, device_type in [(pump, "PUMP"), (light, "LIGHT"), (sensor, "SENSOR")]:
                token, device_id, _ = request(port, "CONNECT TEST password").split()
                data = work / device_type
                data.mkdir()
                (data / "app_id").write_text("TEST\n")
                (data / "gardens.txt").write_text(
                    f"G|Test|Local\nD|Test|{device_id}|{device_type}|127.0.0.1|{port}|{token}\n")

                def controller(confirm):
                    return subprocess.run([str(PROJECT / "bin/controller"), "-d", str(data)],
                                          input=f"6\n1\n3\n{confirm}\n\n0\n", text=True,
                                          capture_output=True, timeout=5, check=True).stdout

                before = info(port, token)
                if device_type == "SENSOR":
                    assert "Chi bom tuoi va den" in controller("")
                    assert info(port, token)["interval"] == before["interval"]
                    continue
                assert before["times"] != "none"
                assert "Da huy xoa lich" in controller("n")
                assert info(port, token)["times"] == before["times"]
                assert "Thanh cong:" in controller("y")
                after = info(port, token)
                assert after["times"] == "none", after
                keys = ["hmin", "hmax", "vol"] if device_type == "PUMP" else ["watt"]
                for key in keys + ["power", "id"]:
                    assert after[key] == before[key], key
            print("PASS: clear pump/light schedules, cancel, preserve settings, reject sensor")
        finally:
            simulator.terminate()
            simulator.wait(timeout=5)
