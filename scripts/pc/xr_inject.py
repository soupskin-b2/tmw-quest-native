#!/usr/bin/env python3
"""Synthetic XR-feedback client for the exporter TCP stream (phase B: pose / hand / button checks).

Acts as the Godot app on the state/feedback socket (device 127.0.0.1:TMW_TCP_PORT, reach it with
`adb forward tcp:<local> tcp:47100`): reads snapshot frames ([64 B tcp header][blob]) and sends
TmwFeedbackPacket feedback at --hz with a scripted timeline (head yaw sweep, head position sweep,
hand motion, button/axis presses). Logs every snapshot's views + changed transforms to --out (JSON)
and prints a summary that shows whether the UE camera POV and hand rigs follow the injected poses.

Usage: python scripts/pc/xr_inject.py --port 47101 --out .oak/tmp/temp9/xr_inject.json [--secs 45]
"""
import argparse, ctypes, json, os, socket, struct, sys, time
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tmwsnap_dump as td

TCP_HDR = "<IIIIIIII"      # magic, ver, flags, pad, frame_id, seq, n, total
TMW_FLAG_KEYFRAME = 1
MODE = "default"
HAND_EIDS = {}
HAND_SCAN = -1
NAV = {"pos": None, "yaw": 0.0}
GOTO_TARGET = (0.0, 0.0)
GOTO_ORBIT = 120.0
GOTO_SPEED = 330.0
GOTO_WAYPOINTS = []
RH_TARGET = (0.94, 1.22, 0.94)
RH_WORLD = None
RH_YAW = 0.0
GOTO_THEN_INTERACT = False
INTERACT_PHASES = [
    (0.0, 1.0, "rest0"),
    (1.0, 3.5, "reach"),     # right hand at RH_TARGET, no buttons
    (3.5, 5.0, "trig"),      # right trigger 1.0
    (5.0, 6.5, "hold1"),     # hand stays, trigger 0
    (6.5, 8.0, "grip"),      # right grip axis 1.0 + grip click
    (8.0, 9.5, "hold2"),
    (9.5, 11.0, "trig2"),    # trigger again
    (11.0, 12.5, "hold3"),
    (12.5, 14.0, "a"),       # A button
    (14.0, 15.5, "hold4"),
    (15.5, 17.0, "triggrip"),  # trigger + grip together
    (17.0, 18.5, "hold5"),
]
PHASES = [
    # (t0, t1, name)
    (0.0, 3.0, "rest0"),
    (3.0, 9.0, "yaw_sweep"),      # head yaw +-35 deg, period 3 s
    (9.0, 12.0, "rest1"),
    (12.0, 18.0, "pos_sweep"),    # head x/z/y ±0.25/0.2/0.15 m, period 3 s
    (18.0, 21.0, "rest2"),
    (21.0, 30.0, "hands"),        # left/right hand motion
    (30.0, 33.0, "rest3"),
    (33.0, 43.0, "buttons"),      # RT axis, right stick, A button
]


PULSE_PHASES = [
    (0.0, 2.0, "rest0"), (2.0, 2.5, "move"), (2.5, 5.0, "rest1"), (5.0, 5.5, "move"), (5.5, 8.0, "rest2"),
    (8.0, 8.5, "turn"), (8.5, 11.0, "rest3"), (11.0, 11.5, "menu"), (11.5, 14.0, "rest4"),
    (14.0, 14.5, "rt"), (14.5, 17.0, "rest5"), (17.0, 17.5, "a"), (17.5, 20.5, "rest6"),
]


AXES_PHASES = [
    (0.0, 1.5, "rest0"),
    (1.5, 2.5, "full"),      # left stick X = -1 for 1.0 s
    (2.5, 5.5, "rest1"),     # release: does the player stop (and when)?
    (5.5, 6.5, "half"),      # left stick X = -0.5 for 1.0 s (analog value adopted?)
    (6.5, 8.5, "rest2"),
    (8.5, 9.0, "opp"),       # left stick X = +1 for 0.5 s (opposite)
    (9.0, 11.0, "rest3"),
    (11.0, 11.5, "turn"),    # right stick X = +1 for 0.5 s
    (11.5, 14.0, "rest4"),
]


def phase_at(t):
    if MODE == "axes":
        for a, b, n in AXES_PHASES:
            if a <= t < b:
                return n, (t - a) / (b - a)
        return "end", 0.0
    if MODE == "pulses":
        for a, b, n in PULSE_PHASES:
            if a <= t < b:
                return n, (t - a) / (b - a)
        return "end", 0.0
    for a, b, n in PHASES:
        if a <= t < b:
            return n, (t - a) / (b - a)
    return "end", 0.0


def yaw_q(deg):
    r = deg * 3.141592653589793 / 360.0
    return (0.0, __import__("math").sin(r), 0.0, __import__("math").cos(r))


def _hand_track_pos():
    """Tracking-space hand position (x right, y up, z back; metres) for the right hand: fixed RH_TARGET or world-anchored RH_WORLD."""
    import math
    if RH_WORLD is None or NAV["pos"] is None:
        return list(RH_TARGET)
    px, py, pz = NAV["pos"][0], NAV["pos"][1], NAV["pos"][2]
    yaw = math.radians(NAV["yaw"])
    dx, dy = RH_WORLD[0] - px, RH_WORLD[1] - py
    fx, fy = math.cos(yaw), math.sin(yaw)
    rx, ry = -math.sin(yaw), math.cos(yaw)
    fwd = dx * fx + dy * fy
    rgt = dx * rx + dy * ry
    up = RH_WORLD[2] - (pz - 165.0)
    return [round(rgt / 100.0, 3), round(up / 100.0, 3), round(-fwd / 100.0, 3)]


def _interact_state(ti):
    """Scripted interaction phases at local time ti -> (phase, ax, btn, ra, rq)."""
    ax = [0.0] * 8; btn = 0
    ra = [-0.2, 1.1, 0.4]; rq = [0.0, 0.0, 0.0, 1.0]
    ph = "end"
    for pa, pb, pn in INTERACT_PHASES:
        if pa <= ti < pb:
            ph = pn; break
    if ph not in ("rest0", "end"):
        ra = _hand_track_pos()
        if RH_YAW:
            rq = list(yaw_q(RH_YAW))
        if ph in ("trig", "trig2", "triggrip"):
            ax[5] = 1.0
        if ph in ("grip", "triggrip"):
            ax[7] = 1.0; btn |= (1 << 10)
        if ph == "a":
            btn |= (1 << 0)
    return ph, ax, btn, ra, rq


def script_at(t):
    import math
    ph, u = phase_at(t)
    hd = [0.0, 1.65, 0.0]
    hq = [0.0, 0.0, 0.0, 1.0]
    la, lq = [0.2, 1.2, 0.4], [0.0, 0.0, 0.0, 1.0]
    ra, rq = [-0.2, 1.1, 0.4], [0.0, 0.0, 0.0, 1.0]
    btn, ax = 0, [0.0] * 8
    if MODE == "interact":
        ph, ax, btn, ra, rq = _interact_state(t)
        return dict(phase=ph, head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)
    if MODE == "goto":
        if NAV["pos"] is None or t < 1.5:
            return dict(phase="wait", head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)
        px, py = NAV["pos"][0], NAV["pos"][1]
        yaw = math.radians(NAV["yaw"])
        wps = GOTO_WAYPOINTS or [GOTO_TARGET]
        i = NAV.get("wp", 0)
        if i >= len(wps): i = len(wps) - 1
        last = (i == len(wps) - 1)
        tx, ty = wps[i]
        dx, dy = tx - px, ty - py
        dist = math.hypot(dx, dy)
        orb = GOTO_ORBIT if last else 70.0
        if last:
            lp = NAV.get("still_pos")
            if lp is None or math.hypot(px - lp[0], py - lp[1]) > 3.0:
                NAV["still_pos"] = (px, py); NAV["still_t"] = t
            stuck = (t - NAV.get("still_t", t)) > 2.0 and dist <= orb + 100
            if NAV.get("arrive") is None and (dist <= orb + 25 or stuck):
                NAV["arrive"] = t
            if NAV.get("arrive") is not None and GOTO_THEN_INTERACT:
                ti = t - NAV["arrive"] - 0.5
                ph2, ax2, btn2, ra2, rq2 = _interact_state(ti)
                return dict(phase=ph2, head=hd, hquat=hq, la=la, lq=lq, ra=ra2, rq=rq2, btn=btn2, ax=ax2)
        if not last:
            if "wp_t" not in NAV or NAV.get("wp_i") != i:
                NAV["wp_t"] = t; NAV["wp_i"] = i
            if dist <= orb or (t - NAV["wp_t"]) > 7.0:
                i += 1; NAV["wp"] = i; NAV["wp_t"] = t; NAV["wp_i"] = i
                tx, ty = wps[i]; dx, dy = tx - px, ty - py; dist = math.hypot(dx, dy)
                orb = GOTO_ORBIT if i == len(wps) - 1 else 70.0
        if dist > orb + 20:
            wx, wy = dx / dist, dy / dist
            spd = min(GOTO_SPEED, max(30.0, (dist - orb) * 1.5))
        elif dist < orb - 20:
            wx, wy = -dx / max(dist, 1e-3), -dy / max(dist, 1e-3)
            spd = min(GOTO_SPEED, max(30.0, (orb - dist) * 1.5))
        else:
            wx, wy = -dy / max(dist, 1e-3), dx / max(dist, 1e-3)   # orbit tangentially
            spd = 45.0
        m = max(0.02, min(1.0, spd / GOTO_SPEED))
        raw = min(1.0, 0.2 + 0.8 * m)
        fx, fy = math.cos(yaw), math.sin(yaw)
        rx, ry = -math.sin(yaw), math.cos(yaw)
        lx = wx * rx + wy * ry
        ly = wx * fx + wy * fy
        ax[0] = round(lx * raw, 3); ax[1] = round(ly * raw, 3)
        return dict(phase="goto", head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)
    if MODE == "axes":
        if ph == "full" or ph == "full2": ax[0] = -1.0
        elif ph == "half": ax[0] = -0.5
        elif ph == "opp": ax[0] = 1.0
        elif ph == "turn": ax[2] = 1.0
        return dict(phase=ph, head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)
    if MODE == "pulses":
        if ph == "move": ax[0] = -1.0
        elif ph == "turn": ax[2] = 1.0
        elif ph == "menu": btn = (1 << 4)
        elif ph == "rt": ax[5] = 1.0
        elif ph == "a": btn = (1 << 0)
        return dict(phase=ph, head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)
    if ph == "yaw_sweep":
        hq = list(yaw_q(35.0 * math.sin(2 * math.pi * u * 2.0)))
    elif ph == "pos_sweep":
        hd = [0.25 * math.sin(2 * math.pi * u * 2.0), 1.65 + 0.15 * math.sin(2 * math.pi * u), 0.2 * math.sin(2 * math.pi * u * 1.5)]
    elif ph == "hands":
        w = 2 * math.pi * u
        la = [0.2 + 0.15 * math.sin(w * 2.0), 1.2 + 0.1 * math.sin(w), 0.45]
        ra = [-0.2 - 0.1 * math.sin(w * 2.0), 1.1, 0.4 + 0.15 * math.sin(w)]
        lq = list(yaw_q(30.0 * math.sin(w)))
    elif ph == "buttons":
        ax[5] = 1.0 if u < 0.13 else 0.0          # right trigger
        ax[4] = 1.0 if 0.16 <= u < 0.29 else 0.0  # left trigger
        ax[2] = 1.0 if 0.32 <= u < 0.45 else 0.0  # right stick x (turn)
        ax[3] = 1.0 if 0.45 <= u < 0.52 else 0.0  # right stick y
        ax[0] = -1.0 if 0.55 <= u < 0.68 else 0.0  # left stick x (move)
        btn = (1 << 0) if 0.70 <= u < 0.80 else 0   # A
        ax[7] = 1.0 if 0.85 <= u < 0.97 else 0.0   # right grip axis
        btn |= (1 << 10) if 0.85 <= u < 0.97 else 0  # right grip click
    return dict(phase=ph, head=hd, hquat=hq, la=la, lq=lq, ra=ra, rq=rq, btn=btn, ax=ax)


class Eye(ctypes.Structure):
    _fields_ = [("pos", ctypes.c_double * 3), ("quat", ctypes.c_float * 4), ("fov", ctypes.c_float * 4),
                ("near_z", ctypes.c_float), ("pad", ctypes.c_float * 3)]


class Fb(ctypes.Structure):
    _fields_ = [("magic", ctypes.c_uint32), ("flags", ctypes.c_uint32), ("ack", ctypes.c_uint64),
                ("eyes", Eye * 2), ("vw", ctypes.c_uint32), ("vh", ctypes.c_uint32),
                ("la_p", (ctypes.c_double * 3) * 2), ("la_q", (ctypes.c_float * 4) * 2),
                ("lgr_p", (ctypes.c_double * 3) * 2), ("lgr_q", (ctypes.c_float * 4) * 2),
                ("btn", ctypes.c_uint64), ("ax", ctypes.c_float * 8),
                ("nvis", ctypes.c_uint32), ("nsh", ctypes.c_uint32), ("p0", ctypes.c_uint32), ("p1", ctypes.c_uint32)]


assert ctypes.sizeof(Fb) == 384, ctypes.sizeof(Fb)


def build_fb(s):
    p = Fb()
    p.magic = 0x46574D54
    p.flags = 0
    p.ack = 0
    for k in range(2):
        p.eyes[k].pos[0], p.eyes[k].pos[1], p.eyes[k].pos[2] = s["head"]
        for i in range(4):
            p.eyes[k].quat[i] = s["hquat"][i]
        p.eyes[k].fov[0], p.eyes[k].fov[1], p.eyes[k].fov[2], p.eyes[k].fov[3] = -0.9, 0.9, 0.9, -0.9
        p.eyes[k].near_z = 0.05
    p.vw, p.vh = 640, 672
    for i in range(3):
        p.la_p[0][i] = s["la"][i]; p.la_p[1][i] = s["ra"][i]
        p.lgr_p[0][i] = s["la"][i]; p.lgr_p[1][i] = s["ra"][i]
    for i in range(4):
        p.la_q[0][i] = s["lq"][i]; p.la_q[1][i] = s["rq"][i]
        p.lgr_q[0][i] = s["lq"][i]; p.lgr_q[1][i] = s["rq"][i]
    p.btn = s["btn"]
    for i in range(8):
        p.ax[i] = s["ax"][i]
    p.nvis = 0; p.nsh = 0
    return bytes(p)


def quat_yaw(q):
    import math
    x, y, z, w = q
    return math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=47101)
    ap.add_argument("--hz", type=float, default=50.0)
    ap.add_argument("--secs", type=float, default=46.0)
    ap.add_argument("--connect-timeout", type=float, default=120.0)
    ap.add_argument("--out", default="")
    ap.add_argument("--mode", default="default", choices=["default", "pulses", "axes", "goto", "interact"])
    ap.add_argument("--rhand", default="0.94,1.22,0.94", help="interact mode: right hand target in tracking space (x right, y up, z fwd, m)")
    ap.add_argument("--ryaw", type=float, default=0.0, help="interact mode: right hand yaw (deg)")
    ap.add_argument("--rhand-world", default="", help="interact mode: world-anchored right hand target X,Y,Z in cm (overrides --rhand)")
    ap.add_argument("--then-interact", action="store_true", help="goto mode: run the interact script once the final waypoint is reached or blocked")
    ap.add_argument("--target", default="0,0", help="goto mode: target world X,Y in cm")
    ap.add_argument("--orbit", type=float, default=120.0, help="goto mode: hover radius in cm")
    ap.add_argument("--speed", type=float, default=330.0, help="goto mode: full-speed cm/s")
    ap.add_argument("--waypoints", default="", help="goto mode: semicolon separated X,Y waypoints (final one uses --orbit)")
    a = ap.parse_args()
    global MODE, GOTO_TARGET, GOTO_ORBIT, GOTO_SPEED, GOTO_WAYPOINTS, RH_TARGET, RH_WORLD, RH_YAW, GOTO_THEN_INTERACT
    MODE = a.mode
    try:
        GOTO_TARGET = tuple(float(x) for x in a.target.split(","))
    except Exception:
        GOTO_TARGET = (0.0, 0.0)
    GOTO_ORBIT = a.orbit
    GOTO_SPEED = a.speed
    try:
        RH_TARGET = tuple(float(x) for x in a.rhand.split(","))
    except Exception:
        RH_TARGET = (0.94, 1.22, 0.94)
    RH_YAW = a.ryaw
    RH_WORLD = None
    if a.rhand_world:
        try:
            RH_WORLD = tuple(float(x) for x in a.rhand_world.split(","))
        except Exception:
            RH_WORLD = None
    GOTO_THEN_INTERACT = bool(a.then_interact)
    GOTO_WAYPOINTS = []
    if a.waypoints:
        for part in a.waypoints.split(";"):
            part = part.strip()
            if part:
                xx, yy = part.split(",")
                GOTO_WAYPOINTS.append((float(xx), float(yy)))

    deadline = time.time() + a.connect_timeout
    s = None

    def open_conn():
        # adb forward accepts the PC connection at once and only then dials the device: a recv error right after
        # connect means the exporter's listener is not up yet -> reconnect until snapshots flow.
        try:
            c = socket.create_connection(("127.0.0.1", a.port), timeout=2.0)
            c.setblocking(False)
            c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            print("xr_inject: connected on port %d" % a.port)
            return c
        except OSError:
            return None

    buf = bytearray()
    comps = {}         # eid -> name/class (from spawns, cumulative)
    assets = {}
    last_tr = {}
    snaps = []         # per snapshot record
    t0 = None
    next_send = 0.0
    last_sent = None
    last_fb_t = 0.0
    dt = 1.0 / a.hz
    total_rx = 0
    snap_times = []
    snap_announced = False
    connected_since = time.time()

    def note_assets(blob):
        d = td.parse(bytes(blob))
        sec = d["sections"]
        return d, sec

    while True:
        if s is None:
            if not snaps and time.time() > deadline:
                print("xr_inject: connect failed"); break
            s = open_conn()
            if s is None:
                time.sleep(0.3); continue
        now = time.time()
        # ---- send feedback
        if now >= next_send:
            t = (now - t0) if t0 is not None else 0.0
            st = script_at(t)
            pkt = struct.pack("<I", 384) + build_fb(st)
            try:
                s.sendall(pkt)
                last_sent = st
                last_fb_t = t
            except OSError:
                if not snaps:
                    s = None; buf.clear(); time.sleep(0.3); continue
                print("xr_inject: send failed"); break
            next_send = now + dt
        # ---- read
        try:
            chunk = s.recv(262144)
        except BlockingIOError:
            chunk = b""
        except OSError:
            chunk = None
        if chunk is None:
            if not snaps:
                try: s.close()
                except OSError: pass
                s = None; time.sleep(0.3); continue
            print("xr_inject: recv closed"); break
        if chunk:
            buf += chunk
            total_rx += len(chunk)
        while len(buf) >= 64:
            magic, ver, fl, _p = struct.unpack_from("<IIII", buf, 0)
            fid, seq = struct.unpack_from("<QQ", buf, 16)
            n, tot = struct.unpack_from("<II", buf, 32)
            if magic != 0x53574D54 or n > (4 << 20):
                print("xr_inject: desync magic=%x n=%d (dropping buffer)" % (magic, n)); buf.clear(); break
            if len(buf) < 64 + n:
                break
            blob = bytes(buf[64:64 + n]); del buf[:64 + n]
            if t0 is None:
                snap_times.append(now)
                if not snap_announced:
                    snap_announced = True
                    print("xr_inject: first snapshot at connect+%.1fs (waiting for steady stream)" % (now - connected_since))
                if len(snap_times) >= 8 and (now - snap_times[-8]) < 1.2 and (now - snap_times[0]) > 6.0:
                    t0 = snap_times[-8]
                    print("xr_inject: steady stream at connect+%.1fs" % (now - connected_since))
            try:
                d, sec = note_assets(blob)
            except Exception as e:
                print("xr_inject: parse error %r" % e); continue
            for k, v in sec.get("assets", {}).items():
                assets[k] = v
            cchn = []
            for c in sec.get("components", []):
                comps[c["id"]] = (c.get("path", ""), c.get("cls", ""), c.get("kind", ""))
                cchn.append(c["id"])
            tr = sec.get("transforms", {})
            chg = []
            for eid, t_ in tr.items():
                prev = last_tr.get(eid)
                last_tr[eid] = t_
                if prev is not None:
                    dp = sum((t_["pos"][i] - prev["pos"][i]) ** 2 for i in range(3)) ** 0.5
                    if dp > 0.01:
                        chg.append((eid, round(dp, 2)))
            views = sec.get("views")
            rec = dict(t=round((now - t0) if t0 is not None else 0.0, 3), fid=fid, kf=bool(d["header"]["flags"] & TMW_FLAG_KEYFRAME),
                       ph=last_sent["phase"] if last_sent else "", ncomp=len(sec.get("components", [])), chg=sorted(chg, key=lambda x: -x[1])[:40])
            if last_sent is not None:
                rec["in_h"] = list(last_sent["head"]); rec["in_hq"] = list(last_sent["hquat"])
                rec["in_la"] = list(last_sent["la"]); rec["in_btn"] = last_sent["btn"]; rec["in_ax"] = list(last_sent["ax"])
            if views:
                rec["v"] = dict(pos=list(views["pos0"]), quat=list(views["quat0"]), yaw=round(quat_yaw(views["quat0"]), 2),
                                org=list(views["origin_pos"]), orgq=list(views["origin_quat"]), flags=views["flags"])
                NAV["pos"] = rec["v"]["pos"]; NAV["yaw"] = rec["v"]["yaw"]
            # track right-hand actor component world positions (interact diagnostics)
            global HAND_EIDS, HAND_SCAN
            if len(comps) != HAND_SCAN:
                HAND_SCAN = len(comps)
                HAND_EIDS = {}
                for eid2, meta in comps.items():
                    pth2 = meta[0] if meta else ""
                    if "VRHandRightActor" in pth2 and (pth2.endswith(".SkeletalMesh") or pth2.endswith(".Interactor") or pth2.endswith(".OverlapInteractor")):
                        HAND_EIDS[eid2] = pth2.rsplit(".", 1)[-1]
            if HAND_EIDS and rec.get("t", 0) >= 0 and (len(snaps) % 3) == 0:
                parts = []
                for eid2, nm2 in HAND_EIDS.items():
                    t2 = last_tr.get(eid2)
                    if t2:
                        parts.append("%s=(%.0f,%.0f,%.0f)" % (nm2, t2["pos"][0], t2["pos"][1], t2["pos"][2]))
                rec["rh"] = parts
                if last_sent is not None and last_sent.get("phase", "") in ("reach", "trig", "grip", "trig2", "a", "triggrip", "hold1", "hold2", "hold3", "hold4", "hold5"):
                    print("hand t=%5.1f ph=%-6s %s" % (rec["t"], last_sent.get("phase", ""), " ".join(parts)))
            snaps.append(rec)
            if len(snaps) > 0 and len(snaps) % 40 == 1:
                print("t=%.1f fid=%d kf=%d ph=%s views=%s chg=%d" % (rec["t"], fid, rec["kf"], rec["ph"],
                      ("yaw=%.1f pos=(%.0f,%.0f,%.0f)" % (rec["v"]["yaw"], *rec["v"]["pos"])) if "v" in rec else "-", len(chg)))
            if snaps and rec["t"] > a.secs:
                break
        if not chunk:
            time.sleep(0.002)
        if t0 is not None and snaps and (time.time() - t0) > a.secs:
            break
        if (now - connected_since) > a.secs + a.connect_timeout:
            break

    try:
        if s is not None: s.close()
    except OSError:
        pass
    print("xr_inject: rx bytes=%d snapshots=%d view frames=%d" % (total_rx, len(snaps), sum(1 for r in snaps if "v" in r)))
    if a.out:
        json.dump(dict(snaps=snaps, comps={str(k): v for k, v in comps.items()}), open(a.out, "w"))
        print("xr_inject: wrote", a.out)

    # ---- summary by phase
    import math
    by = {}
    for r in snaps:
        if "v" in r:
            by.setdefault(r["ph"], []).append(r)
    for ph in [p[2] for p in (PULSE_PHASES if MODE == "pulses" else AXES_PHASES if MODE == "axes" else PHASES)]:
        rs = by.get(ph, [])
        if not rs:
            print("phase %-10s: no snapshots" % ph); continue
        vp = [r["v"]["pos"] for r in rs]
        rng = [max(v[i] for v in vp) - min(v[i] for v in vp) for i in range(3)]
        yaws = [r["v"]["yaw"] for r in rs]
        iny = [quat_yaw(r["in_hq"]) for r in rs]
        inr = [[max(r["in_h"][i] for r in rs) - min(r["in_h"][i] for r in rs) for i in range(3)]] if False else None
        ich = [max(r["in_h"][i] for r in rs) - min(r["in_h"][i] for r in rs) for i in range(3)]
        print("phase %-10s n=%3d | POV pos range cm=(%.1f,%.1f,%.1f) yaw range=(%.1f..%.1f) | injected head range m=(%.2f,%.2f,%.2f) yaw in=(%.1f..%.1f)"
              % (ph, len(rs), rng[0], rng[1], rng[2], min(yaws), max(yaws), ich[0], ich[1], ich[2], min(iny), max(iny)))
    # changed entities per phase
    for ph in ("yaw_sweep", "pos_sweep", "hands", "buttons"):
        cnt = {}
        for r in snaps:
            if r["ph"] != ph:
                continue
            for eid, dp in r["chg"]:
                cnt[eid] = cnt.get(eid, 0) + dp
        top = sorted(cnt.items(), key=lambda kv: -kv[1])[:12]
        print("changed entities in %s:" % ph)
        for eid, tot in top:
            nm = comps.get(eid, ("?", "?", "?"))
            print("   eid=%-8d tot=%.1f  %s | %s | %s" % (eid, tot, nm[2], nm[1][-28:], nm[0][-70:]))


if __name__ == "__main__":
    main()
