#!/usr/bin/env bash
# ab.sh <tag> <seconds> "<game args>" [setting=value ...]
# Boots TMW, waits, reports game CPU time / RSS / crash, saves session log + a headset screenshot.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; secs="$2"; args="$3"; shift 3
E='/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe'
SAVED='files/amphora/prefixes/10b7b3cacdbb/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved'
Q() { adb -s "$S" "$@"; }
mkdir -p "$ROOT/captures/$tag"
Q shell "run-as app.amphora rm -rf $SAVED/Crashes" 2>/dev/null
bash "$ROOT/scripts/q.sh" start "$E" "$args" "$@" || exit 1
t0=$(date +%s); pid=""
while [ $(( $(date +%s) - t0 )) -lt "$secs" ]; do
  pid=$(Q shell "ps -A -o PID,ARGS | grep -i 'shipping.exe' | grep -v -e grep -e explorer" | awk '{print $1}' | head -1)
  [ -z "$pid" ] && [ $(( $(date +%s) - t0 )) -gt 20 ] && break
  sleep 2
done
if [ -n "$pid" ]; then
  st=$(Q shell "cat /proc/$pid/stat" | awk '{print $14+$15}')
  rss=$(Q shell "ps -o RSS= -p $pid" | tr -d ' \r')
  echo "[$tag] alive after ${secs}s: cpu_ticks=$st rss_kb=$rss"
else
  echo "[$tag] game process gone after $(( $(date +%s) - t0 ))s"
fi
Q shell "run-as app.amphora sh -c 'cat $SAVED/Crashes/*/CrashContext.runtime-xml 2>/dev/null'" > "$ROOT/captures/$tag/crash.xml"
[ -s "$ROOT/captures/$tag/crash.xml" ] && grep -o -E '<ErrorMessage>[^<]{0,400}' "$ROOT/captures/$tag/crash.xml" | head -3
bash "$ROOT/scripts/q.sh" pull "$ROOT/captures/$tag/session.log"
n=$(Q shell 'ls /sdcard/Oculus/Screenshots | wc -l'); Q shell am startservice -n com.oculus.metacam/.capture.CaptureService -a TAKE_SCREENSHOT >/dev/null
i=0; until [ "$(Q shell 'ls /sdcard/Oculus/Screenshots | wc -l')" -gt "$n" ] || [ $i -gt 10 ]; do sleep 1; i=$((i+1)); done
f=$(Q shell 'ls -t /sdcard/Oculus/Screenshots | head -1' | tr -d '\r'); Q pull "/sdcard/Oculus/Screenshots/$f" "$WIN_ROOT/captures/$tag/shot.jpg" >/dev/null
grep -v -E '^info:|Unknown interface query|^warn:  [0-9a-f]{8}-|amphora: env|audio focus' "$ROOT/captures/$tag/session.log" | tail -8
