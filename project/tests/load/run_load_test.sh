#!/usr/bin/env bash
# Khoi dong 1 vuon mo phong rieng cho kiem thu tai, chay load_test, roi dung server.
# Tham so them se duoc chuyen cho load_test, vd: run_load_test.sh -c 500 -r 1000
set -u
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d)"

cat > "$WORK/load.conf" <<EOF
speed 10
scan_port 29999
sensor      LOAD-SEN    loadpw  27001
pump        LOAD-PUMP   loadpw  27002
fertilizer  LOAD-FERT   loadpw  27003
light       LOAD-LIGHT  loadpw  27004
EOF

ulimit -n 8192 2>/dev/null
(cd "$WORK" && exec "$ROOT/bin/garden_sim" load.conf > sim.out 2>&1) &
SIM=$!
sleep 0.5

"$ROOT/bin/load_test" -p 27001,27002,27003,27004 -s 29999 -w loadpw "$@"
rc=$?

# Server van con song va tra loi duoc sau toan bo kich ban?
if kill -0 "$SIM" 2>/dev/null; then
    echo "Server sau kiem thu: van hoat dong, bo nho $(grep VmRSS /proc/$SIM/status | awk '{print $2, $3}')," \
         "$(ls /proc/$SIM/fd | wc -l) fd dang mo"
else
    echo "Server sau kiem thu: DA DUNG (crash)"
    rc=1
fi
kill "$SIM" 2>/dev/null
wait "$SIM" 2>/dev/null
rm -rf "$WORK"
exit $rc
