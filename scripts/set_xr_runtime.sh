#!/usr/bin/env bash
# set_xr_runtime.sh [json windows path]  - registers the OpenXR runtime in the game's Wine prefix
# (HKLM\SOFTWARE\Khronos\OpenXR\1 ActiveRuntime). Needed because the OpenXR loader ignores
# XR_RUNTIME_JSON in elevated processes, and Wine processes count as elevated. Wine must not be running.
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; WIN_ROOT="$(cd "$ROOT" && pwd -W)"
J="${1:-D:\\Download\\amphora-test\\tmwxr\\tmwxr.json}"
P=files/amphora/prefixes/10b7b3cacdbb
Q() { adb -s "$S" "$@"; }
bash "$ROOT/scripts/q.sh" end >/dev/null 2>&1
T="$ROOT/captures/bench/system.reg"
Q exec-out "run-as app.amphora cat $P/system.reg" > "$T"
[ -s "$T" ] || { echo "could not read system.reg"; exit 1; }
[ -f "$ROOT/captures/bench/system.reg.orig" ] || cp "$T" "$ROOT/captures/bench/system.reg.orig"
n0=$(wc -c < "$T")
python - "$WIN_ROOT/captures/bench/system.reg" "$J" <<'PY'
import sys, re, time
p, j = sys.argv[1], sys.argv[2]
s = open(p, encoding="utf-8", errors="surrogateescape", newline="").read()
nl = "\r\n" if "\r\n" in s else "\n"
esc = j.replace("\\", "\\\\")
key = "[Software\\\\Khronos\\\\OpenXR\\\\1]"
# drop any existing section for this key
# (line-wise: the section header plus its lines up to the next blank line / section)
out, skip = [], False
for line in s.splitlines(keepends=True):
    if line.startswith("["):
        skip = line.startswith(key)
    if not skip:
        out.append(line)
s = "".join(out)
s = s.rstrip("\r\n") + nl + nl + f"{key} {int(time.time())}{nl}" + f'"ActiveRuntime"="{esc}"{nl}'
open(p, "w", encoding="utf-8", errors="surrogateescape", newline="").write(s)
print("ActiveRuntime ->", j)
PY
n1=$(wc -c < "$T"); d=$(( n1 - n0 )); d=${d#-}
[ "$d" -lt 4096 ] || { echo "system.reg size changed $n0 -> $n1; not pushing"; exit 1; }
Q push "$WIN_ROOT/captures/bench/system.reg" /data/local/tmp/system.reg >/dev/null
Q shell chmod 644 /data/local/tmp/system.reg
Q shell "run-as app.amphora sh -c 'cp /data/local/tmp/system.reg $P/system.reg'"
Q exec-out "run-as app.amphora grep -A1 -F 'Khronos\\\\OpenXR\\\\1]' $P/system.reg"
