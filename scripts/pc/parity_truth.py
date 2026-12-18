#!/usr/bin/env python3
"""Per-component parity checks, L1 (reference/PARITY_FRAMEWORK.md v0.2 section 2): numeric comparison of two keyframe
.tmwsnap files from the same checkpoint (T1: PC truth tape vs Quest tape, or any two runs) -> report.json + report.md.

    python scripts/pc/parity_truth.py <truth.tmwsnap> <got.tmwsnap> [--tag TAG] [--out DIR] [--max-list 20]
    python scripts/pc/parity_truth.py --selftest

Tolerances are the ones in the framework table (cm for positions, degrees for angles, relative for scale/colour).
Exit code 1 if any section FAILs. Component ids (eids) differ between runs: items are matched by normalised object
path (`_C_<6+ digits>` -> `_C_#`, `_<6+ digits>` -> `_#`), relative transforms/lights by their parent component's path.
"""
import argparse, json, math, re, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tmwsnap_dump as T

TOL = {
    "pos_cm_p95": 0.01, "pos_cm_max": 0.1,
    "ang_deg_p95": 0.01, "ang_deg_max": 0.1,
    "scale_rel_p95": 1e-4, "scale_rel_max": 1e-3,
    "light_rel": 1e-3, "light_abs": 0.01,
    "view_pos_cm": 0.01, "view_ang_deg": 0.01,
    "env_abs": 0.01, "env_rel": 1e-3,
}


def norm_path(p: str) -> str:
    if not p:
        return ""
    p = re.sub(r"_C_\d{6,}", "_C_#", p)
    p = re.sub(r"_\d{6,}", "_#", p)
    return p


def p95(vals):
    if not vals:
        return 0.0
    s = sorted(vals)
    return s[min(len(s) - 1, int(0.95 * (len(s) - 1) + 0.5))]


def quat_angle_deg(a, b):
    a = (a[0], a[1], a[2], a[3]); b = (b[0], b[1], b[2], b[3])
    na = math.sqrt(sum(x * x for x in a)); nb = math.sqrt(sum(x * x for x in b))
    if na < 1e-12 or nb < 1e-12:
        return 0.0 if na < 1e-12 and nb < 1e-12 else 180.0
    d = abs(sum(x * y for x, y in zip(a, b))) / (na * nb)
    d = max(-1.0, min(1.0, d))
    return math.degrees(2.0 * math.acos(d))


def dist(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def _comp_maps(sec):
    """normalised path -> component dict (for duplicate paths: keep the first, note the rest)."""
    comps = sec.get("components", [])
    by_path, dup = {}, []
    for c in comps:
        np_ = norm_path(c["path"])
        if not np_:
            continue
        if np_ in by_path:
            dup.append(np_)
            continue
        by_path[np_] = c
    return by_path, dup


def check_pair(truth: dict, got: dict, max_list: int = 20) -> dict:
    ts, gs = truth["sections"], got["sections"]
    rows = []

    def add(layer, section, item, metric, tv, gv, err, tol, ok, note=""):
        rows.append(dict(layer=layer, section=section, item=item, metric=metric, truth=tv, got=gv,
                         err=round(float(err), 6), tol=tol, status="PASS" if ok else "FAIL", note=note))

    # ---- SEC_ENTITY_SPAWN (component set by normalised path)
    tc, tdup = _comp_maps(ts); gc, gdup = _comp_maps(gs)
    missing = sorted(set(tc) - set(gc)); extra = sorted(set(gc) - set(tc))
    if "components" in ts and "components" in gs:
        ok = not missing and not extra
        add("L1", "SEC_ENTITY_SPAWN", "*", "missing/extra", len(tc), len(gc), len(missing) + len(extra), 0, ok,
            "missing=%d extra=%d dup=%d/%d" % (len(missing), len(extra), len(tdup), len(gdup)))
        for p in missing[:max_list]:
            add("L1", "SEC_ENTITY_SPAWN", p, "missing", p, None, 1, 0, False, tc[p].get("kind", ""))
        for p in extra[:max_list]:
            add("L1", "SEC_ENTITY_SPAWN", p, "extra", None, p, 1, 0, False, gc[p].get("kind", ""))

    # component flags + kinds
    common = sorted(set(tc) & set(gc))
    if common:
        bad_flags = [p for p in common if tc[p].get("flags") != gc[p].get("flags")]
        bad_kind = [p for p in common if tc[p].get("kind") != gc[p].get("kind")]
        add("L1", "SEC_ENTITY_SPAWN", "*", "flags/kinds", len(common), len(common), len(bad_flags) + len(bad_kind), 0,
            not bad_flags and not bad_kind, "flags_diff=%d kind_diff=%d" % (len(bad_flags), len(bad_kind)))
        for p in bad_flags[:max_list]:
            add("L1", "SEC_ENTITY_SPAWN", p, "flags", tc[p].get("flags"), gc[p].get("flags"), 1, 0, False)

    # ---- SEC_TRANSFORMS (by component path)
    tt, gt = ts.get("transforms", {}), gs.get("transforms", {})
    if tt and gt:
        pos, ang, scl, worst = [], [], [], []
        for p in common:
            a = tt.get(tc[p]["id"]); b = gt.get(gc[p]["id"])
            if a is None or b is None:
                continue
            epos = dist(a["pos"], b["pos"]); eang = quat_angle_deg(a["quat"], b["quat"])
            es = max(abs(x - y) / max(1e-9, abs(y)) for x, y in zip(a["scale"], b["scale"]))
            pos.append(epos); ang.append(eang); scl.append(es)
            worst.append((max(epos / 0.1, eang / 0.1, es / 1e-3), p, epos, eang, es))
        if pos:
            add("L1", "SEC_TRANSFORMS", "*", "pos_cm p95/max", None, None, p95(pos), TOL["pos_cm_p95"],
                p95(pos) <= TOL["pos_cm_p95"] and max(pos) <= TOL["pos_cm_max"], "max=%.5g n=%d" % (max(pos), len(pos)))
            add("L1", "SEC_TRANSFORMS", "*", "angle_deg p95", None, None, p95(ang), TOL["ang_deg_p95"],
                p95(ang) <= TOL["ang_deg_p95"] and max(ang) <= TOL["ang_deg_max"], "max=%.5g" % max(ang))
            add("L1", "SEC_TRANSFORMS", "*", "scale_rel p95", None, None, p95(scl), TOL["scale_rel_p95"],
                p95(scl) <= TOL["scale_rel_p95"] and max(scl) <= TOL["scale_rel_max"], "max=%.5g" % max(scl))
            worst.sort(reverse=True)
            for w, p, epos, eang, es in worst[:max_list]:
                if w > 1.0:
                    add("L1", "SEC_TRANSFORMS", p, "worst", None, None, epos, TOL["pos_cm_max"], False,
                        "pos_cm=%.5g ang_deg=%.5g scale_rel=%.5g" % (epos, eang, es))
            tn = set(tt) - {tc[p]["id"] for p in common}; gn = set(gt) - {gc[p]["id"] for p in common}
            add("L1", "SEC_TRANSFORMS", "*", "unmatched", len(tt), len(gt), 0, 0, True,
                "transforms without a common path: truth=%d got=%d" % (len(tn), len(gn))) if (tn or gn) else None

    # ---- SEC_LIGHTS (by component path)
    tl, gl = ts.get("lights", []), gs.get("lights", [])
    if tl or gl:
        t_idp = {c["id"]: norm_path(c["path"]) for c in ts.get("components", [])}
        g_idp = {c["id"]: norm_path(c["path"]) for c in gs.get("components", [])}
        t_by = {t_idp[x["entity_id"]]: x for x in tl if x["entity_id"] in t_idp}
        g_by = {g_idp[x["entity_id"]]: x for x in gl if x["entity_id"] in g_idp}
        lmiss = sorted(set(t_by) - set(g_by)); lextra = sorted(set(g_by) - set(t_by))
        add("L1", "SEC_LIGHTS", "*", "missing/extra", len(t_by), len(g_by), len(lmiss) + len(lextra), 0,
            not lmiss and not lextra, "missing=%d extra=%d" % (len(lmiss), len(lextra)))
        cerr, ierr, fdiff = [], [], 0
        for p in sorted(set(t_by) & set(g_by)):
            a, b = t_by[p], g_by[p]
            if a.get("flags") != b.get("flags") or a.get("type") != b.get("type"):
                fdiff += 1
                add("L1", "SEC_LIGHTS", p, "flags", a.get("flags"), b.get("flags"), 1, 0, False, "type=%s/%s" % (a.get("type"), b.get("type")))
            for ca, cb in zip(a.get("color", ()), b.get("color", ())):
                cerr.append(abs(ca - cb) / max(1e-6, abs(ca)) if abs(ca) > TOL["light_abs"] else abs(ca - cb))
            ia, ib = a.get("intensity", 0.0), b.get("intensity", 0.0)
            ierr.append(abs(ia - ib) / max(1e-6, abs(ia)) if abs(ia) > TOL["light_abs"] else abs(ia - ib))
        if cerr or ierr:
            add("L1", "SEC_LIGHTS", "*", "color_rel p95", None, None, p95(cerr), TOL["light_rel"], p95(cerr) <= TOL["light_rel"] and max(cerr) <= 5 * TOL["light_rel"], "max=%.5g n_lights=%d" % (max(cerr), len(t_by)))
            add("L1", "SEC_LIGHTS", "*", "intensity_rel p95", None, None, p95(ierr), TOL["light_rel"], p95(ierr) <= TOL["light_rel"] and max(ierr) <= 5 * TOL["light_rel"], "max=%.5g" % max(ierr))

    # ---- SEC_LEVELS
    tlv, glv = ts.get("levels"), gs.get("levels")
    if tlv is not None and glv is not None:
        td, gd = dict(tlv), dict(glv)
        diff = sorted(k for k in set(td) | set(gd) if td.get(k) != gd.get(k))
        add("L1", "SEC_LEVELS", "*", "flags", len(td), len(gd), len(diff), 0, not diff, "diff=" + ",".join(diff[:max_list]))
        for k in diff[:max_list]:
            add("L1", "SEC_LEVELS", k, "flags", td.get(k), gd.get(k), 1, 0, False)

    # ---- SEC_VIEWS (eyes: pos0 + quat0 of the view record)
    tvw, gvw = ts.get("views"), gs.get("views")
    if tvw and gvw:
        ep = dist(tvw["pos0"], gvw["pos0"]); ea = quat_angle_deg(tvw["quat0"], gvw["quat0"])
        add("L1", "SEC_VIEWS", "eye0", "pos_cm", tvw["pos0"], gvw["pos0"], ep, TOL["view_pos_cm"], ep <= TOL["view_pos_cm"])
        add("L1", "SEC_VIEWS", "eye0", "angle_deg", None, None, ea, TOL["view_ang_deg"], ea <= TOL["view_ang_deg"])

    # ---- SEC_ENV_STATE (by component path; props by name)
    ten, gen = ts.get("env"), gs.get("env")
    if ten is not None and gen is not None:
        def emap(sec, env):
            m = {}
            for e in env:
                c = next((x for x in sec.get("components", []) if x["id"] == e["entity_id"]), None)
                if c is not None:
                    m[norm_path(c["path"])] = e
            return m
        te, ge = emap(ts, ten), emap(gs, gen)
        bad, worst = [], []
        for p in sorted(set(te) & set(ge)):
            for k, (vt, v0, v1, v2, v3) in te[p]["props"].items():
                if k not in ge[p]["props"]:
                    bad.append((p, k)); continue
                gv = ge[p]["props"][k]
                if gv[0] != vt:
                    bad.append((p, k)); continue
                for i, (x, y) in enumerate(zip((v0, v1, v2, v3), gv[1:5])):
                    err = abs(x - y) if abs(x) <= TOL["env_abs"] else abs(x - y) / max(1e-6, abs(x))
                    tol = TOL["env_abs"] if abs(x) <= TOL["env_abs"] else TOL["env_rel"]
                    if err > tol:
                        worst.append((p, k, i, x, y, err, tol))
        add("L1", "SEC_ENV_STATE", "*", "props", len(te), len(ge), len(bad) + len(worst), 0, not bad and not worst,
            "missing_props=%d out_of_tol=%d" % (len(bad), len(worst)))
        for w in worst[:max_list]:
            add("L1", "SEC_ENV_STATE", w[0], "prop:" + w[1], w[3], w[4], w[5], w[6], False, "component=%d" % w[2])

    # ---- remaining sections (skeletons, MIDs/MPCs, decals, widgets, ISM, captures, custom prim)
    t_idp = {c["id"]: norm_path(c["path"]) for c in ts.get("components", [])}
    g_idp = {c["id"]: norm_path(c["path"]) for c in gs.get("components", [])}
    tsp, gsp = ts.get("skeleton_poses"), gs.get("skeleton_poses")
    if tsp or gsp:
        t_by = {t_idp[e]: v for e, v in (tsp or {}).items() if e in t_idp}
        g_by = {g_idp[e]: v for e, v in (gsp or {}).items() if e in g_idp}
        miss = sorted(set(t_by) - set(g_by)); extra = sorted(set(g_by) - set(t_by))
        add("L1", "SEC_SKELETONS", "*", "entities", len(t_by), len(g_by), len(miss) + len(extra), 0, not miss and not extra,
            "missing=%d extra=%d" % (len(miss), len(extra)))
        sp_pos, sp_ang, sp_scl, sp_n, mw = [], [], [], 0, []
        for p in sorted(set(t_by) & set(g_by)):
            a, b = t_by[p]["bones"], g_by[p]["bones"]
            if len(a) != len(b):
                add("L1", "SEC_SKELETONS", p, "bone_count", len(a), len(b), abs(len(a) - len(b)), 0, False); continue
            sp_n += 1
            for x, y in zip(a, b):
                sp_pos.append(dist(x[0:3], y[0:3])); sp_ang.append(quat_angle_deg(x[3:7], y[3:7]))
                sp_scl.append(max(abs(s1 - s2) / max(1e-9, abs(s2)) for s1, s2 in zip(x[7:10], y[7:10])))
            ma, mb = t_by[p].get("morphs", {}), g_by[p].get("morphs", {})
            for k in set(ma) | set(mb):
                if abs(ma.get(k, 0.0) - mb.get(k, 0.0)) > 1e-3:
                    mw.append((p, k, ma.get(k), mb.get(k)))
        if sp_pos:
            add("L1", "SEC_SKELETONS", "*", "bone pos_cm p95", None, None, p95(sp_pos), TOL["pos_cm_p95"],
                p95(sp_pos) <= TOL["pos_cm_p95"] and max(sp_pos) <= TOL["pos_cm_max"], "max=%.5g bones=%d skels=%d" % (max(sp_pos), len(sp_pos), sp_n))
            add("L1", "SEC_SKELETONS", "*", "bone angle_deg p95", None, None, p95(sp_ang), TOL["ang_deg_p95"],
                p95(sp_ang) <= TOL["ang_deg_p95"] and max(sp_ang) <= TOL["ang_deg_max"], "max=%.5g" % max(sp_ang))
            add("L1", "SEC_SKELETONS", "*", "bone scale_rel p95", None, None, p95(sp_scl), TOL["scale_rel_p95"],
                p95(sp_scl) <= TOL["scale_rel_p95"] and max(sp_scl) <= TOL["scale_rel_max"], "max=%.5g" % max(sp_scl))
        add("L1", "SEC_SKELETONS", "*", "morphs", len(mw), len(mw), len(mw), 0, not mw, "weights differing > 1e-3")
        for p, k, x, y in mw[:max_list]:
            add("L1", "SEC_SKELETONS", p, "morph:" + k, x, y, abs((x or 0) - (y or 0)), 1e-3, False)

    from collections import Counter

    def canon_tab(t):
        sc = tuple(sorted((k, round(float(v), 4)) for k, v in t["scalars"].items()))
        vc = tuple(sorted((k, tuple(round(float(x), 4) for x in v)) for k, v in t["vectors"].items()))
        tc = tuple(sorted(t["tex"].items()))
        return (t.get("parent", ""), sc, vc, tc)

    for secn, key in (("SEC_MIDS", "mids_tables"), ("SEC_MPCS", "mpcs_tables")):
        tm_, gm_ = ts.get(key), gs.get(key)
        if tm_ is None and gm_ is None:
            continue
        tc_ = Counter(canon_tab(v) for v in (tm_ or {}).values()); gc_ = Counter(canon_tab(v) for v in (gm_ or {}).values())
        m2, e2 = tc_ - gc_, gc_ - tc_
        add("L1", secn, "*", "tables(multiset)", sum(tc_.values()), sum(gc_.values()), sum(m2.values()) + sum(e2.values()), 0,
            not m2 and not e2, "missing=%d extra=%d" % (sum(m2.values()), sum(e2.values())))
        for row, lst in (("missing_table", m2), ("extra_table", e2)):
            for tab in list(lst)[:max_list]:
                add("L1", secn, tab[0], row, lst[tab], None, lst[tab], 0, False,
                    "scalars=%d vectors=%d tex=%d" % (len(tab[1]), len(tab[2]), len(tab[3])))

    def by_path(sec_t, sec_s, key):
        a = sec_t.get(key) or {}; b = sec_s.get(key) or {}
        return ({t_idp[e]: v for e, v in a.items() if e in t_idp}, {g_idp[e]: v for e, v in b.items() if e in g_idp})

    tdec, gdec = by_path(ts, gs, "decals")
    if ts.get("decals") is not None or gs.get("decals") is not None:
        miss = sorted(set(tdec) - set(gdec)); extra = sorted(set(gdec) - set(tdec))
        add("L1", "SEC_DECALS", "*", "entities", len(tdec), len(gdec), len(miss) + len(extra), 0, not miss and not extra,
            "missing=%d extra=%d" % (len(miss), len(extra)))
        bad = []
        for p in sorted(set(tdec) & set(gdec)):
            a, b = tdec[p], gdec[p]
            esz = max(abs(x - y) / max(1e-6, abs(x)) if abs(x) > 1.0 else abs(x - y) for x, y in zip(a["size"], b["size"]))
            if a["material"] != b["material"] or abs(a["fade"] - b["fade"]) > 1e-3 or a["sort_order"] != b["sort_order"] or esz > 1e-3:
                bad.append((p, a["material"] == b["material"], esz, a["fade"], b["fade"], a["sort_order"], b["sort_order"]))
        add("L1", "SEC_DECALS", "*", "fields", len(tdec), len(gdec), len(bad), 0, not bad, "differing=%d" % len(bad))
        for p, msame, esz, fa, fb, sa, sb in bad[:max_list]:
            add("L1", "SEC_DECALS", p, "fields", None, None, esz, 1e-3, False,
                "material_same=%s fade=%s/%s sort=%s/%s" % (msame, round(fa, 3), round(fb, 3), sa, sb))

    tw_, gw_ = ts.get("widget_list"), gs.get("widget_list")
    if tw_ is not None or gw_ is not None:
        ctw = Counter((w["cls"], int(w["z_order"]), int(w["visibility"])) for w in (tw_ or []))
        cgw = Counter((w["cls"], int(w["z_order"]), int(w["visibility"])) for w in (gw_ or []))
        m2, e2 = ctw - cgw, cgw - ctw
        add("L1", "SEC_WIDGETS", "*", "widgets(cls,z,vis multiset)", sum(ctw.values()), sum(cgw.values()),
            sum(m2.values()) + sum(e2.values()), 0, not m2 and not e2, "missing=%d extra=%d" % (sum(m2.values()), sum(e2.values())))
        for row, lst in (("missing", m2), ("extra", e2)):
            for k in list(lst)[:max_list]:
                add("L1", "SEC_WIDGETS", k[0], row, lst[k], None, lst[k], 0, False, "z=%d vis=%d" % (k[1], k[2]))

    tism, gism = by_path(ts, gs, "ism")
    if ts.get("ism") is not None or gs.get("ism") is not None:
        miss = sorted(set(tism) - set(gism)); extra = sorted(set(gism) - set(tism))
        add("L1", "SEC_ISM_INSTANCES", "*", "entities", len(tism), len(gism), len(miss) + len(extra), 0, not miss and not extra,
            "missing=%d extra=%d" % (len(miss), len(extra)))
        ip, ia, isc, icount = [], [], [], 0
        for p in sorted(set(tism) & set(gism)):
            a, b = tism[p], gism[p]
            if len(a) != len(b):
                add("L1", "SEC_ISM_INSTANCES", p, "instance_count", len(a), len(b), abs(len(a) - len(b)), 0, False); continue
            icount += len(a)
            for x, y in zip(a, b):
                ip.append(dist(x["pos"], y["pos"])); ia.append(quat_angle_deg(x["quat"], y["quat"]))
                isc.append(max(abs(s1 - s2) / max(1e-9, abs(s2)) for s1, s2 in zip(x["scale"], y["scale"])))
        if ip:
            add("L1", "SEC_ISM_INSTANCES", "*", "inst pos_cm p95", None, None, p95(ip), TOL["pos_cm_p95"],
                p95(ip) <= TOL["pos_cm_p95"] and max(ip) <= TOL["pos_cm_max"], "max=%.5g instances=%d" % (max(ip), icount))
            add("L1", "SEC_ISM_INSTANCES", "*", "inst angle_deg p95", None, None, p95(ia), TOL["ang_deg_p95"],
                p95(ia) <= TOL["ang_deg_p95"] and max(ia) <= TOL["ang_deg_max"], "max=%.5g" % max(ia))

    tcap = {t_idp[c["entity_id"]]: c for c in (ts.get("capture_list") or []) if c["entity_id"] in t_idp}
    gcap = {g_idp[c["entity_id"]]: c for c in (gs.get("capture_list") or []) if c["entity_id"] in g_idp}
    if ts.get("capture_list") is not None or gs.get("capture_list") is not None:
        bad = [p for p in sorted(set(tcap) | set(gcap)) if tcap.get(p) != gcap.get(p)]
        add("L1", "SEC_SCENE_CAPTURES", "*", "records", len(tcap), len(gcap), len(bad), 0, not bad, "differing=" + ",".join(bad[:max_list]))

    tcp_, gcp_ = by_path(ts, gs, "custom_prim")
    if ts.get("custom_prim") is not None or gs.get("custom_prim") is not None:
        bad = []
        for p in sorted(set(tcp_) | set(gcp_)):
            a, b = tcp_.get(p), gcp_.get(p)
            if a is None or b is None or len(a) != len(b) or any(abs(x - y) > 1e-4 for x, y in zip(a, b)):
                bad.append(p)
        add("L1", "SEC_CUSTOM_PRIM_DATA", "*", "arrays", len(tcp_), len(gcp_), len(bad), 0, not bad, "differing=" + ",".join(bad[:max_list]))

    # ---- summary
    sec_sum = {}
    for r in rows:
        s = sec_sum.setdefault(r["section"], dict(pass_n=0, fail_n=0, fails=[]))
        if r["status"] == "PASS":
            s["pass_n"] += 1
        else:
            s["fail_n"] += 1
            if len(s["fails"]) < max_list:
                s["fails"].append(r)
    return dict(rows=rows, sections=sec_sum,
                status="FAIL" if any(s["fail_n"] for s in sec_sum.values()) else "PASS")


def fmt_report(truth_path, got_path, res, tag):
    L = ["# Parity report (L1) - %s" % tag, "",
         "truth: `%s`" % truth_path, "got: `%s`" % got_path, "**result: %s**" % res["status"], "",
         "| section | pass rows | fail rows |", "|---|---|---|"]
    for sec, s in res["sections"].items():
        L.append("| %s | %d | %d |" % (sec, s["pass_n"], s["fail_n"]))
    for sec, s in res["sections"].items():
        if s["fails"]:
            L += ["", "## FAIL %s (%d)" % (sec, s["fail_n"]), ""]
            for r in s["fails"]:
                L.append("- `%s` %s: truth=%s got=%s err=%s tol=%s %s" % (
                    r["item"], r["metric"], r["truth"], r["got"], r["err"], r["tol"], ("(" + str(r["note"]) + ")") if r["note"] else ""))
    return "\n".join(L) + "\n"


def selftest():
    def snap(pos=(100.0, 200.0, 300.0), path="Level.A_C_123456.StaticMeshComponent0", inten=10.0, lvl=15):
        comp = dict(id=11, kind="static", path=path, cls="StaticMeshComponent", acls="Actor", primary="", mats=[], flags=1, skel_asset="")
        return dict(header={}, sections=dict(
            components=[comp],
            transforms={11: dict(pos=pos, quat=(0.0, 0.0, 0.0, 1.0), scale=(1.0, 1.0, 1.0), dyn=0)},
            lights=[dict(entity_id=11, flags=3, type=3, color=(1.0, 0.5, 0.25), intensity=inten)],
            levels=[("03_Potboy_Valley", lvl)], views=dict(pos0=(0.0, 0.0, 170.0), quat0=(0.0, 0.0, 0.0, 1.0))))
    a = snap(); b = snap()
    r = check_pair(a, b); assert r["status"] == "PASS", r["sections"]
    b2 = snap(pos=(100.0, 200.0, 301.0), path="Level.A_C_999999.StaticMeshComponent0")
    r = check_pair(a, b2); assert r["status"] == "FAIL" and r["sections"]["SEC_TRANSFORMS"]["fail_n"] >= 1, r["sections"]
    assert r["sections"]["SEC_ENTITY_SPAWN"]["fail_n"] == 0  # path normalised: _C_# matches
    b3 = snap(); b3["sections"]["levels"] = [("03_Potboy_Valley", 11)]
    r = check_pair(a, b3); assert r["sections"]["SEC_LEVELS"]["fail_n"] >= 1
    b4 = snap(); b4["sections"]["lights"][0]["intensity"] = 12.0
    r = check_pair(a, b4); assert r["sections"]["SEC_LIGHTS"]["fail_n"] >= 1
    b5 = snap(); b5["sections"]["components"].append(dict(id=12, kind="light", path="Level.B_C_000001.LightComponent0", cls="PointLightComponent", acls="Actor", primary="", mats=[], flags=1, skel_asset=""))
    r = check_pair(a, b5); assert r["sections"]["SEC_ENTITY_SPAWN"]["fail_n"] >= 1
    print("selftest ok")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("truth", nargs="?"); ap.add_argument("got", nargs="?")
    ap.add_argument("--tag", default="l1"); ap.add_argument("--out", default="captures/parity")
    ap.add_argument("--max-list", type=int, default=20); ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        selftest(); return
    if not a.truth or not a.got:
        ap.error("need <truth.tmwsnap> <got.tmwsnap>")
    res = check_pair(T.parse(a.truth), T.parse(a.got), a.max_list)
    out = Path(a.out) / a.tag
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.json").write_text(json.dumps(dict(truth=a.truth, got=a.got, **res), indent=1), encoding="utf-8")
    md = fmt_report(a.truth, a.got, res, a.tag)
    (out / "report.md").write_text(md, encoding="utf-8")
    print(md[:4000])
    sys.exit(1 if res["status"] != "PASS" else 0)


if __name__ == "__main__":
    main()
