#!/usr/bin/env bash
# run_quest.sh [cases] [bench_ms]: runs vf_test_ec.exe on the Quest through the debug Amphora app (new library
# entry, own prefix), the original kernel executing under FEX from the game exe on the headset. Log ->
# native/vectorfield/vf_test_quest.log. Removes the library entry afterwards.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."; WH="$(cd "$HERE" && pwd -W)"
Q() { adb -s "$S" "$@"; }
DEV=/sdcard/Download/amphora-test/vf
GAME='D:\Games\The Midnight Walk\TheMidnightWalk\Binaries\Win64\TheMidnightWalk-Win64-Shipping.exe'
Q shell "mkdir -p $DEV; rm -f $DEV/vf_test_quest.log"
Q push "$WH/vf_test_ec.exe" "$DEV/vf_test_ec.exe" >/dev/null
bash "$ROOT/scripts/q.sh" start "$DEV/vf_test_ec.exe" "\"$GAME\" D:\\Download\\amphora-test\\vf\\vf_test_quest.log ${1:-20000} ${2:-1500}" || { echo "start failed"; exit 1; }
for i in $(seq 1 100); do
  sleep 3
  Q shell "grep -q '^bench native' $DEV/vf_test_quest.log 2>/dev/null" && break
done
Q pull "$DEV/vf_test_quest.log" "$WH/vf_test_quest.log" >/dev/null 2>&1
cat "$HERE/vf_test_quest.log" 2>/dev/null || { echo "no log"; bash "$ROOT/scripts/q.sh" log 30; }
bash "$ROOT/scripts/q.sh" end >/dev/null
Q shell am start -n app.amphora/.debug.RunActivity --es remove "$DEV/vf_test_ec.exe" >/dev/null
bash "$ROOT/scripts/q.sh" cleanup >/dev/null
