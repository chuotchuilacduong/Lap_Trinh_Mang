"""Exercise persisted state across simulator process restarts."""
from contextlib import contextmanager
from pathlib import Path
import socket
import stat
import subprocess
import tempfile
import time
import unittest

from test_garden_resources import PROJECT, free_port, request


@contextmanager
def simulator(directory, config, port):
    process = subprocess.Popen([str(PROJECT / "bin/garden_sim"), str(config)],
                               cwd=directory, stdout=subprocess.DEVNULL)
    try:
        deadline = time.monotonic() + 5
        while True:
            try:
                with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                    break
            except OSError:
                if process.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("Simulator did not start")
                time.sleep(0.02)
        yield process
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
                raise
            if process.returncode != 0:
                raise RuntimeError(f"Simulator exited with code {process.returncode}")


def status(port, command):
    with socket.create_connection(("127.0.0.1", port), timeout=2) as sock:
        sock.sendall((command + "\r\n").encode())
        with sock.makefile("r") as response:
            return response.readline().split()[0]


class SessionRestartTests(unittest.TestCase):
    def test_restart_restores_tokens_settings_and_simulated_resources(self):
        with tempfile.TemporaryDirectory(prefix="garden-session-") as tmp:
            work = Path(tmp)
            config = work / "garden.conf"
            port = free_port()
            config.write_text(f"speed 2\nscan_port {free_port(socket.SOCK_DGRAM)}\npump PUMP-A old {port}\n")
            checkpoint = work / "state/PUMP-A.session"
            state = work / "state/PUMP-A.state"

            with simulator(work, config, port):
                token = request(port, "CONNECT FIRST old").split()[0]
                revoked = request(port, "CONNECT SECOND old").split()[0]
                request(port, f"SET {token} hmin=0 hmax=100 times=none")
                request(port, f"RUN {token} 4")
                request(port, f"POWER {token} OFF")
                self.assertTrue(checkpoint.exists())
                for path in (checkpoint, state):
                    self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o600)
                changed_ns = checkpoint.stat().st_mtime_ns
                deadline = time.monotonic() + 8
                while checkpoint.stat().st_mtime_ns == changed_ns:
                    self.assertLess(time.monotonic(), deadline, "Periodic session save did not run")
                    time.sleep(0.05)
                before = dict(pair.split("=", 1) for pair in request(port, f"INFO {token}").split())
                self.assertGreater(int(checkpoint.read_text().split()[3]), 0)

            with simulator(work, config, port) as process:
                after = dict(pair.split("=", 1) for pair in request(port, f"INFO {token}").split())
                for key in ("id", "type", "power", "total_water", "hmin", "hmax", "times"):
                    self.assertEqual(after[key], before[key])
                self.assertAlmostEqual(float(after["humidity"]), float(before["humidity"]), delta=0.2)
                request(port, f"CHPASS {token} old new")
                process.kill()
                process.wait(timeout=5)

            with simulator(work, config, port):
                self.assertEqual(status(port, f"INFO {revoked}"), "401")
                self.assertEqual(status(port, "CONNECT THIRD old"), "403")
                self.assertIn("total_water=4.0", request(port, f"INFO {token}"))
                request(port, "CONNECT THIRD new")


if __name__ == "__main__":
    unittest.main()
