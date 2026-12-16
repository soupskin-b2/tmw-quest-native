#!/usr/bin/env python3
"""tmw: host tool for the DXVK TMW hooks (patches/dxvk/tmw-hooks.patch) on the Quest.

  python scripts/tmw.py profile <tag> [--sg 0] [--warm 40] [--secs 30] [--scal ini] [--cvars 'a=1;b=2'] [--ini 'vsonly fs.*']
      Starts the VR title scene (bench_vr.sh) with TMW_HOOKS set and `profile 1`, waits --secs, pulls
      the per-draw report and prints the cost table of the last full window (ms per frame, scaled by the
      unprofiled frame time measured by tmwxr before profiling starts).
  python scripts/tmw.py ablate <tag> --variant 'name=skip fs.ab;vsonly fs.cd' [--variant ...]
      [--settle 5] [--measure 10] [--sg 0] [--reps 1]
      One game session; for each variant: push the ini, settle, measure tmwxr gpu_ms; a baseline (empty
      ini) is measured before every variant, so drift cancels. Prints delta ms per variant.
  python scripts/tmw.py report <prof.txt> [--frame-ms X] [--by key|fs|vs|pass] [--top 40]
      Re-prints a pulled report.
Every run appends a JSON line to captures/results.jsonl.
"""
import argparse, json, os, re, subprocess, sys, time
from collections import defaultdict
from datetime import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SERIAL = os.environ.get("ANDROID_SERIAL", "192.168.0.232:5555")
XRD = "/sdcard/Download/amphora-test/tmwxr"
XRW = r"D:\Download\amphora-test\tmwxr"
INI_DEV, INI_WIN = XRD + "/tmw_hooks.ini", XRW + r"\tmw_hooks.ini"
PROF_DEV = INI_DEV + ".prof.txt"
os.environ["MSYS_NO_PATHCONV"] = "1"


def adb(*a, check=True, text=True):
    r = subprocess.run(["adb", "-s", SERIAL, *a], capture_output=True, text=text)
    if check and r.returncode:
        raise SystemExit(f"adb {' '.join(a)} failed: {r.stderr.strip()}")
    return r.stdout


def push_ini(text, tag):
    p = os.path.join(ROOT, "captures", "bench", tag, "tmw_hooks.ini")
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, "w", encoding="utf-8", newline="\n").write(text)
    adb("push", p, INI_DEV)


def dev_clock():
    return adb("shell", "date +%H:%M:%S.%N").strip()[:12]


def stats_between(t0, t1):
    log = adb("shell", f"cat {XRD}/tmwxr.log", check=False)
    out = []
    for ln in log.splitlines():
        m = re.match(r"(\d\d:\d\d:\d\d\.\d+) STATS .*fps=([\d.]+) cpu_ms=([\d.]+) gpu_ms=([\d.]+)", ln)
        if m and t0 <= m.group(1)[:12] <= t1:
            out.append((float(m.group(2)), float(m.group(4))))
    return out


def mean(xs):
    return sum(xs) / len(xs) if xs else 0.0


def start_game(tag, a, hooks_ini):
    """Launch through bench_vr.sh (short window); the game keeps running afterwards."""
    push_ini(hooks_ini, tag)
    adb("shell", f"rm -f {PROF_DEV}", check=False)
    env = dict(os.environ)
    # bench_vr.sh expands TMWXR_EXTRA with printf %b: escape the path's backslashes
    env["TMWXR_EXTRA"] = "TMW_HOOKS=" + INI_WIN.replace("\\", "\\\\") + ("\\n" + a.tmwxr_extra if a.tmwxr_extra else "")
    if a.scal:
        env["SCALABILITY_INI"] = a.scal
    if a.cvars:
        env["CVARS"] = a.cvars
    env.setdefault("BEGIN_WAIT", "90")
    cmd = ["bash", os.path.join(ROOT, "scripts", "bench_vr.sh"), tag, str(a.sg), str(a.warm), "8"]
    r = subprocess.run(cmd, env=env, capture_output=True, text=True)
    row = [l for l in r.stdout.splitlines() if l.startswith(tag + "\t")]
    if not row or "fps=0.00" in row[-1]:
        print(r.stdout[-2000:], r.stderr[-2000:])
        raise SystemExit("game did not reach a steady VR frame")
    print(row[-1])
    return row[-1]


def end_game():
    subprocess.run(["bash", os.path.join(ROOT, "scripts", "q.sh"), "end"], capture_output=True)
    subprocess.run(["bash", os.path.join(ROOT, "scripts", "q.sh"), "cleanup"], capture_output=True)


def record(entry):
    entry["when"] = datetime.now().isoformat(timespec="seconds")
    with open(os.path.join(ROOT, "captures", "results.jsonl"), "a", encoding="utf-8") as f:
        f.write(json.dumps(entry) + "\n")


def parse_report(text):
    """-> list of windows: {secs, gpu_ms_per_s, rows: [(ms_per_s, share, count_per_s, key)]}"""
    wins, cur = [], None
    for ln in text.splitlines():
        if ln.startswith("WINDOW "):
            d = dict(kv.split("=", 1) for kv in ln.split()[2:])
            cur = {"secs": float(d["secs"]), "gpu_ms_per_s": float(d["gpu_ms_per_s"]), "rows": []}
        elif ln == "END" and cur:
            wins.append(cur); cur = None
        elif cur and ln and not ln.startswith("#"):
            p = ln.split("\t", 3)
            cur["rows"].append((float(p[0]), float(p[1]), float(p[2]), p[3]))
    return wins


def group_key(key, by):
    f = key.split()
    if by == "key" or f[0] != "draw":
        return key if by == "key" else (f[0] + " " + f[1] if f[0] in ("rp_begin", "rp_end") else key)
    return {"fs": "fs " + f[3], "vs": "vs " + f[2], "pass": "pass " + f[1]}[by]


def print_table(win, frame_ms, by, top):
    agg = defaultdict(lambda: [0.0, 0.0])
    for ms, share, cnt, key in win["rows"]:
        g = agg[group_key(key, by)]; g[0] += share; g[1] += cnt
    tot = sum(v[0] for v in agg.values()) or 1.0
    fps_prof = None
    print(f"{'ms/frame':>9} {'share':>6} {'cnt/s':>7}  {by}")
    for k, (share, cnt) in sorted(agg.items(), key=lambda kv: -kv[1][0])[:top]:
        print(f"{share / tot * frame_ms:9.2f} {share / tot:6.1%} {cnt:7.1f}  {k}")
    return {k: round(v[0] / tot * frame_ms, 3) for k, v in agg.items()}


def cmd_profile(a):
    tag = a.tag
    extra = "".join(l.strip() + "\n" for l in (a.ini or "").split(";") if l.strip())
    start_game(tag, a, extra)  # baseline frame time first (with the --ini lines), profiler idle
    t0 = dev_clock(); time.sleep(10); base = stats_between(t0, dev_clock())
    frame_ms = mean([g for _, g in base])
    print(f"unprofiled gpu_ms {frame_ms:.1f} (n={len(base)})")
    push_ini(f"profile 1\nwindow {a.window}\n" + extra, tag)
    time.sleep(a.secs)
    prof = adb("shell", f"cat {PROF_DEV}", check=False)
    end_game()
    out = os.path.join(ROOT, "captures", "bench", tag, "prof.txt")
    open(out, "w", encoding="utf-8", newline="\n").write(prof)
    wins = parse_report(prof)
    if len(wins) < 2:
        raise SystemExit(f"not enough profile windows ({len(wins)}); see {out}")
    win = wins[-1]
    print(f"profiled window: {win['secs']:.1f}s, gpu {win['gpu_ms_per_s']:.0f} ms/s; scaled to {frame_ms:.1f} ms/frame")
    table = print_table(win, frame_ms, a.by, a.top)
    record({"kind": "profile", "tag": tag, "sg": a.sg, "frame_ms": frame_ms, "by": a.by,
            "top": dict(sorted(table.items(), key=lambda kv: -kv[1])[:60])})


def cmd_ablate(a):
    variants = []
    for v in a.variant:
        name, _, body = v.partition("=")
        variants.append((name, body.replace(";", "\n") + "\n"))
    start_game(a.tag, a, "")
    results = []
    try:
        for rep in range(a.reps):
            for name, body in variants:
                row = {}
                for label, text in (("base", ""), (name, body)):
                    push_ini(text, a.tag)
                    time.sleep(a.settle)
                    t0 = dev_clock(); time.sleep(a.measure); st = stats_between(t0, dev_clock())
                    row[label] = mean([g for _, g in st])
                d = row[name] - row["base"]
                print(f"{name:30s} base {row['base']:7.1f}  variant {row[name]:7.1f}  delta {d:+7.1f} ms")
                results.append({"variant": name, "ini": body, "base_ms": row["base"], "ms": row[name], "delta_ms": d})
    finally:
        end_game()
    record({"kind": "ablate", "tag": a.tag, "sg": a.sg, "results": results})


def cmd_report(a):
    wins = parse_report(open(a.file, encoding="utf-8").read())
    print_table(wins[-1], a.frame_ms or wins[-1]["gpu_ms_per_s"], a.by, a.top)


ap = argparse.ArgumentParser()
sub = ap.add_subparsers(dest="cmd", required=True)
for name in ("profile", "ablate"):
    p = sub.add_parser(name)
    p.add_argument("tag"); p.add_argument("--sg", type=int, default=0); p.add_argument("--warm", type=int, default=40)
    p.add_argument("--scal"); p.add_argument("--cvars"); p.add_argument("--tmwxr-extra", default="")
    if name == "profile":
        p.add_argument("--secs", type=int, default=30); p.add_argument("--window", type=int, default=10)
        p.add_argument("--ini", help="extra hook lines for the whole run, ';'-separated, e.g. 'vsonly fs.*'")
        p.add_argument("--by", default="key", choices=["key", "fs", "vs", "pass"]); p.add_argument("--top", type=int, default=40)
    else:
        p.add_argument("--variant", action="append", required=True)
        p.add_argument("--settle", type=float, default=5); p.add_argument("--measure", type=float, default=10)
        p.add_argument("--reps", type=int, default=1)
r = sub.add_parser("report"); r.add_argument("file"); r.add_argument("--frame-ms", type=float)
r.add_argument("--by", default="key", choices=["key", "fs", "vs", "pass"]); r.add_argument("--top", type=int, default=40)
a = ap.parse_args()
{"profile": cmd_profile, "ablate": cmd_ablate, "report": cmd_report}[a.cmd](a)
