#!/usr/bin/env python3
"""fexprof.py <captures/fexprof/tag> [--exe path] [--top N]
Maps simpleperf samples (report-sample text) of the game under FEX to:
  * JIT'd guest code -> module + RVA via FEX's perf map (FEX_BLOCKJITNAMING=1), then x64 function via the
    exe's .pdata (RUNTIME_FUNCTION table, chained unwind entries folded into their parent);
  * native host code (Wine ARM64EC DLLs, FEX, libc, Turnip, ...) -> the DSO simpleperf reports.
Writes <dir>/functions.tsv (thread group, function RVA, samples) and prints per-thread summaries."""
import bisect, collections, os, re, struct, sys

EXE_DEFAULT = "C:/Users/sussy/Documents/.GAMES/The-Midnight-Walk/The Midnight Walk/TheMidnightWalk/Binaries/Win64/TheMidnightWalk-Win64-Shipping.exe"


def pdata(path):
    """[(begin_rva, end_rva)] for the exe's functions; chained entries merged into the primary function."""
    f = open(path, "rb"); d = f.read(4096)
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]; optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    exc_rva, exc_size = struct.unpack_from("<II", d, opt + 112 + 3 * 8)
    secs = []
    for i in range(nsec):
        o = opt + optsz + 40 * i
        vsz, va, rsz, raw = struct.unpack_from("<IIII", d, o + 8)
        secs.append((va, max(vsz, rsz), raw, d[o:o + 8].rstrip(b"\0").decode()))
    def off(rva):
        for va, sz, raw, _ in secs:
            if va <= rva < va + sz: return raw + rva - va
        raise ValueError(hex(rva))
    f.seek(off(exc_rva)); tab = f.read(exc_size)
    ents = [struct.unpack_from("<III", tab, i) for i in range(0, len(tab) - 11, 12)]
    # chained unwind info: flags & 4 (UNW_FLAG_CHAININFO); the parent RUNTIME_FUNCTION follows the codes
    funcs = {}
    def unwind(u):
        f.seek(off(u)); h = f.read(4)
        flags = h[0] >> 3; n = h[2]
        if flags & 4:
            f.seek(off(u) + 4 + 2 * (n + (n & 1)))
            return struct.unpack("<III", f.read(12))
        return None
    parent_of = {}
    for b, e, u in ents:
        p = unwind(u & ~1) if not (u & 1) else None
        root = b
        seen = 0
        while p is not None and seen < 8:
            root = p[0]; p = unwind(p[2] & ~1) if not (p[2] & 1) else None; seen += 1
        parent_of[b] = root
        lo, hi = funcs.get(root, (root, root))
        funcs[root] = (min(lo, b), max(hi, e))
    ranges = sorted((b, e, root) for b, e, _ in ents for root in [parent_of[b]])
    return ranges, secs


def load_map(path):
    """perf map lines '<0xhost> <hexsize> <name>' -> sorted starts, entries (later lines win on overlap)."""
    ents = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        p = line.rstrip("\n").split(" ", 2)
        if len(p) < 3: continue
        try: a = int(p[0], 16); s = int(p[1], 16)
        except ValueError: continue
        ents[a] = (s, p[2])
    starts = sorted(ents)
    return starts, ents


NAME_RE = re.compile(r"^(.*)\+0x([0-9a-fA-F]+) \(")
JIT_RE = re.compile(r"^JIT_0x([0-9a-fA-F]+)_")


def parse_samples(path):
    """Yield (tid, thread_name, ip, file, symbol) for the leaf frame of each sample (report-sample text)."""
    cur = {}; in_chain = False
    for line in open(path, encoding="utf-8", errors="replace"):
        s = line.strip()
        if s == "sample:":
            if cur: yield cur
            cur = {}; in_chain = False; continue
        if s == "callchain:": in_chain = True; continue
        if ":" not in s: continue
        k, v = s.split(":", 1); k = k.strip(); v = v.strip()
        if in_chain and k in cur: continue  # leaf only
        cur[k] = v
    if cur: yield cur


def walk_code(d):
    """FEX JIT blocks from dumped code buffers (<dir>/code/<hexbase>.bin). Block layout (FEXCore JIT.cpp):
    [u32 OffsetToBlockTail][code][align 8][JITCodeTail: u64 Size, u64 RIP, u64 GuestSize, u32 NumRIP,
    u32 OffsetToRIPEntries, u32 futex, u8 SingleInst, pad][RIP entries][align 16]; Size covers all of it and
    blocks are 16-byte aligned and packed. Returns sorted [(host_start, size, guest_rip)]. Unparseable spans
    are skipped 16 bytes at a time (resync)."""
    blocks = []; stats = collections.Counter()
    cd = os.path.join(d, "code")
    if not os.path.isdir(cd): return blocks, stats
    for fn in sorted(os.listdir(cd)):
        if not fn.endswith(".bin"): continue
        base = int(fn[:-4], 16); buf = open(os.path.join(cd, fn), "rb").read(); n = len(buf); p = 0
        while p + 48 <= n:
            off = struct.unpack_from("<I", buf, p)[0]
            ok = False
            if 8 <= off < 1 << 22 and off % 8 == 0 and p + off + 48 <= n:
                size, rip, gsize, nrip, offrip = struct.unpack_from("<QQQII", buf, p + off)
                if size % 16 == 0 and off + 40 <= size < 1 << 22 and p + size <= n and 0 < gsize < 1 << 16 \
                        and 0x10000 <= rip < 1 << 47 and offrip == 40 and nrip < 1 << 16:
                    ok = True
            if ok:
                blocks.append((base + p, size, rip)); stats["blocks"] += 1; p += size
            else:
                if buf[p:p + 16] == b"\0" * 16: stats["zero16"] += 1
                else: stats["skip16"] += 1
                p += 16
    blocks.sort()
    return blocks, stats


def load_modules(d):
    """PE images mapped in the game (from /proc/pid/maps): [(base, end, basename)] for guest RIP -> module."""
    mods = {}
    for l in open(os.path.join(d, "maps.txt"), encoding="utf-8", errors="replace"):
        p = l.split(None, 5)
        if len(p) < 6: continue
        path = p[5].strip()
        if not path.lower().endswith((".exe", ".dll")): continue
        a, b = (int(x, 16) for x in p[0].split("-")); off = int(p[2], 16)
        base = a - off
        lo, hi = mods.get(path, (base, b))
        mods[path] = (min(lo, base), max(hi, b))
    return sorted((lo, hi, os.path.basename(path)) for path, (lo, hi) in mods.items())


def category(k):
    if k.startswith("exe:"): return "game code (FEX)"
    if "libarm64ecfex" in k or k.startswith("anon:") or k.startswith("fex:"): return "FEX runtime"
    if "d3d11.dll" in k or "dxgi.dll" in k: return "DXVK"
    if "freedreno" in k or "winevulkan" in k: return "Vulkan driver"
    if any(s in k for s in ("getrusage", "clock_gettime", "sched_yield", "NtYield")): return "timing/yield"
    if any(s in k for s in ("ntdll.dll", "kernel32.dll", "kernelbase.dll", "ucrtbase.dll", "win32u.dll", "user32.dll")): return "Wine PE DLLs"
    if any(s in k for s in ("ntdll.so", "win32u.so", "libc.so", "[vdso]")): return "Wine unix + libc"
    return "other"


def main():
    d = sys.argv[1]; exe = EXE_DEFAULT; top = 40
    a = sys.argv[2:]
    if "--exe" in a: exe = a[a.index("--exe") + 1]
    if "--top" in a: top = int(a[a.index("--top") + 1])
    exe_name = os.path.basename(exe).lower()
    ranges, secs = pdata(exe); rstarts = [r[0] for r in ranges]
    blocks, wstats = walk_code(d); bstarts = [b[0] for b in blocks]
    mods = load_modules(d); mstarts = [m[0] for m in mods]
    exe_mod = [m for m in mods if m[2].lower() == exe_name]
    exe_lo = exe_mod[0][0] if exe_mod else None
    have_map = os.path.exists(os.path.join(d, "perf.map"))
    starts, ents = load_map(os.path.join(d, "perf.map")) if have_map else ([], {})
    print(f"exe .pdata {len(ranges)} entries; code walk {dict(wstats)}; perf map {len(ents)} entries; "
          f"exe base {exe_lo:#x}" if exe_lo else "exe not in maps")
    # cross-check walker vs perf map: same host start (map may point 4 bytes in, past the header)
    if ents and blocks and exe_lo:
        agree = disagree = 0
        for hs, sz, rip in blocks[::50]:
            for h in (hs, hs + 4):
                e = ents.get(h)
                if e:
                    m = NAME_RE.match(e[1])
                    if m and m.group(1).lower().endswith(exe_name):
                        if exe_lo + int(m.group(2), 16) == rip: agree += 1
                        else: disagree += 1
                    break
        print(f"walker vs perf map (1/50 of blocks): {agree} agree, {disagree} disagree")
    pid = open(os.path.join(d, "pid")).read().strip() if os.path.exists(os.path.join(d, "pid")) else ""

    def guest_key(rip):
        j = bisect.bisect_right(mstarts, rip) - 1
        if j < 0 or rip >= mods[j][1]: return "guest:?", f"anon+{rip & ~0xFFFF:#x}"
        lo, hi, name = mods[j]; rva = rip - lo
        if name.lower() == exe_name:
            k = bisect.bisect_right(rstarts, rva) - 1
            fn = ranges[k][2] if k >= 0 and rva < ranges[k][1] else rva & ~0xF
            return "guest:exe", f"exe:{fn:#x}"
        return "guest:" + name, f"{name}+{rva & ~0xFFF:#x}"

    per_thread = collections.Counter(); kinds = collections.defaultdict(collections.Counter)
    funcs = collections.defaultdict(collections.Counter); fn_all = collections.Counter(); n = 0
    for smp in parse_samples(os.path.join(d, "samples.txt")):
        if "thread_id" not in smp: continue
        tname = smp.get("thread_name", "?")
        if smp["thread_id"] == pid: tname = "GameThread"
        tg = re.sub(r"[\d_ ]+$", "", tname) or tname
        n += 1; per_thread[tg] += 1
        try: ip = int(smp.get("vaddr_in_file", "0"), 16)
        except ValueError: ip = 0
        fname = smp.get("file", "?"); sym = smp.get("symbol", "?")
        if fname == "unknown" or fname.startswith("[anon") or fname.startswith("//anon"):
            i = bisect.bisect_right(bstarts, ip) - 1
            if i >= 0 and ip < blocks[i][0] + blocks[i][1]:
                kind, key = guest_key(blocks[i][2])
            else:
                i = bisect.bisect_right(starts, ip) - 1
                if i >= 0 and ip < starts[i] + ents[starts[i]][0]:
                    kind, key = "jit:fex", "fex:" + ents[starts[i]][1].split()[0][:30]
                else:
                    # Wine maps ARM64EC/aarch64 PE .text as anonymous r-x pages inside the image's span:
                    # native host code of that DLL (offset from its image base)
                    j = bisect.bisect_right(mstarts, ip) - 1
                    if j >= 0 and ip < mods[j][1] and mods[j][2].lower() != exe_name:
                        kind, key = "host:" + mods[j][2], f"host:{mods[j][2]}+{(ip - mods[j][0]) & ~0xFF:#x}"
                    else:
                        kind, key = "jit:unresolved", f"anon:{ip >> 20:#x}MB"
        else:
            b = os.path.basename(fname); kind = "host:" + b; key = f"host:{b}:{sym[:70]}"
        kinds[tg][kind] += 1; funcs[tg][key] += 1; fn_all[key] += 1
    out = open(os.path.join(d, "functions.tsv"), "w")
    print(f"{n} samples")
    for tg, c in per_thread.most_common():
        print(f"\n== {tg}: {c} samples ({100 * c / n:.1f}%)")
        for k, v in kinds[tg].most_common(8): print(f"   {100 * v / c:5.1f}%  {k}")
        for k, v in funcs[tg].most_common(top if c > n * 0.05 else 5):
            print(f"      {100 * v / c:5.1f}%  {k}")
        for k, v in funcs[tg].items(): out.write(f"{tg}\t{k}\t{v}\n")
    print("\n== hottest, all threads")
    for k, v in fn_all.most_common(top): print(f"   {100 * v / n:5.2f}%  {k}")
    # coarse categories per thread; ms/frame = samples / (secs * 1000 Hz) * frame_ms
    secs = 15.0
    if "--secs" in a: secs = float(a[a.index("--secs") + 1])
    print(f"\n== categories (cores = samples / {secs:.0f} s / 1000 Hz)")
    cats = collections.defaultdict(collections.Counter)
    for tg, fc in funcs.items():
        for k, v in fc.items(): cats[tg][category(k)] += v
    for tg, c in per_thread.most_common(8):
        print(f"   {tg:18s} {c / secs / 1000:5.2f} cores | " + " | ".join(f"{x} {100 * v / c:.0f}%" for x, v in cats[tg].most_common(7)))


if __name__ == "__main__":
    main()
