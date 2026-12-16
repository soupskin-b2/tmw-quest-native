#!/usr/bin/env bash
# headless_quest.sh <tag> [cpu levels="4 6"] [secs=15] [extra wine.env lines...]
# Runs the game on the Quest with -nullrhi (no rendering at all; game thread, audio, workers only), flat,
# t.MaxFPS=72 so a game thread that keeps up idles between frames. Samples per-thread CPU for each
# debug.oculus.cpuLevel in turn (switched live). Game thread % x 13.9 ms ~= its cost per 72 Hz frame
# while it keeps up (~100% = it can't).
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; levels="${2:-4 6}"; secs="${3:-15}"; shift 3 2>/dev/null || shift $#
E='/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe'
CFG='files/amphora/prefixes/10b7b3cacdbb/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows'
O="$ROOT/captures/bench/$tag"; mkdir -p "$O"
Q() { adb -s "$S" "$@"; }
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
cp "$ROOT/captures/bench/Engine.base.ini" "$O/Engine.ini"
printf '\n[SystemSettings]\nt.MaxFPS=72\n' >> "$O/Engine.ini"
Q push "$WIN_ROOT/captures/bench/$tag/Engine.ini" /data/local/tmp/Engine.ini >/dev/null; Q shell chmod 644 /data/local/tmp/Engine.ini
Q shell "run-as app.amphora sh -c 'cp /data/local/tmp/Engine.ini $CFG/Engine.ini; rm -f $CFG/Scalability.ini'"
XENV="XR_RUNTIME_JSON=Z:\\nonexistent.json"
for kv in "$@"; do XENV="$XENV
$kv"; done
bash "$ROOT/scripts/q.sh" start "$E" "TheMidnightWalk -dx11 -nullrhi -windowed -ResX=1280 -ResY=720 -nosplash" \
  'wine.sync=wineserver' "wine.env=$XENV" >/dev/null || { echo "start failed"; exit 1; }
sleep 70
for l in $levels; do
  Q shell "setprop debug.oculus.cpuLevel $l"; sleep 4
  f=$(Q shell cat /sys/devices/system/cpu/cpu2/cpufreq/scaling_cur_freq | tr -d '\r')
  echo "== cpuLevel $l (big cores $((f/1000)) MHz)"
  bash "$ROOT/.oak/tmp/temp3/threads.sh" "$secs" | head -9
done | tee "$O/threads.txt"
Q shell "setprop debug.oculus.cpuLevel 4"
bash "$ROOT/scripts/q.sh" pull "$O/session.log"
bash "$ROOT/scripts/q.sh" end >/dev/null
