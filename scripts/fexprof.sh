#!/usr/bin/env bash
# fexprof.sh <tag> [secs=15] [mode=vr|headless]
# CPU profile of the game under FEX on the Quest, run exactly as a normal launch (warm FEX code cache).
# Guest code is identified by dumping FEX's JIT code buffers after sampling: each block carries its guest
# RIP in its tail (scripts/fexprof.py walk_code; checked 2304/2304 against FEX's own perf map).
# NAMING=1: also have FEX write a perf map (FEX_BLOCKJITNAMING=1 -> \tmp\perf-<linux pid>.map on the
# game's current drive, D: = /sdcard) with a cold cache. That run hung before xrBeginSession 2 of 4
# times (GameThread futex, FEX:DiskCache thread alive), so it's only for cross-checks. simpleperf
# (run-as app.amphora, same uid as the game; -m 8 keeps its buffers under the 516 KB mlock limit, else it
# tries to setprop the limits and fails) samples all threads, scripts/fexprof.py maps the samples to
# exe RVAs / x64 functions (.pdata) / host libraries. With NAMING the game's FEX cache is moved aside (cached
# blocks aren't named) and restored on exit. Output -> captures/fexprof/<tag>/.
# vr: title scene, ultralow + sp6.25 (as captures/bench/vr_threads_sp6). headless: -nullrhi, t.MaxFPS=72.
# Env knobs: MAXFPS=<n> (headless t.MaxFPS, default 72; 0 = uncapped), EXTRA_CVARS='a=1;b=2' (vr: appended to
# the Engine.ini cvars, e.g. t.MaxFPS=72), HOOKS_INI=<host file> (vr: pushed as tmw_hooks.ini and TMW_HOOKS set,
# e.g. a file with 'vsonly fs.*' to drop all fragment work), SP=<screen percentage> (vr, default 6.25),
# CPULEVEL=<n> (debug.oculus.cpuLevel set before sampling, reset to 4 after; big-core MHz -> cpufreq.txt).
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
tag="$1"; secs="${2:-15}"; mode="${3:-vr}"
O="$ROOT/captures/fexprof/$tag"; mkdir -p "$O"
Q() { adb -s "$S" "$@"; }
RA() { Q shell "run-as app.amphora sh -c '$1'"; }
PFX=files/amphora/prefixes/10b7b3cacdbb
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
Q shell 'mkdir -p /sdcard/tmp; rm -f /sdcard/tmp/perf-*.map'
RA "mkdir -p $PFX/drive_c/tmp; rm -f $PFX/drive_c/tmp/perf-*.map files/fexprof.*"
FC=cache/amphora/games/10b7b3cacdbb/fex-emu
FEXENV=""
if [ -n "$NAMING" ]; then
  FEXENV="FEX_BLOCKJITNAMING=1"
  RA "[ -d $FC.bak ] || mv $FC $FC.bak"
fi
restore() { bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1; RA "[ -d $FC.bak ] && rm -rf $FC && mv $FC.bak $FC"; bash "$ROOT/scripts/q.sh" cleanup >/dev/null 2>&1; }
trap restore EXIT
if [ "$mode" = headless ]; then
  # headless_quest.sh samples threads itself; here only start the game the same way
  CFG="$PFX/drive_c/users/steamuser/AppData/Local/TheMidnightWalk/Saved/Config/Windows"
  cp "$ROOT/captures/bench/Engine.base.ini" "$O/Engine.ini"; printf '\n[SystemSettings]\nt.MaxFPS=%s\n' "${MAXFPS:-72}" >> "$O/Engine.ini"
  Q push "$WIN_ROOT/captures/fexprof/$tag/Engine.ini" /data/local/tmp/Engine.ini >/dev/null; Q shell chmod 644 /data/local/tmp/Engine.ini
  # t.MaxFPS in Engine.ini is overridden when the game applies GameUserSettings (ApplySettings ->
  # SetFrameRateLimitCVar): the cap has to come from FrameRateLimit there (0 = uncapped).
  cat > "$O/GameUserSettings.ini" <<INI
[ScalabilityGroups]
sg.ResolutionQuality=100
sg.ViewDistanceQuality=0
sg.AntiAliasingQuality=0
sg.ShadowQuality=0
sg.GlobalIlluminationQuality=0
sg.ReflectionQuality=0
sg.PostProcessQuality=0
sg.TextureQuality=0
sg.EffectsQuality=0
sg.FoliageQuality=0
sg.ShadingQuality=0

[/Script/TheMidnightWalk.MWGameUserSettings]
bDLSS=False
SuperResolution=0
AmdFidelityFX=False
bUseVSync=False
bUseDynamicResolution=False
ResolutionSizeX=1280
ResolutionSizeY=720
LastUserConfirmedResolutionSizeX=1280
LastUserConfirmedResolutionSizeY=720
FullscreenMode=2
LastConfirmedFullscreenMode=2
PreferredFullscreenMode=2
FrameRateLimit=$(printf '%.6f' "${MAXFPS:-72}")
INI
  Q push "$WIN_ROOT/captures/fexprof/$tag/GameUserSettings.ini" /data/local/tmp/GameUserSettings.ini >/dev/null; Q shell chmod 644 /data/local/tmp/GameUserSettings.ini
  RA "cp /data/local/tmp/Engine.ini $CFG/Engine.ini; cp /data/local/tmp/GameUserSettings.ini $CFG/GameUserSettings.ini; rm -f $CFG/Scalability.ini"
  bash "$ROOT/scripts/q.sh" start '/sdcard/Games/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe' \
    "TheMidnightWalk -dx11 -nullrhi -windowed -ResX=1280 -ResY=720 -nosplash" 'wine.sync=wineserver' \
    "wine.env=XR_RUNTIME_JSON=Z:\\nonexistent.json
$FEXENV" >/dev/null || { echo "start failed"; exit 1; }
  sleep 70
else
  XRW='D:\\Download\\amphora-test\\tmwxr'
  if [ -n "$HOOKS_INI" ]; then
    cp "$HOOKS_INI" "$O/tmw_hooks.ini"
    Q push "$WIN_ROOT/captures/fexprof/$tag/tmw_hooks.ini" /sdcard/Download/amphora-test/tmwxr/tmw_hooks.ini >/dev/null
    export TMWXR_EXTRA="TMW_HOOKS=${XRW}\\\\tmw_hooks.ini"
  fi
  SCALABILITY_INI="$ROOT/scripts/Scalability.ultralow.ini" CVARS="r.ScreenPercentage=${SP:-6.25}${EXTRA_CVARS:+;$EXTRA_CVARS}" \
    bash "$ROOT/scripts/bench_vr.sh" "fexprof_$tag" 0 40 5 ${FEXENV:+"wine.env=$FEXENV"} | tail -1 | tee "$O/bench.txt"
fi
pid=$(Q shell "ps -A -o PID,ARGS | grep -i 'shipping.exe' | grep -v -e grep -e explorer" | awk '{print $1}' | head -1)
[ -z "$pid" ] && { echo "game not running"; exit 1; }
echo "pid $pid"
if [ -n "$CPULEVEL" ]; then Q shell "setprop debug.oculus.cpuLevel $CPULEVEL"; sleep 4; fi
echo "cpuLevel $(Q shell getprop debug.oculus.cpuLevel | tr -d '\r') big cores $(Q shell cat /sys/devices/system/cpu/cpu2/cpufreq/scaling_cur_freq | tr -d '\r') kHz" | tee "$O/cpufreq.txt"
# per-thread state + kernel wait channel, to tell a hang from a slow frame
Q exec-out "run-as app.amphora sh -c 'for t in /proc/$pid/task/*; do echo \$(basename \$t) \$(cut -d\" \" -f3,14,15 \$t/stat) \$(cat \$t/wchan) \$(cat \$t/comm); done'" > "$O/thread_state.txt"
Q shell 'setprop security.perf_harden 0'   # debug property, resets on reboot; simpleperf refuses otherwise
RA "simpleperf record -m 8 -p $pid -e cpu-clock -f 1000 --duration $secs -o files/fexprof.data" 2>&1 | tail -3
bash "$ROOT/scripts/threads.sh" 5 > "$O/threads.txt" 2>&1
# JIT code buffers (anonymous rwx mappings) straight from the game's memory: every FEX block carries a
# header (u32 offset to its tail) and a tail with its guest RIP, so fexprof.py can name blocks the perf map
# missed (FEX's per-thread 4 KB symbol buffers are only written when full, so a thread's last blocks
# never reach the map).
Q exec-out "run-as app.amphora cat /proc/$pid/maps" > "$O/maps.txt"
mkdir -p "$O/code"
grep -E '^[0-9a-f]+-[0-9a-f]+ rwxp 00000000 00:00 0 *(\[anon:FEXMemJIT\])? *$' "$O/maps.txt" | while read -r range rest; do
  a=$((16#${range%-*})); b=$((16#${range#*-}))
  [ $(( (b - a) >> 16 )) -lt 1 ] && continue
  Q exec-out "run-as app.amphora dd if=/proc/$pid/mem bs=4096 skip=$((a / 4096)) count=$(((b - a) / 4096)) 2>/dev/null" > "$O/code/${range%-*}.bin" < /dev/null
  echo "code ${range} $(stat -c %s "$O/code/${range%-*}.bin")"
done
# perf map: the game's drive (D: = /sdcard) or C:
for f in /sdcard/tmp/perf-$pid.map; do Q shell "ls -la $f" 2>/dev/null; done
RA "ls -la $PFX/drive_c/tmp/" 2>/dev/null
Q exec-out "cat /sdcard/tmp/perf-$pid.map" > "$O/perf.map" 2>/dev/null
[ -s "$O/perf.map" ] || Q exec-out "run-as app.amphora cat $PFX/drive_c/tmp/perf-$pid.map" > "$O/perf.map"
RA "simpleperf report -i files/fexprof.data --sort comm,dso -n --percent-limit 0.3" > "$O/report_dso.txt" 2>&1
Q exec-out "run-as app.amphora simpleperf report-sample -i files/fexprof.data" > "$O/samples.txt" 2>"$O/report_sample.err"
echo "$pid" > "$O/pid"; [ -n "$CPULEVEL" ] && Q shell "setprop debug.oculus.cpuLevel 4" >/dev/null
bash "$ROOT/scripts/q.sh" pull "$O/session.log"
bash "$ROOT/scripts/q.sh" end >/dev/null; bash "$ROOT/scripts/q.sh" cleanup >/dev/null
ls -la "$O"
