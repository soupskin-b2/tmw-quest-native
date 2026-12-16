#!/usr/bin/env python3
"""Does the PC game keep running (world loaded, game logic ticking) with world rendering off?

    python scripts/pc/headless_probe.py <tag> <mode> [warm_s=45]
      mode: normal | noworld (Engine.ini [SystemSettings] ShowFlag.Rendering=0) | nullrhi (-nullrhi)
Runs on the hidden desktop (flat, -nohmd). Measures process CPU (cores, top threads by CPU time) and GPU
utilisation over 10 s, then dumps the live UE scene twice (tools/ue_runtime_scene.py from the Godot project)
and counts scene components whose state changed between the dumps (= the world is ticking).
Output: captures/pc/headless/<tag>/{probe.json, scene_a.json, scene_b.json, game.log}
"""
import json, os, shutil, subprocess, sys, time
from pathlib import Path

import psutil

TMW = Path(r"C:\Users\sussy\Documents\mod dev\the_midnight_walk")
sys.path.insert(0, str(TMW / "tools"))
import capture_pc_truth as cpt  # noqa: E402
import hidden_desktop as hd  # noqa: E402
from ue_hidden_game import SHIPPING, kill_game  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
CFG = Path(os.environ["LOCALAPPDATA"]) / "TheMidnightWalk" / "Saved" / "Config" / "Windows" / "Engine.ini"
ORIG = ROOT / "captures" / "pc" / "Engine.ini.orig"

tag, mode = sys.argv[1], sys.argv[2]
warm = float(sys.argv[3]) if len(sys.argv) > 3 else 45.0
od = ROOT / "captures" / "pc" / "headless" / tag
shutil.rmtree(od, ignore_errors=True); od.mkdir(parents=True)


def gpu_util(secs):
    out = subprocess.run(["nvidia-smi", "--query-gpu=utilization.gpu", "--format=csv,noheader,nounits",
                          "-lms", "500"], capture_output=True, text=True, timeout=secs + 5) if False else None
    vals, t0 = [], time.time()
    while time.time() - t0 < secs:
        r = subprocess.run(["nvidia-smi", "--query-gpu=utilization.gpu", "--format=csv,noheader,nounits"],
                           capture_output=True, text=True)
        try:
            vals.append(float(r.stdout.strip()))
        except ValueError:
            pass
        time.sleep(0.5)
    return sum(vals) / len(vals) if vals else -1


def dump(path):
    r = subprocess.run([sys.executable, str(TMW / "tools" / "ue_runtime_scene.py"), str(path)],
                       capture_output=True, text=True, cwd=str(TMW / "tools"), timeout=300)
    print(r.stdout.strip()[-400:], r.stderr.strip()[-400:])
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else None


shutil.copy2(ORIG, CFG)
if mode == "noworld":
    with open(CFG, "a", encoding="utf-8") as f:
        f.write("\n[SystemSettings]\nShowFlag.Rendering=0\n")
shutil.copy2(cpt.BAK_PATH, cpt.SAVE_PATH)
kill_game()
cmd = [str(SHIPPING), "TheMidnightWalk", "-dx11", "-windowed", "-ResX=1280", "-ResY=720", "-nohmd", "-nosplash"]
if mode == "nullrhi":
    cmd.append("-nullrhi")
res = {"tag": tag, "mode": mode, "cmd": cmd}
p = hd.HiddenProcess(cmd, od / "game.log")
try:
    time.sleep(warm)
    if p.wait(0.1) is not None:
        res["exited_early"] = True
        raise SystemExit("game exited during warm-up")
    pid = next(x.pid for x in psutil.process_iter(["name"]) if (x.info["name"] or "").lower().startswith("themidnightwalk-win64"))
    proc = psutil.Process(pid)
    th0 = {t.id: t.user_time + t.system_time for t in proc.threads()}
    c0, t0 = proc.cpu_times(), time.time()
    res["gpu_util_pct"] = gpu_util(10)
    c1, t1 = proc.cpu_times(), time.time()
    th1 = {t.id: t.user_time + t.system_time for t in proc.threads()}
    secs = t1 - t0
    res["cpu_cores"] = round((c1.user + c1.system - c0.user - c0.system) / secs, 2)
    res["top_threads_pct"] = sorted((round(100 * (th1[k] - th0.get(k, 0)) / secs, 1) for k in th1), reverse=True)[:8]
    res["rss_mb"] = proc.memory_info().rss // 2**20
    a = dump(od / "scene_a.json"); time.sleep(4); b = dump(od / "scene_b.json")
    if a and b:
        def key(c):
            return (c.get("level"), c.get("owner"), c.get("name"))
        ma = {key(c): json.dumps(c, sort_keys=True, default=str) for c in a["components"]}
        mb = {key(c): json.dumps(c, sort_keys=True, default=str) for c in b["components"]}
        res["components"] = [len(ma), len(mb)]
        res["changed"] = sum(1 for k in ma if k in mb and ma[k] != mb[k])
        res["added_removed"] = [len(set(mb) - set(ma)), len(set(ma) - set(mb))]
        res["changed_examples"] = [list(map(str, k)) for k in ma if k in mb and ma[k] != mb[k]][:8]
finally:
    p.kill(); kill_game()
    shutil.copy2(ORIG, CFG)
    (od / "probe.json").write_text(json.dumps(res, indent=1), encoding="utf-8")
    print(json.dumps(res, indent=1))
