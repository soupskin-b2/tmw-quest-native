#!/usr/bin/env bash
# h1_coexist.sh <tag> <sp> <ue:0|1> [secs=150]   -- H1 coexistence gate (session 07, [quick])
# Runs the Godot Quest app (state-driven scene at spot 0) alone or together with the UE flat hybrid run
# (quest_hybrid.sh, nullrhi_render, TCP loopback) and records: VrApi FPS/App/GPU%/CPU%, TMW_QUEST_PERF, per-thread CPU,
# process memory, CPU frequencies. Output: captures/quest/<tag>/ (logcat.txt, samples.txt, export.log...).
#   sp = Godot --ue-screen-percentage (100 = native 1680x1760), ue = start the UE after the app hooked.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
tag="$1"; sp="${2:-100}"; ue="${3:-0}"; secs="${4:-150}"
O="$ROOT/captures/quest/$tag"; mkdir -p "$O"
WO="$(cd "$O" && pwd -W)"
Q() { adb -s "$S" "$@"; }
PKG=${PKG:-com.local.themidnightwalk}
AF=/sdcard/Android/data/$PKG/files
adb connect "$S" >/dev/null 2>&1 || true
Q push "$(cd "$ROOT/scripts" && pwd -W)/probe_amph.sh" /data/local/tmp/probe_amph.sh >/dev/null 2>&1; Q shell "chmod 755 /data/local/tmp/probe_amph.sh"
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
Q shell "am force-stop $PKG; rm -f $AF/tmw_extra_args.txt"
ARGS="${APP_ARGS:---spot=0 --hide-companions --no-msaa --ue-screen-percentage=$sp --state-log --state-tcp=47100 --state-feedback}"
Q shell "echo '$ARGS' > $AF/tmw_extra_args.txt; chmod 644 $AF/tmw_extra_args.txt"
Q shell "setprop debug.oculus.guardian_pause 1; input keyevent KEYCODE_WAKEUP; am broadcast -a com.oculus.vrpowermanager.prox_close >/dev/null"
# Leave any other foreground VR app (shared headset: another agent's game can be frontmost -> am start is ignored/hangs).
Q shell "input keyevent KEYCODE_HOME" >/dev/null 2>&1
sleep 2
Q logcat -c
timeout $((secs+240)) adb -s "$S" logcat -b all -v time -s godot:V VrApi:V AndroidRuntime:E ActivityManager:I lmkd:V DEBUG:V libc:V tombstoned:V WindowManager:I > "$WO/logcat.txt" 2>&1 &
LC=$!
t0=$(date +%s)
timeout 60 adb -s "$S" shell "am start -W -n $PKG/com.godot.game.GodotAppLauncher" > "$O/start_app.txt" 2>&1
echo "app args: $ARGS" > "$O/samples.txt"
up=0
for i in $(seq 1 45); do sleep 2; if grep -aq -e "TMW_QUEST_PERF" -e "TMW_STATE: hooked" "$O/logcat.txt"; then up=1; break; fi; done
if [ "$up" = "0" ]; then
  # am start -W / the first launch can hang or die silently (seen once in ~120 runs): retry once without -W.
  # A leftover "Reprojected OS dialog" (e.g. a permission dialog from another app) also blocks every launch:
  # vrshell logs "Launch is blocked because: a Reprojected OS dialog is currently showing". Dismiss it first.
  echo "no app output after 90 s - dismissing possible OS dialog and retrying am start" >> "$O/samples.txt"
  Q shell "input keyevent KEYCODE_BACK; sleep 1; am force-stop com.android.permissioncontroller" >/dev/null 2>&1
  sleep 1
  timeout 60 adb -s "$S" shell "am start -n $PKG/com.godot.game.GodotAppLauncher" >> "$O/start_app.txt" 2>&1
  for i in $(seq 1 45); do sleep 2; if grep -aq -e "TMW_QUEST_PERF" -e "TMW_STATE: hooked" "$O/logcat.txt"; then up=1; break; fi; done
fi
if [ "$up" = "0" ]; then
  echo "app never came up after 180 s - aborting run" >> "$O/samples.txt"
  kill $LC 2>/dev/null
  Q shell "am force-stop $PKG; rm -f $AF/tmw_extra_args.txt"
  bash "$ROOT/scripts/q.sh" cleanup >/dev/null 2>&1
  echo "== $tag FAILED: app did not start"
  exit 3
fi
echo "app up after $(( $(date +%s) - t0 )) s" >> "$O/samples.txt"
if [ "$ue" = "1" ]; then
  for i in $(seq 1 30); do if grep -aq "TMW_STATE: hooked" "$O/logcat.txt"; then break; fi; sleep 2; done
  UEEXTRA=(); [ -n "$COLD_EVERY" ] && UEEXTRA+=("TMW_COLD_EVERY=$COLD_EVERY"); [ -n "$UE_EXTRA" ] && UEEXTRA+=($UE_EXTRA)
  ( bash "$ROOT/scripts/quest_hybrid.sh" "${tag}_ue" tick:0 $((secs+20)) TMW_TCP_PORT=47100 TMW_SNAP_MS=${SNAP_MS:-33} "${UEEXTRA[@]}" > "$O/ue_run.txt" 2>&1 ) &
  UEPID=$!
  sleep 45
fi
sample() {
  echo "=== sample $1 t=$(( $(date +%s) - t0 ))s" >> "$O/samples.txt"
  Q shell "top -H -b -n 2 -d 2 2>/dev/null | awk '/PID/ {c++} c==2' | head -26" >> "$O/samples.txt" 2>&1
  Q shell "dumpsys meminfo 2>/dev/null | grep -E 'Total RAM|Free RAM|Used RAM|Lost RAM|amphora|midnightwalk|wine'" >> "$O/samples.txt" 2>&1
  Q shell "cat /proc/pressure/cpu /proc/pressure/memory 2>/dev/null; for c in 0 1 2 3 4 5; do cat /sys/devices/system/cpu/cpu\$c/cpufreq/scaling_cur_freq 2>/dev/null; done | tr '\n' ' '; echo; dumpsys battery | grep temperature" >> "$O/samples.txt" 2>&1
  echo "--- godot meminfo" >> "$O/samples.txt"
  if [ "$PKG" = "com.local.tmwhybrid" ]; then
    echo "--- smaps ($PKG)" >> "$O/samples.txt"
    Q shell "run-as $PKG sh /data/local/tmp/smaps_app.sh 20" >> "$O/samples.txt" 2>&1
  fi
  Q shell "p=\$(pidof $PKG); dumpsys meminfo \$p 2>/dev/null | grep -E 'Java Heap|Native Heap|Code:|Stack:|Graphics:|Private Other|System:|TOTAL PSS|Unknown|Gfx dev|EGL|GL mtrack|Ashmem|Other mmap|.so mmap|.pck|.apk mmap' | head -24; echo godot_adj=\$(cat /proc/\$p/oom_score_adj)" >> "$O/samples.txt" 2>&1
  echo "--- amphora procs" >> "$O/samples.txt"
  Q shell "run-as app.amphora sh /data/local/tmp/probe_amph.sh" >> "$O/samples.txt" 2>&1
}
for k in 1 2 3; do sample $k; sleep 15; done
rest=$(( secs - ($(date +%s) - t0) ))
[ "$rest" -gt 0 ] && sleep "$rest"
if [ "$ue" = "1" ]; then wait $UEPID 2>/dev/null; fi
kill $LC 2>/dev/null
Q shell "am force-stop $PKG; rm -f $AF/tmw_extra_args.txt"
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1; bash "$ROOT/scripts/q.sh" cleanup >/dev/null 2>&1
echo "== $tag sp=$sp ue=$ue done"
echo "VrApi samples:"; grep -a VrApi "$O/logcat.txt" | tail -4 | cut -c1-260
echo "PERF:"; grep -a TMW_QUEST_PERF "$O/logcat.txt" | tail -3 | cut -c1-260
echo "STATE:"; grep -a "TMW_STATE frame" "$O/logcat.txt" | tail -2 | cut -c1-260
