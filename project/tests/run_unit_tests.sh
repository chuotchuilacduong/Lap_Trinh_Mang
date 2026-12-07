#!/usr/bin/env bash
# Chay tung bo unit test trong 1 thu muc tam rieng (tranh dung du lieu cua nhau).
# Cach dung: run_unit_tests.sh <thu_muc_build> <test1> <test2> ...
set -u
COV="$(cd "$1" && pwd)"
shift

# Xoa so lieu do phu cu de moi lan chay deu tinh lai tu dau
rm -f "$COV"/*.gcda

failed=0
for t in "$@"; do
    work="$(mktemp -d)"
    if ! (cd "$work" && "$COV/$t" "$COV/garden_sim"); then
        failed=$((failed + 1))
    fi
    rm -rf "$work"
done

if [ "$failed" -ne 0 ]; then
    echo "==> $failed bo test that bai"
    exit 1
fi
echo "==> Tat ca bo unit test deu dat"
