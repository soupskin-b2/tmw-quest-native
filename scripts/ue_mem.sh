#!/usr/bin/env bash
# ue_mem.sh <tag> [secs=120]  -- UE hybrid ALONE on the Quest (flat, nullrhi_render, TCP listener, no Godot app).
# Samples system + amphora memory every 10 s and logs lmkd / ActivityManager kills. (session 07, [quick])
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
tag="$1"; secs="${2:-120}"
O="$ROOT/captures/quest/$tag"; mkdir -p "$O"; WO="$(cd "$O" && pwd -W)"
Q() { adb -s "$S" "$@"; }
adb connect "$S" >/dev/null 2>&1 || true
Q shell "am force-stop com.local.themidnightwalk"
Q logcat -c
timeout $((secs+90)) adb -s "$S" logcat -b all -v time -s lmkd:V ActivityManager:I > "$WO/logcat.txt" 2>&1 &
( bash "$ROOT/scripts/quest_hybrid.sh" "${tag}_ue" tick:0 "$secs" TMW_TCP_PORT=47100 TMW_SNAP_MS=100 > "$O/ue_run.txt" 2>&1 ) &
UEPID=$!
t0=$(date +%s)
while kill -0 $UEPID 2>/dev/null; do
  echo "=== t=$(( $(date +%s) - t0 ))s" >> "$O/samples.txt"
  Q shell "dumpsys meminfo 2>/dev/null | grep -E 'Total RAM|Free RAM|Used RAM|app.amphora|Shipping|wine'" >> "$O/samples.txt" 2>&1
  Q shell "cat /proc/pressure/memory 2>/dev/null" >> "$O/samples.txt" 2>&1
  sleep 10
done
echo "== $tag done"; grep -a -E 'hook|patched|snapshot|tick' "$O/../${tag}_ue/export.log" 2>/dev/null | tail -5 | cut -c1-200
grep -a -c lmkd "$O/logcat.txt"
