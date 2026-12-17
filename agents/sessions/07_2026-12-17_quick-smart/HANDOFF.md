# HANDOFF - session 07 ([quick], AWS Quick Smart, 2026-12-17): pickup for [deepseek 1214]

Written when Quick was about to be cut off. Read in this order: `agents/STATUS.md` (one page: where things stand),
`agents/DECISIONS.md` (what was decided and why, with evidence), this file (what to do next, how, traps), then the
tail of `SESSION.md` (chronological log). Plan/architecture: `agents/reference/PLAN_BRANCH_B.md`, contract:
`agents/reference/STATE_CONTRACT.md`, tools: `agents/reference/TOOLS.md`, device rules: `agents/reference/DEVICE.md`.

## 0. The user's requirements (do not forget; they are the acceptance test)

- Port The Midnight Walk (UE 5.3 exe, Wine/FEX on Quest 3) to Quest 3. HARD: native 1680x1760/eye, 72 Hz, no
  AppSW/reprojection. Visuals as close to PCVR as possible: lossless optimisations first, then small LABELLED lossy
  changes that the user approves. Input and headset must behave like the PCVR game with a Quest 3 attached.
- NO interpolation, NO skimping: everything native at the rate a normal game would run. (The idea of Godot reading the
  live head pose every vsync and drawing the latest UE snapshot with no extrapolation is the only "latency" trick in scope.)
- Parity must be checked PER COMPONENT with maths (transforms, lights, materials, skeleton poses, FX state, ...), plus
  a human-approval review for every lossy change. The old remake only did full-screenshot parity, which the user calls
  "stupid in design at its core". NOT BUILT YET (see 3.6). Early ideas: `sessions/01_*/PLAN.md`, `DIRECTION.md` (5C).
- Clean and elegant project, docs restructured: `STATUS.md` / `DECISIONS.md` / `INDEX.md` now exist (session 07). Keep
  them current; session folders are history (never rewrite them).
- Terminology agreed with the user: "Godot remake" = repo `the_midnight_walk` (standalone port with its own game
  logic + `EXACT_PCVR` renderer). "Godot hybrid" = the design of this repo: the unmodified UE exe runs the game in
  memory-patched `nullrhi_render` mode and Godot only renders from the per-frame snapshot stream (Godot owns no game state).
  Do not mix them up (Quick did once and the user corrected it).

## 1. What session 07 did (all committed, nothing pushed)

Outer repo `tmw_quest_native` (commits `d04dc49`, `0a0ddc8`, `d435b19`, + the docs commit that contains this file):
1. Coexistence measurements on the headset (remake app and UE together) -> `captures/quest/h1_*`; scripts
   `scripts/h1_coexist.sh`, `scripts/ue_mem.sh`, `scripts/probe_amph.sh`, `scripts/smaps_app.sh`.
2. `godot_hybrid/` = separate copy of the remake (nested git repo, ignored by the outer repo; commits `eeda8a4`,
   `9166d1c`, `8f21f3c`, `08244bc`): `spark_slice.gd` (6779 lines) split into `project/level/` (13-module `extends`
   chain, verified byte-identical blocks + identical node trees), `--hybrid` flag strips live runtime / flow graphs /
   collision, own Android package `com.local.tmwhybrid`.
3. UE-side exporter made 3-10x faster, losslessly (commit `0a0ddc8`) plus an opt-in "cold tier" (`d435b19`).

### Measured (Quest 3, native 1680x1760/eye, EXACT_PCVR, no MSAA, Potboy Valley)

| thing | before | after |
|---|---|---|
| Godot app alone, remake as-is | 40-42 fps, phys 11-33 ms, PSS 5.3 GB | - |
| Godot app alone, `--hybrid` | - | 50 fps, App 18.0 ms, phys 0.1 ms, PSS 4.25 GB |
| UE process memory | (earlier wrong claim 2.9 GB) | ~0.93 GB PSS (+0.1 GB wine) - RAM is NOT the blocker |
| Exporter delta snapshot, PC (4197 comps) | 80 ms | 10.4 ms lossless, 7.0 ms with cold tier |
| Exporter delta snapshot, Quest (UE alone) | 208-246 ms | 42-62 ms lossless, 32-41 ms cold tier (8 samples only) |

RETRACTED claims (do not repeat): "RAM wall: app+UE do not fit" (UE is ~1 GB); "state stream stalls after 13-20 s"
(the last frame coincides with UE being stopped; UE needs ~80 s to boot).

## 2. State of the working tree / device at handoff

- Outer repo clean except session 06's untracked `captures/quest/q*` (not mine). `godot_hybrid` nested repo clean.
- `out/` is gitignored. `out/hybrid/tmw_export.dll` = current source (rebuilt with `bash hybrid/build.sh`);
  `out/hybrid/tmw_export.base.dll` = the pre-session-07 exporter (for A/B). Rebuild after any pull.
- Headset: no game/app running, Amphora session ended, `/sdcard/Download/amphora-test/tmw/` holds the latest dll/launcher +
  cfg, leftover snapshots removed, `com.mantasylum.keepalive` alive (pid seen 29270; never touch it). Both
  `com.local.themidnightwalk` (remake) and `com.local.tmwhybrid` (hybrid, 5 packs under its `files/`, chmod 644) installed.
- The hidden Brave of the Gemini advisor ("Neon", chat `6ff762dd86cb6196`) was closed. Its answer is in
  `.oak/tmp/temp8/gemini_resp7.txt` (reviewed; adopted/not adopted lists are in DECISIONS.md D-009).
- adb server TASK may still be running in Oak; if `adb devices` is empty: `adb -a nodaemon server start` as a TASK, then
  `adb connect 192.168.0.232:5555`, `export MSYS_NO_PATHCONV=1`.

## 3. NEXT (in the user's priority order; the user asked for 3.1 first)

### 3.1 Cut the remaining ~13 ms of the exporter snapshot (user request, not started)
After the cold tier the Quest snapshot is `walk 3 + loop 16 + ~13` ms (32 ms). The 13 ms "rest" is everything in
`snap_write` outside the component loop. Candidates, in the order I would attack them (all HYPOTHESES until measured:
add `STG()` timers around each, run `scripts/pc/exp_bench.py` then the Quest):
1. `logf_` flushes the log file on every call (`fflush`) and `snap_write` logs 3-4 lines per snapshot (`snap_write: start`,
   `walk done`, `snap stages`, the long `snapshot ...` line) - file I/O under Wine/FEX on the headset is probably
   expensive. Log only the first N snapshots and then every 100th (keep the cold tier/cache-check lines).
2. `assets_build_decl()` scans all ~4700 assets on every snapshot to find new ones: keep an index of "not yet declared"
   (append on `asset_id` creation; clear on keyframe/world reset).
3. The MPC loop after the component loop walks the whole walk list (`for i<num` with `cls_info`): collect MPCs in
   `comp_cache_refresh` (they already sit in `g_slow`) and loop that list.
4. `crc32_buf` is byte-wise over the whole blob (keyframe = MBs): slice-by-8, or skip it for the shm/TCP path if the
   consumer does not verify it (check `tmw_state_bridge.cpp` first).
5. `ent_sweep()` loops all entities every snapshot (cheap on PC, measure on Quest); `walk_build` re-validates 4200 cached
   components with `vobj()` every snapshot (3 ms on Quest) - could validate on the cold schedule only.
6. Blob assembly: `calloc(total)` + memcpy of every section + `tcp_publish` + `shm_publish`: reuse one buffer.
Method: always re-run `TMW_CHECK_CACHE=1` (+ `TMW_COLD_CHECK=1` for the cold tier) on PC after each change: they must
report 0 mismatches / 0 would-miss. Then measure on the headset UE-alone (`scripts/ue_mem.sh <tag> 110`, or
`quest_hybrid.sh <tag> tick:0 110 TMW_TCP_PORT=47100 TMW_SNAP_MS=100 [TMW_COLD_EVERY=16]`), and with the Godot app connected.
Goal: snapshot cost low enough that UE's GameThread (6.8 ms/frame at 72 fps) is not starved; the snapshot runs ON the
GameThread, so every ms counts twice. Decide then whether real dirty tracking (hooking SetComponentToWorld /
render-state-dirty) is still needed. Also: `TMW_SNAP_MS=33` (30 Hz) is what the app asks; 72 Hz state needs ~14 ms
total per snapshot or a second thread (reads are racy but the cold tier already assumes raw reads are fine).

### 3.2 Validate the cold tier in a MOVING scene, then make it the default
Only validated in the idle Potboy checkpoint (0 misses in 1956 snapshots). Run `TMW_COLD_CHECK=1` in a monster
encounter / puzzle checkpoint (`exp_bench.py <tag> 100 <scene>`; scenes: keys of `CHECKPOINTS` in
`the_midnight_walk/tools/capture_pc_truth.py`: potboy_valley, the_fireplace, midnightwalk; puzzle_area cannot snap without
the overlay). Unwatched bits can lag up to N-1 snapshots: list any new miss kind in the check output (`cold miss:` lines
print the changed spawn-record words) and add a watch for it. Do not default it on without the user's OK (it is a
behaviour-neutral optimisation only if the check is clean).

### 3.3 Godot app to 72 fps (13.9 ms) - currently 50 fps / 18 ms with `--hybrid`
- Stream only the sublevels UE has loaded (the app still builds 02_Monster_Encounter etc.: Potboy 27.5 s, Monster 17.8 s).
  Bind Godot sublevel residency to UE's `SEC_LEVELS`.
- Find the 1.45 GB native heap (not logic!): run `scripts/smaps_app.sh` + Godot Performance monitors
  (MEMORY_STATIC, RENDER_TEXTURE_MEM_USED). Suspects: Vulkan driver allocations, exact occluder data
  (TMW_OCC_EXACT 4.95M tris + 4.3M neighbour), three sublevels resident.
- Measure occluder cost; `QUEST_PERF_STATUS.md` in the remake: main menu 9.4 ms GPU stable 72; heavy scene 21-22 ms.
- Dynamic actors that only the removed world bridge bound are not driven any more (bridge_bound=0): write a light
  registry fed by the snapshot (`object_path_id`/`primary_asset_id` -> node). The calls to replace are listed in
  SESSION.md (`list_visual_bindings`, `get_streaming_levels`, `bind_visual_component_in`, ... in `level_spawns.gd`,
  `level_streaming.gd`, `rendering/tmw_state_scene.gd`).
- `SparkSlice` node name is looked up by `boot_controller.gd`, `tmw_live_runtime.gd`, `tmw_state_scene.gd`: move to a group (TODO).
- A C++ batch transform driver only if the GDScript apply loop costs > ~1.5 ms (measure first).

### 3.4 Remaining Branch B items (from session 06, unchanged; see PLAN_BRANCH_B.md "Order of work")
XR feedback loop live on Quest (launch the Godot app FIRST); VR-mode UE boots into MainMenu not gameplay; UE's VR path
needs a real RHI (`xrCreateSession` never called under -nullrhi); 72 fps budget with Godot + UE; dynamic-state driver
features (skeleton poses/morphs, spawns/despawns, MID/MPC params, light photometry, env, FX, ISM, widgets).

### 3.5 Menu screenshot caveat
`h1_menu` counters (dc=9, tris=18k) look too small for the full main menu; I never looked at a screenshot of that run.

### 3.6 Per-component parity framework + human review cards (user requirement, NOT started)
Spec first (one page in `reference/`), then build: per component type a numeric check against the PC truth snapshot
(transform error, light photometrics, skeleton bone TRS, MID params, FX active/age, visibility sets), a tolerance and a
report; lossy changes get a review card (before/after crop, numbers, the single change) that the user approves.
The user allowed bulk help from the `swe-main` swarm (GitHub `soupskin-b2/swe-main`, up to 10 agents; issue fields Swarm
yes/no, Repository `swe-*`, Branch, Effort; scratch repo from `swe-template`; wait for the `swe git sync` Action to be
green before opening the issue; follow-ups as issue comments; gh is logged in as `soupskin-b2`). Not used yet - good
for this and for the dynamic-state driver features.

## 4. How to run things (exact)

- PC exporter bench (hidden desktop, restores Engine.ini/GameUserSettings/Slot01.sav, no pyc):
  `python scripts/pc/exp_bench.py <tag> <secs> potboy_valley [KEY=VAL ...]`, `EXP_DLL=<abs path>` to test another
  build. Prints keyframe/delta ms, last stage histogram, walk list, would-miss counters; log in `.oak/tmp/temp8/expb/<tag>.log`.
  Build to a side folder: `x86_64-w64-mingw32-gcc -O2 -std=gnu11 -Icontract -shared -static -static-libgcc -o <dll> tmw_export.c -lpsapi -lws2_32` (in `hybrid/`; gcc on PATH).
  Run benches as TASKs (`TASK action=new`), NOT inline: inline EXECUTE calls running 90 s+ got cut when the connection
  blipped (twice), and `grep`/`tasklist` on a live bench log hung once.
- Exporter env/cfg (also `tmw_export.cfg` on the device): `TMW_SNAP_MS`, `TMW_SNAP_EVERY`, `TMW_KEYFRAME_EVERY`,
  `TMW_CHECK_CACHE=1` (recompute cached ids/props/classes, log mismatches), `TMW_COLD_EVERY=N` (default 1 = off),
  `TMW_COLD_CHECK=1` (process fully, count what the cold tier would miss; prints `cold miss:` lines).
- Quest UE alone: `bash scripts/ue_mem.sh <tag> 110` (samples memory, logs lmkd); UE + app: `bash scripts/h1_coexist.sh`
  (`PKG`, `APP_ARGS` env; app `com.local.tmwhybrid` args `--hybrid --spot=0 ... --state-tcp=47100 --state-feedback`).
  After every headset run: `bash scripts/q.sh end; bash scripts/q.sh cleanup`.
- Hybrid APK: `cd godot_hybrid && bash tools/export_hybrid_apk.sh` (~100 s; unset ANDROID_HOME/ANDROID_SDK_ROOT first;
  it runs `adb kill-server` -> restart the adb TASK; then `adb install -r -g`). Editor binary:
  `C:/Users/sussy/Documents/mod dev/godot_472_tmw/bin/godot.windows.editor.x86_64.exe`; pass `MSYS_NO_PATHCONV=1`
  with `res://` args.
- Level-split verification: `godot_hybrid/tools/verify_level_split.py`, `compare_level_split.sh` (node-tree dump diff).

## 5. TRAPS / RULES

- `godot_hybrid/project/assets` is a DIRECTORY JUNCTION to the remake's 44 GB assets. Never delete/clean
  `godot_hybrid` with anything that follows junctions; `rmdir` the junction first.
- New app package => asset packs must be `chmod 644` (0640 -> `early-mount` false, scene fails to load), also
  `tmw_extra_args.txt`. Packs were copied ON the headset with `adb shell cp` (11.5 GB, ~21 s).
- Never `adb reboot`; never touch `com.mantasylum.keepalive` (the OS may kill it during the app's sublevel streaming - check after runs).
- `tools/ue_hidden_game.py` / `hidden_desktop.py` (remake repo) inject RenderDoc's `rdtrig.dll` via CreateRemoteThread:
  Windows Defender flags/quarantines the `.pyc`. Expected, not malware. They were NOT copied into godot_hybrid;
  `exp_bench.py` sets `sys.dont_write_bytecode`. Never modify the game install on disk.
- File edit error "user-mapped section open (os error 1224)" is transient (a build/scan holds the file): retry the edit.
- Oak: `TASK` only exists inside `run_python_on_device`; chained `sleep` is blocked in EXECUTE (use until-loops).
- Commit tag `[quick]` / `[deepseek 1214]` + body `Work by: ...`; do not push; Godot-remake repo: only own files.
- Unverified in session 07: UE death in `h1_hyb_b` (no lmkd line, not reproduced); app+UE together only run ~25 s each
  (UE boots in ~80 s), so contention numbers are thin.
