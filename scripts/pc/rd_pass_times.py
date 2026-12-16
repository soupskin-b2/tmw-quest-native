#!/usr/bin/env python3
"""Join a RenderDoc structure dump (capture_structure.json) with per-event GPU durations (timings.json) into a pass
timeline: consecutive draws/dispatches with the same outputs + depth are one pass.

    python scripts/pc/rd_pass_times.py captures/pc/<tag> [min_ms=0.05]
"""
import json, sys, collections
from pathlib import Path

d = Path(sys.argv[1]); mn = float(sys.argv[2]) if len(sys.argv) > 2 else 0.05
S = json.loads((d / "capture_structure.json").read_text())
Tm = {int(k): v * 1000 for k, v in json.loads((d / "timings.json").read_text())["timings"].items()}
T = {t["id"]: t for t in S["textures"]}
def tx(i):
    t = T.get(i); return f"{i}:{t['fmt'].replace('_UNORM','').replace('_TYPELESS','~')}:{t['w']}x{t['h']}" if t else str(i)
groups = []
for a in S["actions"]:
    if not (a["flags"] & 0x6):
        continue
    kind = "CS" if a["flags"] & 0x4 else "DR"
    outs = tuple(a["outs"]) + tuple(x for x in a.get("rw", []) if x in T)
    key = (kind, outs, a["dsv"])
    ms = Tm.get(a["eid"], 0.0)
    sh = a.get("sh", {}).get("cs") or a.get("sh", {}).get("ps")
    if groups and groups[-1]["key"] == key:
        g = groups[-1]; g["last"] = a["eid"]; g["n"] += 1; g["ms"] += ms; g["sh"][sh] += ms
        g["top"].append((ms, a["eid"], sh))
    else:
        groups.append({"key": key, "first": a["eid"], "last": a["eid"], "n": 1, "ms": ms,
                       "sh": collections.Counter({sh: ms}), "top": [(ms, a["eid"], sh)]})
tot = sum(g["ms"] for g in groups)
print(f"total GPU {tot:.2f} ms over {sum(g['n'] for g in groups)} draws/dispatches, {len(groups)} passes")
for g in groups:
    if g["ms"] < mn:
        continue
    kind, outs, dsv = g["key"]
    o = " ".join(tx(x) for x in outs) + (f" ds={tx(dsv)}" if dsv else "")
    top = sorted(g["top"], reverse=True)[:3]
    tops = " ".join(f"e{e}:{m:.2f}(sh{s})" for m, e, s in top)
    print(f"{g['first']:6d}-{g['last']:<6d} x{g['n']:<4d} {kind} {g['ms']:7.2f}ms {100*g['ms']/tot:5.1f}%  {o}  | {tops}")
