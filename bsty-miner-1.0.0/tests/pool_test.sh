#!/bin/sh
# End-to-end test: run bsty-miner against tests/mock_pool.py, which rebuilds
# every submitted header the way NOMP-style pools do and checks it with the
# GlobalBoost-Y wallet's own hash code.
#
#  1. normal run: every share must be accepted, the pool forces one
#     reconnect, sends pings, show_message, get_version, diff changes and
#     clean/non-clean jobs
#  2. negative control: the miner is started with a wrong --diff-factor
#     (-f 4 makes targets 4x too easy) and the pool must reject the weak shares
set -e
PORT=${1:-39333}
MINER=./bsty-miner
OUT=build/pooltest
mkdir -p $OUT

echo "== 1. normal mining against mock pool (about 80 s)"
python3 tests/mock_pool.py --port $PORT --diff 0.05 --job-interval 6 \
    --duration 80 --reconnect-after 6 --summary $OUT/run1.json > $OUT/pool1.log 2>&1 &
POOL=$!
sleep 1
timeout -s INT 75 $MINER -a yescrypt -o stratum+tcp://127.0.0.1:$PORT \
    -u SbstyTestAddress.rig1 -p x -t 2 -R 2 --print-interval 20 \
    --no-console --no-color > $OUT/miner1.log 2>&1 || true
wait $POOL || true
cat $OUT/run1.json; echo
grep -E "accepted|rejected|Pool message|reconnect|Connect|BLOCK|stale" $OUT/miner1.log | tail -12

python3 - "$OUT/run1.json" <<'EOF'
import json, sys
s = json.load(open(sys.argv[1]))
ok = True
def check(cond, msg):
    global ok
    print(("PASS " if cond else "FAIL ") + msg)
    ok &= cond
check(s["accepted"] >= 10, "at least 10 shares accepted (%d)" % s["accepted"])
bad = {k: v for k, v in s["reasons"].items() if k != "Stale share"}
check(not bad, "no invalid shares (rejections: %s)" % (s["reasons"] or "none"))
check(s["connections"] >= 2, "miner reconnected after the pool dropped it (%d connections)" % s["connections"])
check(s["pongs"] >= 1, "answered mining.ping (%d)" % s["pongs"])
check(s["get_version"] >= 1, "answered client.get_version")
sys.exit(0 if ok else 1)
EOF

echo
echo "== 2. negative control: wrong --diff-factor must produce rejected shares"
python3 tests/mock_pool.py --port $PORT --diff 0.05 --job-interval 30 \
    --duration 35 --summary $OUT/run2.json > $OUT/pool2.log 2>&1 &
POOL=$!
sleep 1
timeout -s INT 30 $MINER -o stratum+tcp://127.0.0.1:$PORT -u x -p x -t 2 \
    -f 4 --no-console --no-color > $OUT/miner2.log 2>&1 || true
wait $POOL || true
python3 - "$OUT/run2.json" <<'EOF'
import json, sys
s = json.load(open(sys.argv[1]))
low = s["reasons"].get("Low difficulty share", 0)
print("accepted %d, rejected as low difficulty %d" % (s["accepted"], low))
ok = low >= 3 and s["accepted"] >= 1
print(("PASS " if ok else "FAIL ") + "pool validation really rejects weak shares")
sys.exit(0 if ok else 1)
EOF
echo
echo "POOL TEST PASSED"
