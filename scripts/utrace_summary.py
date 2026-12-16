#!/usr/bin/env python3
"""Summarize a Turnip u_trace CSV (MESA_GPU_TRACES=print_csv).

usage: utrace_summary.py trace.csv [window_s=8] [top=25]
Uses the last window_s seconds of GPU time. Pairs start_X/end_X per (ctx, X) in order,
groups render passes by shape (WxH, attachments, depth, msaa, tiled/sysmem), prints the
total GPU ms per second and per frame (frames estimated by swapchain-sized single-draw passes)."""
import sys, re, collections

path = sys.argv[1]; win = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
top = int(sys.argv[3]) if len(sys.argv) > 3 else 25
rows = []
for ln in open(path, encoding="utf-8", errors="replace"):
    p = ln.rstrip("\n").split(",", 4)
    if len(p) < 4 or not p[2].isdigit():
        continue
    args = {}
    for m in re.finditer(r"(\w+)=([^,]*)", p[4] if len(p) > 4 else ""):
        args[m.group(1)] = m.group(2).strip()
    rows.append((int(p[2]), p[3], args))
t_end = max(r[0] for r in rows); t0 = t_end - win * 1e9
open_ = collections.defaultdict(list); spans = []
for t, ev, a in rows:
    if ev.startswith("start_"):
        open_[(a.get("ctx"), ev[6:])].append((t, a))
    elif ev.startswith("end_"):
        st = open_[(a.get("ctx"), ev[4:])]
        if st:
            ts, sa = st.pop(0)
            if ts >= t0:
                spans.append((ev[4:], ts, t, {**sa, **a}))
tot = collections.Counter(); cnt = collections.Counter(); draws = collections.Counter()
for kind, ts, te, a in spans:
    if kind == "render_pass":
        key = "RP %sx%s att=%s depth=%s ms=%s %s" % (a.get("width"), a.get("height"), a.get("attachment_count"),
              a.get("hasDepth"), a.get("maxSamples"), "GMEM" if a.get("tiledRender") == "true" else "SYSMEM")
        draws[key] += int(a.get("drawCount", 0) or 0)
    elif kind in ("cmd_buffer", "draw_ib_sysmem", "draw_ib_gmem", "gmem_load", "gmem_store", "sysmem_clear", "gmem_clear", "binning_ib"):
        continue  # nested inside cmd buffers / render passes
    else:
        key = kind
    tot[key] += te - ts; cnt[key] += 1
span_s = win
present = [s for s in spans if s[0] == "render_pass" and s[3].get("drawCount") == "1"
           and s[3].get("attachment_count") == "1" and s[3].get("hasDepth") == "false"
           and s[3].get("tiledRender") == "false" and int(s[3].get("width", 0)) >= 1280]
cb = [s for s in spans if s[0] == "cmd_buffer"]
busy_ms = sum(te - ts for k, ts, te, a in spans if k == "cmd_buffer") / 1e6
gpu_all = sum(tot.values()) / 1e6
nfr = max(1, len(present))
print(f"window {span_s:.1f}s  frames~{len(present)} ({len(present)/span_s:.2f}/s)  cmdbufs {len(cb)}  "
      f"cmdbuf GPU {busy_ms/span_s:.0f} ms/s  top-level GPU {gpu_all/span_s:.0f} ms/s  = {gpu_all/nfr:.1f} ms/frame")
print(f"{'ms/frame':>9} {'%':>5} {'n/frame':>8} {'draws/fr':>8}  pass")
for k, v in tot.most_common(top):
    print(f"{v/1e6/nfr:9.2f} {100*v/1e6/gpu_all:5.1f} {cnt[k]/nfr:8.1f} {draws[k]/nfr:8.0f}  {k}")
reasons = collections.Counter(a.get("forceRenderModeReason", "") for k, ts, te, a in spans if k == "render_pass" and a.get("tiledRender") == "false")
print("sysmem reasons:", dict(reasons.most_common(6)))
