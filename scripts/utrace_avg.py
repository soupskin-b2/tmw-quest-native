#!/usr/bin/env python3
"""Average per-pass timings across the steady frames at the end of a Turnip u_trace CSV (VR; frames are delimited
by the depth prepass, same rule as utrace_frame.py ui=prepass; the last <skip_s> seconds are ignored).
    python scripts/utrace_avg.py trace.csv [skip_s=2.0]"""
import re, sys, statistics
from collections import defaultdict
path = sys.argv[1]; skip_s = float(sys.argv[2]) if len(sys.argv) > 2 else 2.0
rows = []
for ln in open(path, encoding="utf-8", errors="replace"):
    p = ln.rstrip("\n").split(",", 4)
    if len(p) < 4 or not p[2].isdigit():
        continue
    rows.append((int(p[2]), p[3], dict((m.group(1), m.group(2).strip()) for m in re.finditer(r"(\w+)=([^,]*)", p[4] if len(p) > 4 else ""))))
T = max(r[0] for r in rows)
seq = []; st = None; cs = None
for t, ev, a in rows:
    if t < T - 15e9:
        continue
    if ev == "start_render_pass":
        st = (t, a)
    elif ev == "end_render_pass" and st:
        s = st[1]
        seq.append((st[0], t, "RP %sx%s att=%s d=%s %s" % (s["width"], s["height"], s["attachment_count"], s["hasDepth"][0], "GMEM" if a.get("tiledRender") == "true" else "SYS"), int(a.get("drawCount") or 0)))
        st = None
    elif ev in ("start_compute", "start_compute_indirect"):
        cs = t
    elif ev in ("end_compute", "end_compute_indirect") and cs:
        seq.append((cs, t, "CS", 0)); cs = None
seq.sort()
uis = [i for i, s in enumerate(seq) if " att=1 d=t" in s[2] and s[3] >= 50 and s[1] - s[0] > 1.5e6 and s[2].startswith("RP")]
frames = []
for a, b in zip(uis, uis[1:]):
    fr = seq[a:b]
    if fr[-1][1] < T - int(skip_s * 1e9):
        frames.append(fr)
print("steady frames:", len(frames), "T=%.2fs" % (T / 1e9))
if not frames:
    sys.exit(0)
agg = defaultdict(lambda: [0.0, 0, 0.0]); tot = []
for fr in frames:
    busy = sum(e - s for s, e, _, _ in fr) / 1e6; tot.append(busy)
    per = {}
    for s, e, l, d in fr:
        key = l if l == "CS" else l
        per[key] = per.get(key, [0, 0]); per[key][0] += e - s; per[key][1] += d
    for k, (dt, dr) in per.items():
        agg[k][0] += dt; agg[k][1] += 1; agg[k][2] += dr
print("busy ms mean %.1f median %.1f min %.1f max %.1f" % (statistics.mean(tot), statistics.median(tot), min(tot), max(tot)))
for k, (dt, n, dr) in sorted(agg.items(), key=lambda kv: -kv[1][0]):
    ms = dt / n / 1e6; draws = dr / n
    if ms >= 0.15:
        print("   %6.2f ms/frame  draws=%5.0f   %s" % (ms, draws, k))
