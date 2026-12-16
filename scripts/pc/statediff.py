#!/usr/bin/env python3
"""B.1 probe: what does the exe's game state look like with rendering off, compared with a normal run?

    python scripts/pc/statediff.py <tag> <mode> [--scene menu|<checkpoint slug>] [--warm 45] [--gap 4]
      mode: normal | nullrhi | nullrhi_render
        nullrhi_render = -nullrhi with the null RHI kept, but FApp::CanEverRender() forced true everywhere else: the
        jump to real-RHI creation in RHIInit (rva 0x23c13bb) is NOPed, and the exe's single shared static
        `bHasNullRHIOnCommandline` (rva 0x80059c8, thread-safe-static guard at 0x80059cc; all 114 inlined
        CanEverRender sites read it) is pre-set to 0 and marked initialised while the process is suspended.
        Nothing on disk is modified.
Runs on the hidden desktop (flat, -nohmd). Two live dumps <gap> s apart (the Godot project's ue_runtime_scene
Dumper) plus extra per-component state the renderer needs: Niagara/Cascade active, skinned-mesh pose hash
(ComponentSpaceTransforms, found by layout scan), anim tick option, user widgets. Also process CPU and GPU.
Output: captures/pc/statediff/<tag>/{result.json, scene_a.json, scene_b.json, game.log}
"""
import argparse, ctypes, ctypes.wintypes as wt, hashlib, json, os, shutil, struct, subprocess, sys, time
from pathlib import Path

import numpy as np
import psutil

TMW = Path(r"C:\Users\sussy\Documents\mod dev\the_midnight_walk")
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt  # noqa: E402  (save-file checkpoint patching only; its launch() is NOT hidden)
import hidden_desktop as hd  # noqa: E402
import ue_hidden_game as uhg  # noqa: E402
import ue_mem, ue_runtime as R, ue_runtime_scene as URS  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
CFG = Path(os.environ["LOCALAPPDATA"]) / "TheMidnightWalk" / "Saved" / "Config" / "Windows" / "Engine.ini"
ORIG = ROOT / "captures" / "pc" / "Engine.ini.orig"
RVA_NULLRHI_FLAG, RVA_NULLRHI_GUARD = 0x80059c8, 0x80059cc
RVA_MAXGROUPS = 0x8202e88   # GRHIGlobals.MaxDispatchThreadGroupsPerDimension (X,Y,Z int32): 0 under the null RHI ->
                            # Niagara GPU dispatch setup divides by it once CanEverRender is true; set D3D11's 65535
RVA_RHIINIT_JE = 0x23c13bb  # in RHIInit: `cmp byte [flag], 0; je <create real RHI>` -> NOP = always InitNullRHI

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
ntdll = ctypes.WinDLL("ntdll")
k32.ResumeThread.argtypes = [wt.HANDLE]
k32.VirtualProtectEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t, wt.DWORD, ctypes.POINTER(wt.DWORD)]
k32.FlushInstructionCache.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_size_t]
k32.WriteProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p]
CREATE_SUSPENDED = 0x4


class PBI(ctypes.Structure):
    _fields_ = [("r1", ctypes.c_void_p), ("Peb", ctypes.c_void_p), ("r2", ctypes.c_void_p * 2),
                ("Pid", ctypes.c_void_p), ("r3", ctypes.c_void_p)]


def launch_hidden(cmd, log, patch):
    """hidden_desktop.HiddenProcess, but created suspended so memory can be patched before any code runs."""
    hd._ensure_desktop()
    flog = open(log, "wb"); hlog = __import__("msvcrt").get_osfhandle(flog.fileno()); os.set_handle_inheritable(hlog, True)
    for fd in (0, 1, 2):
        try: os.set_handle_inheritable(__import__("msvcrt").get_osfhandle(fd), False)
        except OSError: pass
    si = hd.STARTUPINFOW(); si.cb = ctypes.sizeof(si); si.lpDesktop = hd.DESKTOP_NAME
    si.dwFlags = hd.STARTF_USESTDHANDLES; si.hStdOutput = hlog; si.hStdError = hlog
    pi = hd.PROCESS_INFORMATION()
    buf = ctypes.create_unicode_buffer(subprocess.list2cmdline(cmd))
    if not hd.kernel32.CreateProcessW(None, buf, None, None, True, hd.CREATE_NO_WINDOW | CREATE_SUSPENDED, None,
                                      str(Path(cmd[0]).parent), ctypes.byref(si), ctypes.byref(pi)):
        raise ctypes.WinError(ctypes.get_last_error())
    info = {}
    if patch:
        pbi = PBI(); ntdll.NtQueryInformationProcess(pi.hProcess, 0, ctypes.byref(pbi), ctypes.sizeof(pbi), None)
        base = ctypes.c_uint64(); k32.ReadProcessMemory(pi.hProcess, pbi.Peb + 0x10, ctypes.byref(base), 8, None)
        before = (ctypes.c_uint8 * 8)(); k32.ReadProcessMemory(pi.hProcess, base.value + RVA_NULLRHI_FLAG, before, 8, None)
        k32.WriteProcessMemory(pi.hProcess, base.value + RVA_NULLRHI_FLAG, (ctypes.c_uint8 * 1)(0), 1, None)
        k32.WriteProcessMemory(pi.hProcess, base.value + RVA_NULLRHI_GUARD, struct.pack("<i", -2**31), 4, None)
        # RHIInit (exe 0x23c1330) is the one site that must still see -nullrhi: NOP its `je real_rhi` (0f 84 rel32)
        site = base.value + RVA_RHIINIT_JE
        cur = (ctypes.c_uint8 * 6)(); k32.ReadProcessMemory(pi.hProcess, site, cur, 6, None)
        assert bytes(cur) == bytes.fromhex("0f842a010000"), bytes(cur).hex()
        old = wt.DWORD(); k32.VirtualProtectEx(pi.hProcess, ctypes.c_void_p(site), 6, 0x40, ctypes.byref(old))
        k32.WriteProcessMemory(pi.hProcess, site, b"\x90" * 6, 6, None)
        k32.VirtualProtectEx(pi.hProcess, ctypes.c_void_p(site), 6, old.value, ctypes.byref(old))
        k32.FlushInstructionCache(pi.hProcess, ctypes.c_void_p(site), 6)
        after = (ctypes.c_uint8 * 8)(); k32.ReadProcessMemory(pi.hProcess, base.value + RVA_NULLRHI_FLAG, after, 8, None)
        info = {"image_base": hex(base.value), "flag_guard_before": bytes(before).hex(), "after": bytes(after).hex()}
    k32.ResumeThread(pi.hThread); hd.kernel32.CloseHandle(pi.hThread)
    if patch:
        import threading
        def keep_groups(h=pi.hProcess, a=base.value + RVA_MAXGROUPS):
            want = struct.pack("<3i", 65535, 65535, 65535); n = 0
            for _ in range(600):
                cur = (ctypes.c_uint8 * 12)()
                if not k32.ReadProcessMemory(h, a, cur, 12, None): break
                if bytes(cur) != want:
                    k32.WriteProcessMemory(h, a, want, 12, None); n += 1
                time.sleep(0.05)
            info["maxgroups_writes"] = n
        k32.WriteProcessMemory(pi.hProcess, base.value + RVA_MAXGROUPS, struct.pack("<3i", 65535, 65535, 65535), 12, None)
        threading.Thread(target=keep_groups, daemon=True).start()
    return pi.hProcess, pi.dwProcessId, flog, info


def pose_hash(ue, c):
    """Find TArray<FTransform> candidates inside a skinned component (bounded by the object's PropertiesSize, so we do
    not read into neighbouring heap objects) and hash them. 0x608/0x618 = ComponentSpaceTransformsArray[2]."""
    try:
        size = ue.i32(ue.obj_class(c) + 0x58)  # UStruct::PropertiesSize = instance size of the class
    except MemoryError:
        return None
    size = max(0x400, min(size, 0x4000))
    try:
        raw = ue.r(c, size)
    except MemoryError:
        try: raw = ue.r(c, 0x1400)
        except MemoryError: return None
    found = []; diag = []
    for off in range(0, len(raw) - 16, 8):
        ptr, num, mx = struct.unpack_from("<QiI", raw, off)
        if not (1 <= num <= 1024 and num <= mx <= 4 * num + 16 and ptr > 0x10000 and ptr % 16 == 0):
            continue
        try:
            d = np.frombuffer(ue.r(ptr, num * 96), dtype=np.float64).reshape(num, 12)
        except (MemoryError, ValueError):
            continue
        qn = np.linalg.norm(d[:, 0:4], axis=1)
        # vectorized FTransform3d: quat[0:4], trans[4:7]+pad[7], scale[8:11]+pad[11]; ignore the pad lanes
        meaningful = d[:, [0, 1, 2, 3, 4, 5, 6, 8, 9, 10]]
        if np.all(np.abs(qn - 1) < 1e-3) and np.all(np.isfinite(meaningful)) and np.all(np.abs(d[:, 8:11]) < 1e4):
            found.append((off, num, hashlib.md5(meaningful.round(5).tobytes()).hexdigest()[:12]))
        else:
            with np.errstate(invalid="ignore"):
                qlo = float(np.nanmin(qn)) if num else 0.0; qhi = float(np.nanmax(qn)) if num else 0.0
                smax = float(np.nanmax(np.abs(meaningful[:, 7:10]))) if np.isfinite(meaningful[:, 7:10]).any() else -1.0
            nbad = int((~np.isfinite(meaningful)).sum())
            diag.append((off, num, "bad", round(qlo, 4), round(qhi, 4), nbad, round(smax, 3)))
    return found, diag


def thread_names(pid):
    """native thread id -> OS thread description (UE sets 'GameThread', 'RenderThread 0', 'TaskGraphThread...')."""
    out = {}
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.OpenThread.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]; k.OpenThread.restype = wt.HANDLE
    k.GetThreadDescription.argtypes = [wt.HANDLE, ctypes.POINTER(ctypes.c_wchar_p)]; k.GetThreadDescription.restype = ctypes.c_long
    k.CloseHandle.argtypes = [wt.HANDLE]
    for t in psutil.Process(pid).threads():
        h = k.OpenThread(0x1000, False, t.id)
        if not h: continue
        buf = ctypes.c_wchar_p()
        if k.GetThreadDescription(h, ctypes.byref(buf)) >= 0 and buf.value:
            out[t.id] = buf.value
        k.CloseHandle(h)
    return out


def extra_state(ue):
    out = {"skinned": {}, "fx": {}, "widgets": {}}
    _bs_off = {}  # class chain head -> offset of UPrimitiveComponent::BoundsScale (LastRenderTime = +4, OnScreen = +8)
    def lrt_fields(o, ch):
        head = ch[0]
        if head not in _bs_off:
            try: _bs_off[head] = ue.props(ue.obj_class(o))["BoundsScale"]["offset"]
            except (KeyError, MemoryError): _bs_off[head] = None
        off = _bs_off[head]
        if off is None: return {}
        try:
            # BoundsScale (+0) | LastSubmitTime (+4) | LastRenderTime (+8) | LastRenderTimeOnScreen (+12)
            v = struct.unpack("<4f", ue.r(o + off + 4, 16))
            return {"LastSubmitTime": round(v[0], 3), "LastRenderTime": round(v[1], 3), "LastRenderTimeOnScreen": round(v[2], 3)}
        except MemoryError:
            return {}
    for _i, o in ue.iter_objects():
        try:
            if ue.obj_flags(o) & URS.RF_CDO_OR_ARCHETYPE:
                continue
            ch = ue.class_chain(ue.obj_class(o))
            if not ch:
                continue
            key = ue.obj_path(o)
            if "SkinnedMeshComponent" in ch:
                g = lambda n: (lambda v: v if not isinstance(v, dict) else None)(ue.get(o, n)) if True else None
                rec = {"class": ch[0]}
                for n in ("VisibilityBasedAnimTickOption", "bRecentlyRendered", "bNoSkeletonUpdate",
                          "bPauseAnims", "bEnableUpdateRateOptimizations", "bVisible", "bHiddenInGame"):
                    try: rec[n] = g(n)
                    except (KeyError, MemoryError): pass
                try: rec.update(lrt_fields(o, ch))
                except (KeyError, MemoryError): pass
                ph = pose_hash(ue, o)
                rec["pose"] = ph[0] if ph else None
                rec["pose_bad"] = ph[1] if ph else None
                out["skinned"][key] = rec
            elif "NiagaraComponent" in ch or "ParticleSystemComponent" in ch:
                rec = {"class": ch[0]}
                for n in ("bIsActive", "bAutoActivate", "bWasDeactivated", "bWasCompleted"):
                    try: rec[n] = ue.get(o, n)
                    except (KeyError, MemoryError): pass
                out["fx"][key] = rec
            elif "UserWidget" in ch or "WidgetComponent" in ch:
                out["widgets"][key] = ch[0]
        except MemoryError:
            continue
    return out


def dump(path):
    ue = R.UE(ue_mem.Proc(ue_mem.find_pid())) if hasattr(ue_mem, "Proc") else R.open_game()
    d = URS.Dumper(ue).dump(); d["extra"] = extra_state(ue)
    path.write_text(json.dumps(d, indent=0, default=str), encoding="utf-8")
    return d


def gpu_util(secs):
    vals, t0 = [], time.time()
    while time.time() - t0 < secs:
        r = subprocess.run(["nvidia-smi", "--query-gpu=utilization.gpu", "--format=csv,noheader,nounits"], capture_output=True, text=True)
        try: vals.append(float(r.stdout.strip()))
        except ValueError: pass
        time.sleep(0.5)
    return round(sum(vals) / len(vals), 1) if vals else -1


ap = argparse.ArgumentParser()
ap.add_argument("tag"); ap.add_argument("mode", choices=["normal", "nullrhi", "nullrhi_render"])
ap.add_argument("--cvars", default="", help="';'-separated, appended to Engine.ini [SystemSettings]")
ap.add_argument("--scene", default="menu"); ap.add_argument("--warm", type=float, default=45); ap.add_argument("--gap", type=float, default=4)
ap.add_argument("--maxfps", type=float, default=72, help="FrameRateLimit written to GameUserSettings.ini (0 = leave uncapped); restored on exit")
ap.add_argument("--direct", action="store_true", help="checkpoint scenes: boot straight into TMW_TheSpark_Persistent via a GameDefaultMap override in Engine.ini instead of pressing Enter on the main menu (the menu ignores synthetic input under -nullrhi)")
ap.add_argument("--lrt-approx", type=float, default=0, help="probe-side LastRenderTime approximation: every N ms write UWorld::TimeSeconds into LastRenderTime/OnScreen of visible skinned components (0 = off; real fix is the exporter)")
ap.add_argument("--stream-fix", action="store_true", help="nullrhi_render: zero FViewport::bIsGameRenderingEnabled (rva 0x7e69630) 2 s after start so FViewport::Draw takes its headless branch and calls UWorld::UpdateLevelStreaming(); without it streamed sublevels never load because the viewport draw path never runs under the null RHI")
ap.add_argument("--viewloc", default="", help="probe-only diagnostic 'x,y,z': keep UWorld::ViewLocationsRenderedLastFrame populated with this camera position (emulates the skipped viewport draw for streaming volumes / Niagara scalability)")
a = ap.parse_args()
od = ROOT / "captures" / "pc" / "statediff" / a.tag
shutil.rmtree(od, ignore_errors=True); od.mkdir(parents=True)
shutil.copy2(ORIG, CFG)
gus = Path(os.environ["LOCALAPPDATA"]) / "TheMidnightWalk" / "Saved" / "Config" / "Windows" / "GameUserSettings.ini"
gus_orig = ROOT / "captures" / "pc" / "GameUserSettings.ini.orig"
if not gus_orig.exists() and gus.exists():
    shutil.copy2(gus, gus_orig)
if a.maxfps and a.maxfps > 0 and gus.exists():
    import re as _re
    txt = gus.read_text(encoding="utf-8", errors="replace")
    new = _re.sub(r"(?mi)^FrameRateLimit=.*$", f"FrameRateLimit={a.maxfps:.6f}", txt)
    if new == txt and "FrameRateLimit" not in txt:
        new = txt.rstrip() + f"\nFrameRateLimit={a.maxfps:.6f}\n"
    gus.write_text(new, encoding="utf-8")
if a.cvars:
    with open(CFG, "a", encoding="utf-8") as fcfg:
        fcfg.write("\n[SystemSettings]\n" + "".join(c.strip() + "\n" for c in a.cvars.split(";") if c.strip()))
if a.direct:
    # all four checkpoints are sublevels of the chapter 1 persistent map; the game's save loader restores the
    # PlayerStartMap tag from Slot01.sav itself when the map boots (same camera as menu -> Story)
    with open(CFG, "a", encoding="utf-8") as fcfg:
        fcfg.write("\n[/Script/EngineSettings.GameMapsSettings]\nGameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent\n")
uhg.kill_game()
if a.scene == "menu":
    shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
else:
    cpt.patch_save_tag(cpt.CHECKPOINTS[a.scene][0])
cmd = [str(uhg.SHIPPING), "TheMidnightWalk", "-dx11", "-windowed", "-ResX=1280", "-ResY=720", "-nohmd", "-nosplash"]
if a.mode != "normal":
    cmd.append("-nullrhi")
res = {"tag": a.tag, "mode": a.mode, "scene": a.scene, "cvars": a.cvars, "cmd": cmd[1:], "direct": a.direct}
h, pid, flog, info = launch_hidden(cmd, od / "game.log", a.mode == "nullrhi_render")
res["patch"] = info
if a.stream_fix:
    time.sleep(2.0)
    fv = int(info["image_base"], 16) + 0x7e69630  # FViewport::bIsGameRenderingEnabled
    b4 = (ctypes.c_uint8 * 1)(); k32.ReadProcessMemory(h, fv, b4, 1, None)
    k32.WriteProcessMemory(h, fv, (ctypes.c_uint8 * 1)(0), 1, None)
    af = (ctypes.c_uint8 * 1)(); k32.ReadProcessMemory(h, fv, af, 1, None)
    info["bIsGameRenderingEnabled"] = [int(b4[0]), int(af[0])]
approx = None
viewloc = None
if a.viewloc or a.lrt_approx > 0:
    import worldtime as _wt
if a.lrt_approx > 0:
    approx = _wt.LrtApprox(h, pid, interval_ms=a.lrt_approx, start_delay=20)
    approx.start()
if a.viewloc:
    viewloc = _wt.ViewLocWriter(h, pid, [float(x) for x in a.viewloc.split(",")], interval_ms=50, start_delay=20)
    viewloc.start()
try:
    if a.scene == "menu":
        time.sleep(a.warm)
    elif a.direct:
        time.sleep(a.warm + 30)
    else:
        time.sleep(30)
        hwnd = uhg.find_hidden_hwnd(); res["hwnd_found"] = bool(hwnd)
        if hwnd:
            cpt.post_key(hwnd); time.sleep(1.8); cpt.post_key(hwnd)
        time.sleep(a.warm)
    proc = psutil.Process(pid)
    th0 = {t.id: t.user_time + t.system_time for t in proc.threads()}; c0, t0 = proc.cpu_times(), time.time()
    res["gpu_util_pct"] = gpu_util(10)
    c1, t1 = proc.cpu_times(), time.time(); th1 = {t.id: t.user_time + t.system_time for t in proc.threads()}
    res["cpu_cores"] = round((c1.user + c1.system - c0.user - c0.system) / (t1 - t0), 2)
    res["top_threads_pct"] = sorted((round(100 * (th1[k] - th0.get(k, 0)) / (t1 - t0), 1) for k in th1), reverse=True)[:8]
    _tnames = thread_names(pid)
    res["top_threads"] = [{"tid": k, "name": _tnames.get(k, ""), "pct": round(100 * (th1[k] - th0.get(k, 0)) / (t1 - t0), 1)}
                          for k in sorted(th1, key=lambda k: th1[k] - th0.get(k, 0), reverse=True)[:12]]
    res["maxfps"] = a.maxfps
    res["rss_mb"] = proc.memory_info().rss // 2**20
    A = dump(od / "scene_a.json"); time.sleep(a.gap); B = dump(od / "scene_b.json")
    res["ok"] = True
finally:
    if approx is not None:
        approx.stop(); res["lrt_approx_info"] = approx.info
    if viewloc is not None:
        viewloc.stop(); res["viewloc_info"] = viewloc.info
    hd.kernel32.TerminateProcess(h, 1); uhg.kill_game(); flog.close()
    shutil.copy2(ORIG, CFG)
    if gus_orig.exists(): shutil.copy2(gus_orig, gus)
    shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
    (od / "result.json").write_text(json.dumps(res, indent=1), encoding="utf-8")
    print(json.dumps(res, indent=1))
