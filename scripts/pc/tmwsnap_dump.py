#!/usr/bin/env python3
"""Read a .tmwsnap blob (hybrid/contract/tmw_contract.h) and print a summary (or JSON-ish dump with --json).

    python scripts/pc/tmwsnap_dump.py <file.tmwsnap> [--json out.json]
"""
import json, struct, sys, zlib
from collections import Counter

HDR = "<IIIIQQddfIII"   # TmwFrameHeader (64)
SEC = "<IIII"
SEC_NAMES = {1: "views", 2: "assets", 3: "spawn", 4: "despawn", 5: "transforms", 6: "skels", 7: "mids", 8: "mpcs",
             9: "custom_prim", 10: "lights", 11: "env", 12: "fx", 13: "fx_gpu", 14: "decals", 15: "captures",
             16: "widgets", 17: "ism", 18: "mat_slots", 19: "levels", 20: "haptics"}
KINDS = {1: "static", 2: "skel", 3: "ism", 4: "light", 5: "niagara", 6: "decal", 7: "capture", 8: "widget3d", 9: "cascade"}
ASSET_KINDS = {1: "SM", 2: "SK", 3: "MAT", 4: "TEX", 5: "NIA", 6: "MPC", 7: "RT", 8: "FONT", 9: "NAME", 10: "CLASS", 11: "SKEL", 12: "CASC"}


def parse(path):
    b = open(path, "rb").read()
    magic, ver, flags, nsec, frame_id, gframe, wt, rt, dt, total, crc, pad = struct.unpack_from(HDR, b, 0)
    assert magic == 0x53574D54, hex(magic)
    secs = {}
    for i in range(nsec):
        t, cnt, off, sz = struct.unpack_from(SEC, b, 64 + 16 * i)
        secs.setdefault(t, []).append((cnt, off, sz))
    out = {"header": dict(version=ver, flags=flags, frame_id=frame_id, ue_frame_counter=gframe, world_time_s=wt,
                          real_time_s=rt, delta_time_s=dt, total_bytes=total, crc32=crc), "sections": {}}
    if crc:
        calc = zlib.crc32(b[64:]) & 0xFFFFFFFF
        out["header"]["crc_ok"] = (calc == crc)
    s = {}
    # assets
    names = {}
    if 2 in secs:
        for cnt, off, sz in secs[2]:
            p = off; end = off + sz
            while p < end:
                aid, kind, ln = struct.unpack_from("<IHH", b, p); p += 8
                names[aid] = (ASSET_KINDS.get(kind, kind), b[p:p + ln].decode("utf-8", "replace"))
                p += ln; p = (p + 7) & ~7
    assets = names
    if 1 in secs:
        cnt, off, sz = secs[1][0]
        v = dict(zip(("pos0", "quat0", "fov0", "near"), (
            struct.unpack_from("<3d", b, off), struct.unpack_from("<4f", b, off + 24), struct.unpack_from("<4f", b, off + 40), struct.unpack_from("<f", b, off + 56))))
        tp = off + 144
        v["origin_pos"] = struct.unpack_from("<3d", b, tp); v["origin_quat"] = struct.unpack_from("<4f", b, tp + 24)
        v["world_to_meters"] = struct.unpack_from("<f", b, tp + 40)[0]
        tp = off + 192
        v["fade"] = struct.unpack_from("<4f", b, tp); v["viewport"] = struct.unpack_from("<II", b, tp + 16); v["flags"] = struct.unpack_from("<I", b, tp + 24)[0]
        s["views"] = v
    if 3 in secs:
        cnt, off, sz = secs[3][0]; p = off; comps = []
        while p + 40 <= off + sz:
            eid, parent, primary, leader, path_id, cls_id, acls_id, kind, nmat, sfl, skel = struct.unpack_from("<7IHHII", b, p); p += 40
            mats = list(struct.unpack_from("<%dI" % nmat, b, p)) if nmat else []; p += 4 * nmat; p = (p + 7) & ~7
            comps.append(dict(id=eid, kind=KINDS.get(kind, kind), path=assets.get(path_id, ("", ""))[1], cls=assets.get(cls_id, ("", ""))[1],
                              acls=assets.get(acls_id, ("", ""))[1], primary=assets.get(primary, ("", ""))[1], mats=[assets.get(m, ("", ""))[1] for m in mats],
                              flags=sfl, skel_asset=assets.get(skel, ("", ""))[1]))
        s["components"] = comps
    if 5 in secs:
        cnt, off, sz = secs[5][0]; trs = {}
        for i in range(cnt):
            eid, df, px, py, pz, qx, qy, qz, qw, sx, sy, szz, br = struct.unpack_from("<IIddd4f3ff", b, off + i * 64)
            trs[eid] = dict(pos=(px, py, pz), quat=(qx, qy, qz, qw), scale=(sx, sy, szz), dyn=df)
        s["transforms"] = trs
    if 10 in secs:
        cnt, off, sz = secs[10][0]; lights = []
        for i in range(cnt):
            eid, fl, r, g, bl, inten, atten, ic, oc, sr, sl, rh, temp, ind, p1, p2 = struct.unpack_from("<II3f9f2f", b, off + i * 64)
            lights.append(dict(entity_id=eid, flags=fl, type=fl & 3, color=(r, g, bl), intensity=inten) if False else dict(entity_id=eid, flags=fl, type=fl & 3, color=(r, g, bl), intensity=inten))
        s["lights"] = lights
    if 6 in secs:
        cnt, off, sz = secs[6][0]
        s["skeletons"] = cnt
    if 7 in secs:
        cnt, off, sz = secs[7][0]
        s["mids"] = cnt
    if 12 in secs:
        cnt, off, sz = secs[12][0]
        s["fx"] = cnt
    if 16 in secs:
        cnt, off, sz = secs[16][0]
        s["widgets"] = cnt
    if 19 in secs:
        cnt, off, sz = secs[19][0]; lv = []
        for i in range(cnt):
            nid, fl = struct.unpack_from("<II", b, off + i * 8); lv.append((assets.get(nid, ("", ""))[1], fl))
        s["levels"] = lv
    if 11 in secs:
        cnt, off, sz = secs[11][0]; p = off; env = []
        end = off + sz
        while p + 16 <= end:
            eid, cls_id, np_, _ = struct.unpack_from("<4I", b, p); p += 16
            props = {}
            for _k in range(np_):
                nid, vt, _pd, v0, v1, v2, v3 = struct.unpack_from("<IHH4f", b, p); p += 24
                props[assets.get(nid, ("", ""))[1]] = (vt, v0, v1, v2, v3)
            env.append(dict(entity_id=eid, cls=assets.get(cls_id, ("", ""))[1], props=props))
        s["env"] = env
    if 17 in secs:
        cnt, off, sz = secs[17][0]; p = off; n = 0
        for i in range(cnt):
            eid, k = struct.unpack_from("<II", b, p); p += 8 + k * 56; n += k
        s["ism_instances"] = n
    out["sections"] = s
    out["section_sizes"] = {SEC_NAMES.get(t, t): sum(x[2] for x in v) for t, v in secs.items()}
    out["counts"] = {SEC_NAMES.get(t, t): sum(x[0] for x in v) for t, v in secs.items()}
    s["assets"] = assets
    return out


def main():
    path = sys.argv[1]
    d = parse(path)
    print("header:", d["header"])
    print("counts:", d["counts"])
    print("sizes:", d["section_sizes"])
    s = d["sections"]
    if "views" in s: print("views:", {k: (tuple(round(x, 3) for x in v) if isinstance(v, tuple) else v) for k, v in s["views"].items()})
    if "components" in s:
        print("components:", len(s["components"]), "kinds:", dict(Counter(c["kind"] for c in s["components"])))
        for c in s["components"][:3]: print("   ", c)
    if "lights" in s:
        l = s["lights"][0]; print("light0:", {k: (tuple(round(x, 3) for x in v) if isinstance(v, tuple) else v) for k, v in l.items()})
    if "levels" in s: print("levels:", s["levels"][:6])
    if "env" in s:
        for e in s["env"][:4]: print("env:", e["cls"], e["entity_id"], "props", len(e["props"]), list(e["props"])[:4])
    if len(sys.argv) > 2 and sys.argv[2] == "--json":
        json.dump({k: v for k, v in d.items() if k != "sections"}, open(sys.argv[3], "w"))


if __name__ == "__main__":
    main()
