#!/usr/bin/env python3
"""List render passes in the last <window_ms> of a Turnip u_trace CSV, in submission order.
    python scripts/utrace_passes.py trace.csv [window_ms=400] [min_ms=0.3] [--post]   (--post: colour-only passes)"""
import re, sys
path = sys.argv[1]
nums = [a for a in sys.argv[2:] if not a.startswith("--")]
win = float(nums[0]) if nums else 400.0; mn = float(nums[1]) if len(nums) > 1 else 0.3
post = "--post" in sys.argv
rows = []
for ln in open(path, encoding="utf-8", errors="replace"):
    p = ln.rstrip("\n").split(",", 4)
    if len(p) < 4 or not p[2].isdigit():
        continue
    rows.append((int(p[2]), p[3], dict((m.group(1), m.group(2).strip()) for m in re.finditer(r"(\w+)=([^,]*)", p[4] if len(p) > 4 else ""))))
T = max(r[0] for r in rows); st = None; t0 = None
for t, ev, a in rows:
    if t < T - win * 1e6:
        continue
    if ev == "start_render_pass":
        st = (t, a)
    elif ev == "end_render_pass" and st:
        ms = (t - st[0]) / 1e6; s = st[1]; st = None
        t0 = t0 or t
        if ms < mn or (post and (s.get("hasDepth") != "false" or s.get("attachment_count") != "1")):
            continue
        print(f"{(t - t0) / 1e6:8.1f} {ms:7.2f}ms {s.get('width')}x{s.get('height')} att={s.get('attachment_count')} depth={s.get('hasDepth')} draws={a.get('drawCount')}")
