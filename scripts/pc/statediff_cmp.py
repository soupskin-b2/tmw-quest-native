#!/usr/bin/env python3
"""Compare statediff.py runs: python scripts/pc/statediff_cmp.py <ref tag> <tag> [<tag> ...]
Per run: which scene components / MIDs / skinned poses / FX change between the two dumps (= live), and against the
reference run: components present / missing, live in the reference but frozen here, FX active state.
Skinned summary per run: tick option histogram, recently-rendered count, LastRenderTime advancing, pose arrays.
Actor names are normalised (runtime-spawned actors get different _C_<n> suffixes per run)."""
import json, re, sys
from pathlib import Path
from collections import Counter

ROOT = Path(__file__).resolve().parents[2] / "captures" / "pc" / "statediff"
norm = lambda s: re.sub(r"_\d{6,}", "_#", re.sub(r"_C_\d{6,}", "_C_#", s or ""))


def load(tag):
    a = json.loads((ROOT / tag / "scene_a.json").read_text(encoding="utf-8"))
    b = json.loads((ROOT / tag / "scene_b.json").read_text(encoding="utf-8"))
    res = json.loads((ROOT / tag / "result.json").read_text(encoding="utf-8"))
    key = lambda c: (c["level"], norm(c["actor"]), norm(c["comp"]))
    ca = {key(c): c for c in a["components"]}; cb = {key(c): c for c in b["components"]}
    js = lambda x: json.dumps(x, sort_keys=True, default=str)
    live = {k for k in ca if k in cb and js(ca[k]) != js(cb[k])}
    mids = {norm(k) for k in a["mids"] if k in b["mids"] and js(a["mids"][k]) != js(b["mids"][k])}
    sk = {}
    for k, v in a["extra"]["skinned"].items():
        w = b["extra"]["skinned"].get(k, {})
        pa = {(o, n): h for o, n, h in (v.get("pose") or [])}; pb = {(o, n): h for o, n, h in (w.get("pose") or [])}
        la, lb = v.get("LastRenderTime"), w.get("LastRenderTime")
        sk[norm(k)] = {"tick_opt": v.get("VisibilityBasedAnimTickOption"),
                       "recently_rendered": v.get("bRecentlyRendered"), "recent_b": w.get("bRecentlyRendered"),
                       "lrt": la, "lrt_b": lb, "lrt_moves": (la != lb),
                       "arrays": len(pa), "arrays_changing": sum(1 for x in pa if x in pb and pa[x] != pb[x]),
                       "has_pose": bool(pa)}
    fx = {norm(k): (v.get("bIsActive"), b["extra"]["fx"].get(k, {}).get("bIsActive")) for k, v in a["extra"]["fx"].items()}
    return dict(res=res, comps=set(ca), live=live, mids=(len(a["mids"]), mids), skinned=sk, fx=fx,
                widgets=len(a["extra"]["widgets"]), ca=ca, cb=cb)


tags = sys.argv[1:]
R = {t: load(t) for t in tags}
ref = R[tags[0]]
for t in tags:
    r = R[t]; s = r["res"]; sk = r["skinned"]
    tt = s.get("top_threads", [])
    print(f"== {t}: mode {s['mode']}, scene {s.get('scene')}, maxfps {s.get('maxfps')}, GPU {s.get('gpu_util_pct')}%, CPU {s.get('cpu_cores')} cores, "
          f"RSS {s.get('rss_mb')} MB, threads {[x['pct'] for x in tt[:6]] if tt else s.get('top_threads_pct', [])[:4]}")
    print(f"   components {len(r['comps'])}, live {len(r['live'])}; MIDs {r['mids'][0]}, live {len(r['mids'][1])}; widgets {r['widgets']}")
    print(f"   FX active {sum(1 for v in r['fx'].values() if v[0])}/{len(r['fx'])} (at dump B: {sum(1 for v in r['fx'].values() if v[1])}/{len(r['fx'])})")
    ticks = Counter(v["tick_opt"] for v in sk.values())
    recent = sum(1 for v in sk.values() if v["recently_rendered"])
    lrt_moves = sum(1 for v in sk.values() if v["lrt_moves"])
    has_pose = sum(1 for v in sk.values() if v["has_pose"])
    chg = sum(v["arrays_changing"] for v in sk.values())
    print(f"   skinned {len(sk)}: tick_opt {dict(sorted(ticks.items(), key=lambda kv: str(kv[0])))}, recently rendered {recent}, "
          f"LRT moving {lrt_moves}, with pose arrays {has_pose}, pose arrays changing {chg}")
    for k, v in sk.items():
        if v["arrays_changing"] or v["recently_rendered"] or v["recent_b"] or v["arrays"] > 3:
            print(f"   skinned {k.split('.')[-2]}.{k.split('.')[-1]}: tick_opt {v['tick_opt']} recent {v['recently_rendered']}/{v['recent_b']} "
                  f"LRT {v['lrt']}->{v['lrt_b']} arrays {v['arrays']} changing {v['arrays_changing']}")
    if t != tags[0]:
        miss = ref["comps"] - r["comps"]; extra = r["comps"] - ref["comps"]
        frozen = ref["live"] - r["live"]; newlive = r["live"] - ref["live"]
        print(f"   vs {tags[0]}: missing {len(miss)}, extra {len(extra)}, live there but frozen here {len(frozen)}, "
              f"live only here {len(newlive)}, MIDs live there not here {len(ref['mids'][1] - r['mids'][1])}")
        for k in sorted(frozen)[:12]:
            print(f"      frozen: {k[1]}.{k[2]} ({ref['ca'][k]['class']})")
        for k in sorted(miss)[:8]:
            print(f"      missing: {k[1]}.{k[2]}")
        for k in sorted(extra)[:8]:
            print(f"      extra: {k[1]}.{k[2]}")
        fxd = {k: v for k, v in ref["fx"].items() if r["fx"].get(k) != v}
        for k, v in list(fxd.items())[:12]:
            print(f"      FX {k.split('.')[-2]}.{k.split('.')[-1]}: {v[0]} -> {r['fx'].get(k, (None,))[0]}")
        # skinned pose state differences
        diffs = 0
        for k, v in ref["skinned"].items():
            w = r["skinned"].get(k)
            if not w: continue
            if v["arrays_changing"] and not w["arrays_changing"]:
                diffs += 1
                if diffs <= 10:
                    print(f"      pose live there, frozen here: {k.split('.')[-2]}.{k.split('.')[-1]} (tick_opt {w['tick_opt']}, recent {w['recently_rendered']})")
        if diffs > 10: print(f"      ... {diffs - 10} more pose-live-frozen")
