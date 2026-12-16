#!/usr/bin/env python3
"""Parse Turnip IR3_SHADER_DEBUG=disasm output (logcat -v raw) into per-shader stats.

    python scripts/ir3_stats.py logcat.txt [--stage FRAG] [--min-cat5 N] [--max-cat5 N] [--dump ID]
Each shader: id, instr, nops, full regs, cat5 (texture ops), branches, (ss)/(sy) syncs, loops, max_waves.
--dump ID prints that shader's disassembly block."""
import re, sys, argparse

ap = argparse.ArgumentParser()
ap.add_argument("log"); ap.add_argument("--stage", default="FRAG")
ap.add_argument("--min-cat5", type=int, default=0); ap.add_argument("--max-cat5", type=int, default=10**6)
ap.add_argument("--dump"); ap.add_argument("--sort", default="instr")
a = ap.parse_args()
lines = open(a.log, encoding="utf-8", errors="replace").read().splitlines()
progs = []; start = 0
for i, ln in enumerate(lines):
    m = re.match(r"; (\w+) prog (\d+/\d+): (\d+) instr, (\d+) nops", ln)
    if m:
        st, pid, ins, nops = m.group(1), m.group(2), int(m.group(3)), int(m.group(4))
        blk = lines[i:i + 8]
        def g(pat, default=0):
            for b in blk:
                mm = re.search(pat, b)
                if mm:
                    return int(mm.group(1))
            return default
        # disassembly is the block before the stats, back to the previous stats/preamble
        body = lines[start:i]
        progs.append({"stage": st, "id": pid, "instr": ins, "nops": nops,
                      "full": g(r"(\d+) full"), "half": g(r"(\d+) half,"), "cat5": g(r"(\d+) cat5"),
                      "ss": g(r"(\d+) \(ss\)"), "sy": g(r"(\d+) \(sy\)"), "loops": g(r"(\d+) loops"),
                      "waves": g(r"(\d+) max_waves"), "br": sum(1 for b in body if re.search(r"\b(br|brac|bany|ball|jump)\b", b)),
                      "line": i + 1, "body": (start, i)})
    if ln.startswith("; pos:") or re.match(r"; \d+ preamble-instr", ln):
        start = i + 1
if a.dump:
    for p in progs:
        if p["id"] == a.dump and p["stage"] == a.stage:
            s, e = p["body"]; print("\n".join(lines[s:e + 8])); break
    sys.exit()
sel = [p for p in progs if p["stage"] == a.stage and a.min_cat5 <= p["cat5"] <= a.max_cat5]
sel.sort(key=lambda p: -p[a.sort])
print(f"{len(progs)} shaders, {len(sel)} {a.stage} selected")
print(f"{'id':>9} {'instr':>6} {'nops':>5} {'full':>4} {'half':>4} {'cat5':>4} {'br':>4} {'ss':>4} {'sy':>4} {'loops':>5} {'waves':>5}  line")
for p in sel[:int(__import__("os").environ.get("IR3_TOP", "40"))]:
    print(f"{p['id']:>9} {p['instr']:6d} {p['nops']:5d} {p['full']:4d} {p['half']:4d} {p['cat5']:4d} {p['br']:4d} {p['ss']:4d} {p['sy']:4d} {p['loops']:5d} {p['waves']:5d}  {p['line']}")
