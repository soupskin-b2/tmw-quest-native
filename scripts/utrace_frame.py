#!/usr/bin/env python3
"""One-frame pass table from a Turnip u_trace CSV. Frames are delimited by the 8-draw UI pass at the
swapchain size (title screen), or with ui=prepass at the depth prepass (VR). Consecutive passes with the same shape are merged (xN).
    python scripts/utrace_frame.py trace.csv [frame_back=2] [min_ms=0.1] [ui=3360x1760]"""
import re, sys
path = sys.argv[1]; back = int(sys.argv[2]) if len(sys.argv) > 2 else 2
mn = float(sys.argv[3]) if len(sys.argv) > 3 else 0.1; ui = sys.argv[4] if len(sys.argv) > 4 else "3360x1760"
rows = []
for ln in open(path, encoding="utf-8", errors="replace"):
    p = ln.rstrip("\n").split(",", 4)
    if len(p) < 4 or not p[2].isdigit():
        continue
    rows.append((int(p[2]), p[3], dict((m.group(1), m.group(2).strip()) for m in re.finditer(r"(\w+)=([^,]*)", p[4] if len(p) > 4 else ""))))
T = max(r[0] for r in rows)
seq = []; st = None; cs = None
for t, ev, a in rows:
    if t < T - 2e9:
        continue
    if ev == "start_render_pass":
        st = (t, a)
    elif ev == "end_render_pass" and st:
        s = st[1]
        seq.append((st[0], t, "RP %sx%s att=%s d=%s %s" % (s["width"], s["height"], s["attachment_count"], s["hasDepth"][0],
                    "GMEM" if a.get("tiledRender") == "true" else "SYS"), int(a.get("drawCount") or 0)))
        st = None
    elif ev in ("start_compute", "start_compute_indirect"):
        cs = t
    elif ev in ("end_compute", "end_compute_indirect") and cs:
        seq.append((cs, t, "CS", 0)); cs = None
seq.sort()
if ui == "prepass":  # VR / no UI pass: frames start at the depth prepass (depth-only, many draws, > 2 ms)
    uis = [i - 1 for i, s in enumerate(seq) if " att=1 d=t" in s[2] and s[3] >= 50 and s[1] - s[0] > 2e6]
else:
    uis = [i for i, s in enumerate(seq) if s[2].startswith("RP " + ui + " att=1 d=f") and s[3] == 8]
a, b = uis[-back - 1], uis[-back]
fr = seq[a + 1:b + 1]
print("frame: %d items, %.1f ms GPU busy, span %.1f ms" % (len(fr), sum(e - s for s, e, _, _ in fr) / 1e6, (fr[-1][1] - fr[0][0]) / 1e6))
out = []
for s, e, l, d in fr:
    if out and out[-1][0] == l and l.startswith("RP"):
        out[-1][1] += e - s; out[-1][2] += 1; out[-1][3] += d
    else:
        out.append([l, e - s, 1, d])
for l, d, n, dr in out:
    if d / 1e6 >= mn:
        print(f"{d / 1e6:7.2f}ms x{n:<3d} draws={dr:<4d} {l}")
