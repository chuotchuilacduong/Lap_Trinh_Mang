#!/usr/bin/env python3
"""Tong hop do phu dong lenh tu gcov cho ma nguon cua project.

Mot file nguon co the duoc bien dich vao nhieu object (vd garden_sim.c nam trong
garden_sim.o va trong test_sim.o), nen ket qua duoc gop theo tung dong:
dong duoc tinh la da chay neu bat ky object nao da chay no.

Cach dung: coverage_report.py <thu_muc_build> [--min 90]
"""
import argparse
import glob
import json
import os
import subprocess
import sys

SOURCES = [
    "common/atomic_file.c",
    "common/net.c",
    "device/device.c",
    "device/device_settings.c",
    "device/sim_session.c",
    "device/garden_sim.c",
    "controller/garden_store.c",
    "controller/device_client.c",
    "controller/controller.c",
    "controller/device_menu.c",
    "controller/garden_menu.c",
]


def collect(build_dir):
    lines = {}  # (file, so dong) -> da chay hay chua
    for gcda in sorted(glob.glob(os.path.join(build_dir, "*.gcda"))):
        out = subprocess.run(["gcov", "--json-format", "--stdout", gcda],
                             capture_output=True, text=True, check=True).stdout
        for doc in out.splitlines():
            if not doc.strip():
                continue
            for f in json.loads(doc)["files"]:
                path = os.path.normpath(f["file"])
                src = next((s for s in SOURCES if path.endswith(s)), None)
                if src is None:
                    continue
                for ln in f["lines"]:
                    key = (src, ln["line_number"])
                    lines[key] = lines.get(key, False) or ln["count"] > 0
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build_dir")
    ap.add_argument("--min", type=float, default=0)
    ap.add_argument("--show-missing", action="store_true", help="in ra cac dong chua duoc chay")
    args = ap.parse_args()

    lines = collect(args.build_dir)
    total_hit = total = 0
    print(f"{'File':<28}{'Dong':>8}{'Da chay':>10}{'Do phu':>10}")
    print("-" * 56)
    for src in SOURCES:
        keys = sorted(k for k in lines if k[0] == src)
        hit = sum(1 for k in keys if lines[k])
        total += len(keys)
        total_hit += hit
        pct = 100.0 * hit / len(keys) if keys else 0.0
        print(f"{src:<28}{len(keys):>8}{hit:>10}{pct:>9.1f}%")
        if args.show_missing:
            missing = [str(k[1]) for k in keys if not lines[k]]
            if missing:
                print("    chua chay: " + ", ".join(missing))
    print("-" * 56)
    pct = 100.0 * total_hit / total if total else 0.0
    print(f"{'TONG':<28}{total:>8}{total_hit:>10}{pct:>9.1f}%")

    if pct < args.min:
        print(f"==> Do phu {pct:.1f}% THAP HON nguong {args.min:.0f}%")
        return 1
    if args.min:
        print(f"==> Do phu {pct:.1f}% dat nguong {args.min:.0f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
