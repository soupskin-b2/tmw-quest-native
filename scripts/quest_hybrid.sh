#!/usr/bin/env bash
# quest_hybrid.sh <tag> <tick|every N> [secs-to-wait=150] [extra "wine.env=..." lines...]
# Runs the patched game on the Quest 3 through Amphora with tmw_launch.exe + tmw_export.dll (nullrhi_render), waits for
# the .tmwsnap snapshot on /sdcard, pulls log + snapshot into captures/quest/<tag>/, and ends the headset session.
#   quest_hybrid.sh q1 tick:900        -> TMW_SNAP_FRAME=900
#   quest_hybrid.sh q1 every:45        -> TMW_SNAP_EVERY=45 (deltas, shm-only unless TMW_SNAP_PATH is set)
#   quest_hybrid.sh q1 snap:40         -> TMW_SNAP_DELAY_S=40
# Extra env for the exporter goes through wine.env (e.g. "TMW_FEEDBACK_FILE=D:\\Download\\...\\fb.bin").
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; mode="${2:-tick:900}"; wait_s="${3:-150}"; shift 3 2>/dev/null || shift $#
DEV_DIR=/sdcard/Download/amphora-test/tmw
WEXE='D:\Games\The Midnight Walk\TheMidnightWalk\Binaries\Win64\TheMidnightWalk-Win64-Shipping.exe'
WDLL='D:\Download\amphora-test\tmw\tmw_export.dll'
WLOG='D:\Download\amphora-test\tmw\export.log'
WSNAP="${SNAP_WINPATH:-D:\Download\amphora-test\tmw\snap.tmwsnap}"
O="$ROOT/captures/quest/$tag"; mkdir -p "$O"
Q() { adb -s "$S" "$@"; }
adb connect "$S" >/dev/null 2>&1 || true
Q shell "mkdir -p $DEV_DIR" >/dev/null
Q push "$WIN_ROOT/out/hybrid/tmw_launch.exe" "$WIN_ROOT/out/hybrid/tmw_export.dll" "$DEV_DIR/" >/dev/null || { echo "push failed"; exit 1; }
Q shell "rm -f $DEV_DIR/export.log $DEV_DIR/snap.tmwsnap $DEV_DIR/snap_*.tmwsnap $DEV_DIR/xr/tmwxr.log" >/dev/null
WXR='D:\Download\amphora-test\tmw\xr'
BENCH="$(dirname "$DEV_DIR")/tmwxr"; AMPH_DIR="$(dirname "$DEV_DIR")"
if [ "${VR:-0}" = "1" ]; then
  # VR on Quest: the game is started directly (no launcher); the OpenXR loader takes tmwxr from the bench dir
  # (%DEV_DIR%/../tmwxr), tmwxr.dll pulls tmw_export.dll in from ..\tmw_export.dll (AMPH_DIR) and the exporter reads
  # tmw_export.cfg next to itself (env vars XR_*/TMW_* are unreliable along the Amphora/wine chain on the device).
  Q push "$WIN_ROOT/out/xr/tmwxr.dll" "$WIN_ROOT/out/xr/tmwxr.json" "$BENCH/" >/dev/null || { echo "tmwxr push failed"; exit 1; }
  Q push "$WIN_ROOT/out/hybrid/tmw_export.dll" "$AMPH_DIR/" >/dev/null || { echo "exporter push failed"; exit 1; }
  CFG="TMW_EXPORT_LOG=$WLOG
TMW_SNAP_PATH=$WSNAP
TMW_TCP_PORT=${TMW_TCP_PORT:-47100}
TMW_SNAP_MS=${TMW_SNAP_MS:-100}"
  for kv in "$@"; do case "$kv" in TMW_*) CFG="$CFG
$kv";; esac; done
  printf '%s\n' "$CFG" > "$O/tmw_export.cfg"
  Q push "$(cd "$O" && pwd -W)/tmw_export.cfg" "$AMPH_DIR/tmw_export.cfg" >/dev/null || { echo "cfg push failed"; exit 1; }
fi
xenv() { printf '%s' "$1"; }
if [ "${VR:-0}" = "1" ]; then
  XENV="$(xenv "XR_RUNTIME_JSON=$WXR\\tmwxr.json")
$(xenv "TMWXR_LOG=$WXR\\tmwxr.log")
$(xenv "TMWXR_STATS_EVERY=72")
$(xenv "TMWXR_RES=${TMWXR_RES:-320x336}")
$(xenv "TMWXR_UNTHROTTLED=1")"
else
  XENV="$(xenv 'XR_RUNTIME_JSON=Z:\nonexistent.json')"
fi
XENV="$XENV
$(xenv "TMW_EXPORT_LOG=$WLOG")
$(xenv "TMW_SNAP_PATH=$WSNAP")
$(xenv "TMW_SNAP_EVERY=0")"
case "$mode" in
  tick:*)  XENV="$XENV
$(xenv "TMW_SNAP_FRAME=${mode#tick:}")" ;;
  every:*) XENV="$XENV
$(xenv "TMW_SNAP_EVERY=${mode#every:}")" ;;
  snap:*)  XENV="$XENV
$(xenv "TMW_SNAP_DELAY_S=${mode#snap:}")" ;;
esac
for kv in "$@"; do XENV="$XENV
$(xenv "$kv")"; done
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
if [ "${VR:-0}" = "1" ]; then
  bash "$ROOT/scripts/q.sh" start '/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe' "TheMidnightWalk -dx11 -vr XRSystem -windowed -ResX=1280 -ResY=720 -nosplash" 'wine.sync=wineserver' "wine.env=$XENV" > "$O/start.txt" 2>&1 || { echo "start failed"; cat "$O/start.txt"; exit 1; }
else
  ARGS="${LAUNCH_FLAGS:-} --inject \"$WDLL\" \"$WEXE\" TheMidnightWalk -dx11 -nullrhi -nohmd -windowed -ResX=1280 -ResY=720 -nosplash"
  bash "$ROOT/scripts/q.sh" start "$DEV_DIR/tmw_launch.exe" "$ARGS" 'wine.sync=wineserver' "wine.env=$XENV" > "$O/start.txt" 2>&1 || { echo "start failed"; cat "$O/start.txt"; exit 1; }
fi
t0=$(date +%s)
while :; do
  sleep 5
  el=$(( $(date +%s) - t0 ))
  Q shell "cat $DEV_DIR/export.log 2>/dev/null" > "$O/export.log" 2>/dev/null || true
  if grep -aq "snapshot written" "$O/export.log" 2>/dev/null && [ "$el" -ge "${LINGER_S:-0}" ]; then break; fi
  if [ "${MENU_ENTER:-0}" = "1" ] && [ -z "${_enter_done:-}" ] && grep -aq "patched mode: world" "$O/export.log" 2>/dev/null; then
    _enter_done=1
    sleep "${MENU_WAIT:-14}"
    adb -s "$S" shell input keyevent 66 >/dev/null 2>&1; sleep 2; adb -s "$S" shell input keyevent 66 >/dev/null 2>&1
    echo "menu enter sent at t=${el}s" >> "$O/menu.txt"
  fi
  if [ $((el % 20)) -lt 5 ]; then echo "t=${el}s $(bash "$ROOT/scripts/q.sh" running 2>/dev/null | tr '\n' ' ' | cut -c1-120)" >> "$O/running.txt"; fi
  if [ "$el" -ge "$wait_s" ]; then break; fi
done
Q shell "ls -la $DEV_DIR/" > "$O/ls.txt" 2>&1 || true
Q pull "$DEV_DIR/export.log" "$O/export.log" >/dev/null 2>&1 || true
Q pull "$DEV_DIR/snap.tmwsnap" "$O/snap.tmwsnap" >/dev/null 2>&1 || true
Q pull "$DEV_DIR/xr/tmwxr.log" "$O/tmwxr.log" >/dev/null 2>&1 || true
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1; bash "$ROOT/scripts/q.sh" cleanup >/dev/null 2>&1
echo "== waited ${el}s; log lines: $(wc -l < "$O/export.log" 2>/dev/null || echo 0); snap: $(ls -la "$O/snap.tmwsnap" 2>/dev/null | awk '{print $5}')"
grep -aE "hook|patched|snapshot written|snapshot |error|failed|time" "$O/export.log" 2>/dev/null | tail -14 | cut -c1-220
