#!/usr/bin/env bash
# threads.sh <secs>: per-thread CPU of the game on the Quest over <secs> seconds (from /proc/<pid>/task/*/stat).
# Prints total cores and the top 14 threads as % of one core. Snapshots go to captures/.tmp/ (gitignored).
export MSYS_NO_PATHCONV=1; S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd -W)"; T="$ROOT/captures/.tmp"; mkdir -p "$T"
pid=$(adb -s $S shell "ps -A -o PID,ARGS | grep -i 'shipping.exe' | grep -v -e grep -e explorer" | awk '{print $1}' | head -1)
[ -z "$pid" ] && { echo no game; exit 1; }
snap() { adb -s $S shell "for t in /proc/$pid/task/*; do echo \$(basename \$t) \$(cut -d' ' -f14,15 \$t/stat) \$(tr ' ' '_' < \$t/comm); done"; }
snap > "$T/threads_t0"; sleep "$1"; snap > "$T/threads_t1"
python - "$1" "$T/threads_t0" "$T/threads_t1" <<'EOF'
import sys
secs = float(sys.argv[1]); a = {}
for l in open(sys.argv[2]):
    p = l.split()
    if len(p) >= 4: a[p[0]] = int(p[1]) + int(p[2])
rows = []
for l in open(sys.argv[3]):
    p = l.split()
    if len(p) >= 4 and p[0] in a: rows.append(((int(p[1]) + int(p[2]) - a[p[0]]) / 100 / secs, p[0], p[3]))
rows.sort(reverse=True); tot = sum(r[0] for r in rows)
print(f"total {tot:.2f} cores over {len(rows)} threads")
for c, t, n in rows[:14]: print(f"{c*100:6.1f}%  {t:>6}  {n}")
EOF
