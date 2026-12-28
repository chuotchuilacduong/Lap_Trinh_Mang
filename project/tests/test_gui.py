"""Run GTK against a disposable local garden, without touching the user's store."""
from contextlib import ExitStack
from pathlib import Path
import os
import socket
import subprocess
import tempfile

BIN = Path(__file__).resolve().parents[1] / "bin"


def main():
    with tempfile.TemporaryDirectory(prefix="garden-gui-") as work:
        with ExitStack() as stack:
            def port(kind):
                sock = stack.enter_context(socket.socket(socket.AF_INET, kind))
                sock.bind(("127.0.0.1", 0))
                return sock.getsockname()[1]

            udp = port(socket.SOCK_DGRAM)
            config = f"speed 1\nscan_port {udp}\n"
            for kind in ("sensor", "pump", "fertilizer", "light"):
                config += f"{kind} TEST-{kind} demo123 {port(socket.SOCK_STREAM)}\n"
            Path(work, "test.conf").write_text(config)
        with subprocess.Popen([BIN / "garden_sim", "test.conf"], cwd=work) as server:
            try:
                subprocess.run([BIN / "test_gui", str(udp)], cwd=work, check=True,
                               env=dict(os.environ, G_DEBUG="fatal-warnings"), timeout=45)
            finally:
                server.terminate()


if __name__ == "__main__":
    main()
