# Tools: what each script does

Living page. Last updated 2026-12-16 by [deepseek 1214] (session 04: headless frame cap is in GameUserSettings.ini, not t.MaxFPS). Older, more detailed notes on the trace and PC tools:
`sessions/02_2026-12-15_deepseek-v4.1-flash-1214/HANDOFF.md` section 7. Run everything from the repo root in Git Bash.

## Headset runs
- `scripts/q.sh start '<exe>' '<args>' k=v... | end | cleanup | log [n] | env | pull <file> | shot <png> | running`:
  drives the debug Amphora app. `k=v` are Amphora settings (`wine.sync=wineserver`, `wine.env=A=1\nB=2`,
  `cache.fex=off`, ...).
- `scripts/bench_vr.sh <tag> <sg 0-4> [warm] [window] [k=v...]`: VR title scene through tmwxr, one result row in
  `captures/bench_vr.tsv` (fps, gpu_ms, gpu_mhz, game_cpu_cores, rss...). Env: `CVARS='a=1;b=2'`,
  `SCALABILITY_INI=<file>` (`scripts/Scalability.ultralow.ini` = the ultra-low preset), `TMWXR_EXTRA='A=1\nB=2'`.
- `scripts/headless_quest.sh <tag> [cpu levels] [secs] [wine.env lines...]`: game with `-nullrhi`, capped to
  72 fps (env `MAXFPS`, default 72, 0 = uncapped; written as `FrameRateLimit` in GameUserSettings.ini, see below),
  per-thread CPU at each cpuLevel -> `captures/bench/<tag>/threads.txt`. Extra args go into wine.env, so it is
  also the A/B tool for FEX settings (e.g. `FEX_PROFILESTATS=0`).
- Frame cap of the game: `FrameRateLimit` in `Saved/Config/Windows/GameUserSettings.ini` (the game's
  `ApplySettings -> SetFrameRateLimitCVar` -> `SetMaxFPS`). `t.MaxFPS=..` in `Engine.ini [SystemSettings]` is
  overwritten at startup by that and does nothing (measured: 0/40/72 identical, FrameRateLimit=40 -> GT 25%).
- For headless CPU work at 72 Hz, GameThread busy % x 13.9 ms = on-CPU per frame; the limiter itself spins ~10%
  of the GameThread's samples (getrusage/sched_yield/clock_gettime/NtYieldExecution) after one Sleep per frame.
- `scripts/threads.sh <secs>`: per-thread CPU of the running game.

## GPU: DXVK hooks (`patches/dxvk/tmw-hooks.patch`, built in `work/dxvk`, deployed by `scripts/deploy_dxvk.sh --local`)
- `TMW_HOOKS=<ini>` (live-reloaded): `profile 1`, `window <s>`, `skip <shader>`, `vsonly <shader>` (empty
  scissor: vertex work only), names like `fs.<hash>`, trailing `*` = prefix (`vsonly fs.*` = no fragment work).
- `scripts/tmw.py profile <tag> [--cvars ..] [--scal ..]`: per-draw GPU cost table on the headset.
  `scripts/tmw.py ablate <tag> --variant 'name=skip fs.x;vsonly fs.y' ...`: one session, baseline measured before
  each variant. `scripts/tmw.py report <prof.txt> --by key|fs|vs|pass`. Results also go to `captures/results.jsonl`.
- `TMW_SHADER_DIR=<dir>`: replaces a final SPIR-V module by `<name>.<fnv64>.rep.spv`; `TMW_SHADER_DUMP=1`
  dumps `<name>.<fnv64>.spv`. Dumping is verified on the device; replacing is not yet.

## CPU: FEX profiler
- `scripts/fexprof.sh <tag> [secs=15] [vr|headless]`: normal launch, simpleperf on all threads, then dumps FEX's
  JIT code buffers -> `captures/fexprof/<tag>/` (large files gitignored). Env: `SP=<screen %>` (vr, default
  6.25), `EXTRA_CVARS='a=1'`, `HOOKS_INI=<file>` (vr), `MAXFPS=<n>` (headless, default 72, 0 = uncapped),
  `CPULEVEL=<n>`, `NAMING=1` (FEX perf-map mode, cold cache; can hang the game, only for cross-checks).
  Headless mode pushes GameUserSettings.ini with `FrameRateLimit=$MAXFPS` (plus Engine.ini) and writes `pid`;
  the cap really applies only through GameUserSettings.ini.
- `python scripts/fexprof.py captures/fexprof/<tag> [--top N] [--secs 15]`: per-thread breakdown, hottest exe
  functions (RVA = start of the function in the exe's `.pdata`), and a category table (game code, DXVK, Wine,
  driver, timing/yield, FEX runtime) with cores per thread. ms per frame = cores x frame time in ms.
- `python scripts/exe_names.py <rva>... | --tsv <functions.tsv> --top N`: what a function is, from the strings
  it references (the exe has no symbols). `scripts/exe_dis.py <rva>`: disassembly. `scripts/exe_callers.py
  <rva>`: who calls it, 4 levels up.
- The exe is built from `UEAS_Release_V6` (Hazelight's UnrealEngine-Angelscript fork of UE 5.3). Stock source:
  `mod dev/ue_source/5.3.2` (partial); missing files from the GitHub mirror `Mccrae15/Unreal-engine-5.3.2`,
  branch `release`, via `curl https://raw.githubusercontent.com/Mccrae15/Unreal-engine-5.3.2/release/<path>`.
  Don't download all of UE.

## Hybrid (Branch B), PC
- `python scripts/pc/statediff.py <tag> normal|nullrhi|nullrhi_render [--scene menu|potboy_valley|the_fireplace|
  puzzle_area|midnightwalk] [--cvars 'a=1;b=2'] [--warm 45] [--gap 4] [--maxfps 72]`: launches the PC exe on the
  hidden desktop (suspended, so in-memory patches go in before any code runs), measures CPU/GPU, takes two live
  state dumps (Godot project's `ue_runtime_scene` + skinned/FX/widget extras) -> `captures/pc/statediff/<tag>/`.
  `--maxfps` (default 72, 0 = leave) writes `FrameRateLimit` into `GameUserSettings.ini` (one backup in
  `captures/pc/GameUserSettings.ini.orig`, restored on exit along with `Engine.ini` and `Slot01.sav`); without a
  cap the normal run is GPU-throttled and the null-RHI runs are uncapped, so CPU is not comparable.
  Per-thread CPU is in `result.json` `top_threads` (tid+pct; the exe sets no OS thread names).
  Skinned extras: `LastRenderTime`/`LastRenderTimeOnScreen` are read from `BoundsScale` offset +8 / +12 (private
  floats after the reflected `BoundsScale`); pose arrays are `TArray<FTransform>` candidates inside the object's
  `PropertiesSize` (ComponentSpaceTransformsArray[2] at 0x608/0x618; 96-byte vectorized FTransform, pad lanes
  ignored; scale allowed < 1e4). `pose_bad` lists rejected candidates with qnorm/scale diagnostics.
  `nullrhi_render` patches: CanEverRender static 0x80059c8/guard 0x80059cc, RHIInit je 0x23c13bb NOP, dispatch
  limits 0x8202e88; needs `--cvars 'fx.NiagaraAllowGPUParticles=0;fx.NiagaraAllowComputeShaders=0'` (else crash).
  Restores Engine.ini and Slot01.sav on exit. Details: `sessions/05_2026-12-16_quick-smart/B1_FINDINGS.md`.
  Checkpoint scenes: the main menu ignores synthetic input under null RHI (Slate null renderer), so use
  `--direct`: it appends `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/TMW_TheSpark_Persistent.TMW_TheSpark_Persistent`
  to Engine.ini and boots straight into the chapter persistent level; the game's save loader restores the
  checkpoint from Slot01.sav's PlayerStartMap tag (all four checkpoints are sublevels of that map; normal
  direct == normal menu-Enter state). `--stream-fix` (nullrhi_render only): 2 s after launch writes 0 to
  `FViewport::bIsGameRenderingEnabled` (rva 0x7e69630) so `FViewport::Draw` (rva 0x3614ec0) takes its headless
  branch and calls `UWorld::UpdateLevelStreaming` (rva 0x36a3170); without it streamed sublevels never load in
  nullrhi_render. `--lrt-approx <ms>` (scripts/pc/worldtime.py): probe-only approximation of the renderer's
  writeback; finds UWorld::TimeSeconds by layout signature and writes it into LastRenderTime/OnScreen of every
  visible SkinnedMeshComponent every N ms (over-ticks poses; the real fix is the exporter + drawn-list feedback).
  `--viewloc=x,y,z`: probe-only diagnostic; keeps `UWorld::ViewLocationsRenderedLastFrame` (world+0x110)
  populated with a camera position (allocates the TArray data with VirtualAllocEx; process is killed by the probe).
  Hybrid pieces: `hybrid/` (`tmw_launch.exe`, `tmw_export.dll`, `contract/tmw_contract.h`), design in
  `agents/reference/STATE_CONTRACT.md`.
- `python scripts/pc/worldtime.py` (module): `find_world_time(ue)` -> (address, value) of UWorld::TimeSeconds
  (4 near-equal doubles + 2 float deltas inside UWorld, verified to advance at wall rate); `LrtApprox` thread
  class used by statediff. UWorld layout anchors found so far (from normal gameplay dump): +0x110
  ViewLocationsRenderedLastFrame, +0x120 CachedViewInfoRenderedLastFrame, +0x130 LastRenderTime (double).
- `python scripts/pc/statediff_cmp.py <ref tag> <tag>...`: per-run live components/MIDs/poses/FX, skinned summary
  (tick-option histogram, recently rendered, LastRenderTime moving, pose arrays changing), and differences
  against the reference run.

## Exporter bench and session 07 tools
- `python scripts/pc/exp_bench.py <tag> <secs> <scene=potboy_valley> [KEY=VAL...]`: PC benchmark of `tmw_export.dll` in a
  checkpoint (hidden desktop; patches and always restores Engine.ini / GameUserSettings.ini / Slot01.sav; no pyc).
  `EXP_DLL=<abs path>` tests another build. Prints keyframe/delta ms, stage histogram, would-miss counters; log in
  `.oak/tmp/temp9/expb/<tag>.log` (`EXP_OUT=<dir>` overrides; session 07 used temp8). Run it as a background TASK.
- Exporter env / `tmw_export.cfg` additions: `TMW_CHECK_CACHE=1` (recompute caches the slow way, log mismatches),
  `TMW_COLD_EVERY=N` (cold tier, default 1 = off), `TMW_COLD_CHECK=1` (count what the cold tier would miss),
  `TMW_STAGES=1` (per-stage timers; default off: the ~25k QPC calls per snapshot cost ~5 ms on Quest),
  `TMW_SNAP_LOG=1` (log every snapshot; default first 10, every 100th and keyframes),
  `TMW_SNAP_FILES=1` (in continuous mode keep writing a `.tmwsnap` file per snapshot when a transport exists; default off,
  the /sdcard file write cost 9-19 ms per snapshot on Quest), `TMW_RDBENCH=1` (log the cost of one readable-range table
  rebuild at init: 4.9 ms PC, 530 ranges). A snapshot that trips an access violation in `snap_write` is now caught by the
  vectored handler, skipped, and the next snapshot is forced to be a keyframe (log line `guard: snapshot N aborted ...`).
- `python scripts/pc/xr_inject.py --port 47101 --secs 46 [--mode pulses] [--out x.json]` (session 09): synthetic XR
  feedback client = acts as the Godot app on the exporter TCP stream (needs `adb forward tcp:47101 tcp:47100` and a UE VR
  run: `VR=1 TMWXR_RES=320x336 LINGER_S=112 bash scripts/quest_hybrid.sh <tag> tick:0 220 TMW_TCP_PORT=47100
  TMW_SNAP_MS=100 TMW_VR_NORENDER=1`). Sends TmwFeedbackPacket (head/hand poses, buttons, axes; scripted yaw sweep,
  position sweep, hand motion, sticks/triggers/buttons) and logs each snapshot's POV (pos/yaw), injected state and the
  changed entities + a per-phase summary. Timeline starts at the first steady stream window (8 snaps within 1.2 s, >=6 s
  after the first snapshot; UE stalls ~9.7 s after the first burst while loading). Prints per-phase POV ranges (cm) and
  the top changed entities with component paths. `--mode pulses` = 0.5 s stick/turn/menu/RT/A presses.
- `python scripts/pc/tmwsnap_dump.py <file.tmwsnap>`: dumps header/sections/levels of a snapshot (also `parse(bytes)`). Continuous runs with a
  shm/TCP transport write no snapshot files unless `TMW_SNAP_FILES=1`.
- `python scripts/pc/parity_truth.py <truth.tmwsnap> <got.tmwsnap> [--tag T] [--out DIR] [--max-list N]` (or
  `--selftest`): parity framework L1 (reference/PARITY_FRAMEWORK.md): numeric per-component comparison of two keyframe
  snapshots (spawn set, flags/kinds, transforms, lights, levels, views, env) matched by normalised object path; writes
  `captures/parity/<tag>/{report.json,report.md}`; exit 1 on any FAIL. Checkers: SEC_ENTITY_SPAWN (sets, flags/kinds),
  SEC_TRANSFORMS, SEC_LIGHTS, SEC_LEVELS, SEC_VIEWS, SEC_ENV_STATE, SEC_SKELETONS (bone TRS + morphs), SEC_MIDS/MPCS
  (multiset of parameter tables by parent), SEC_DECALS, SEC_WIDGETS (class/z/visibility multiset), SEC_ISM_INSTANCES,
  SEC_SCENE_CAPTURES, SEC_CUSTOM_PRIM_DATA. `tmwsnap_dump.parse` now decodes all of those (`skeleton_poses`,
  `mids_tables`, `mpcs_tables`, `decals`, `widget_list`, `ism`, `capture_list`, `custom_prim`).
- `scripts/h1_coexist.sh <tag> <secs> ...` (app and UE together; `PKG`, `APP_ARGS` env), `scripts/ue_mem.sh <tag> <secs>` (UE
  alone + memory samples), `scripts/probe_amph.sh` (per-process memory of Amphora/Wine), `scripts/smaps_app.sh` (smaps of
  the app by mapping; pushed to `/data/local/tmp`), `scripts/make_hybrid_copy.sh` (robocopy of the remake into `godot_hybrid/`).
- Hybrid app: `godot_hybrid/tools/export_hybrid_apk.sh`, `split_level_loader.py`, `verify_level_split.py`, `compare_level_split.sh`,
  `mem_compare_pc.sh`.

## Hybrid (Branch B), Quest (B2)
- `scripts/quest_hybrid.sh <tag> tick:N|every:N [wait_s] [KEY=VAL...]`: pushes `out/hybrid/*` + game args, runs
  via `q.sh start`, waits `wait_s` s, pulls `export.log` + `snap.tmwsnap` into `captures/quest/<tag>/`, ends the
  session. Extra `KEY=VAL` become `wine.env` lines / `TMW_*` exporter settings (in VR mode also `tmw_export.cfg`).
  - Flat (default): `tmw_launch --inject tmw_export.dll game -dx11 -nullrhi -nohmd ...` (patched nullrhi_render).
    Needs the Godot app running `--state-tcp=47100 --state-feedback` FIRST (hooked) and `TMW_TCP_PORT=47100`.
  - `VR=1`: the game is started DIRECTLY (no launcher): `TheMidnightWalk -dx11 -vr -windowed -ResX=1280 -ResY=720
    -nosplash`. Pushes tmwxr.dll+tmwxr.json to `/sdcard/Download/amphora-test/tmwxr/` (the Quest OpenXR loader takes
    the runtime from there, not from `tmw/xr`), pushes tmw_export.dll + tmw_export.cfg to
    `/sdcard/Download/amphora-test/` (= `D:\Download\amphora-test\`, the parent of the bench dir), where tmwxr.dll
    loads `..\tmw_export.dll` from a helper thread. `TMWXR_RES=320x336` + `TMWXR_UNTHROTTLED=1` keep the UE VR render
    cheap (see below). Game args / config are files, not env: on the device `XR_*` from wine.env do not reach the
    game, `TMW_*` do.
  - VR prefix (session 09): the VR launch is its own Amphora target (settings id 10b7b3cacdbb -> prefix
    `files/amphora/prefixes/10b7b3cacdbb`) and originally had no Slot01.sav and no Engine.ini GameDefaultMap, so VR booted
    `MainMenu`. Fixed by putting the flat prefix's `[/Script/EngineSettings.GameMapsSettings] GameDefaultMap=/Game/Levels/
    TMW_TheSpark_Persistent.TMW_TheSpark_Persistent` section and `SaveGames/Slot01.sav` into the VR prefix -> VR boots
    the Spark world (export.log `world ... (TMW_TheSpark_Persistent) found`, alive=4163 levels=9).
  - VR + Godot app coexistence (session 09, s9_co_vr2/3): `PKG=com.local.tmwhybrid APP_ARGS="--hybrid --spot=0 ..."
    VR=1 TMWXR_RES=320x336 LINGER_S=70 SNAP_MS=100 UE_EXTRA="TMW_VR_NORENDER=1" bash scripts/h1_coexist.sh <tag> 25 1 170`
    (app first): app 72 fps, state ~8 Hz, tmwxr bridge attached tracking=7. Memory is tight: with the old full port app
    (com.local.themidnightwalk) the Amphora launch died / the wine session was LMK-killed at startup (free ~280 MB); use
    the hybrid app and expect MemFree 0.3-0.5 GB. `UE_EXTRA` (env) passes extra TMW_* args through h1_coexist.sh.
  - Ordering: the Godot app takes 55-90 s to load and starves the UE while loading; the UE VR path needs ~15 s alone
    to reach `xrBeginSession`, but if the Godot app is already rendering at 72 fps the UE can take minutes (q24
    stalled, q23 reached it after ~70 s). q20/q22/q23: app first works if the UE gets enough time.
- `tmwxr.dll` (`xr/tmwxr.c`, `xr/build.sh`): headless OpenXR runtime (Quest 3 HMD 1680x1760/eye, 72 Hz default, D3D11
  swapchains) + live bridge: `Local\TMWXRBridge` shm (`TmwXrBridgeState` in `tmw_contract.h`). `TMWXR_LOG`,
  `TMWXR_RES=WxH`, `TMWXR_HZ`, `TMWXR_FOV`, `TMWXR_IPD`, `TMWXR_HEIGHT`, `TMWXR_UNTHROTTLED`, `TMWXR_STATS_EVERY`.
  `tmwxr.log` `FRAMELOOP:` line every 72 ticks (++ in xrWaitFrame and xrSyncActions): ticks/wait/locviews/
  locspace/sync/poll/end counts + rate (session 09) -> which OpenXR calls the game makes per tick (norender VR:
  locspace 7/tick, sync 2/tick, poll 1/tick, wait 1, locviews 2, end 0). Once-only `first xrSyncActions call` /
  `first xrLocateViews call cap=` lines.
  With the exporter present in-process, `xrLocateViews`/`xrLocateSpace` serve the feedback XR poses (head +-IPD,
  hand aim/grip), `xrGetCurrentInteractionProfile` returns `/interaction_profiles/oculus/touch_controller`, action
  state maps UE's action names (`oculustouch_left_trigger_axis`, `_thumbstick_x/y`, `_x_click`, `_menu_click`, ...),
  `xrApplyHapticFeedback` writes a haptic request into the shm. Logs every `xrCreateAction`/`xrBind` once.
- `tmw_launch.exe` options: `--no-patch`, `--no-inject`, `--inject <dll>`, `--desktop <name>`, `--xr-json <path>`,
  `--xr-log <path>` (set `XR_RUNTIME_JSON`/`TMWXR_LOG` in the launcher's own env block for children; needed on
  Quest where `XR_*` from wine.env vanish), `-- <exe> [args]`.
- VR gameplay needs the launch args `-vr XRSystem` (session 09): the game looks for the substring `-vr XRSystem` in its
  command line (exe rva 0x49e9160). With only `-vr` it runs the flat-screen player (BP_DefaultGameModeFS / BP_PlayerFS)
  inside an OpenXR session; with `-vr XRSystem` it spawns BP_DefaultGameModeVR_C / BP_PlayerControllerVR_C / BP_PlayerVR_C
  + VRHandLeft/RightActor (comps 4506 -> 7327). A `?game=...BP_DefaultGameModeVR_C` suffix in GameDefaultMap is ignored.
  `tmwxr` xrGetActionStatePose reports pose actions active while the bridge tracks the device (needed for
  VRExpansion's GripMotionControllerComponent pose polling).
- `tmw_export.cfg` (NAME=VALUE lines next to `tmw_export.dll`): the exporter reads it at init for any variable not
  already set (`TMW_EXPORT_LOG`, `TMW_TCP_PORT`, `TMW_SNAP_MS`, `TMW_SNAP_PATH`, ...). `TMW_EXPORT_NO_VEH=1` skips
  the VEH. Unpatched (VR) mode: world search every `TMW_WORLD_EVERY` ticks (default 5), `world_usable` validated.
  `TMW_VR_NORENDER=1` (unpatched/VR mode, session 09): pretick runs the patched-mode helpers (keeps
  `FViewport::bIsGameRenderingEnabled` 0 -> no scene draw / no xrEndFrame, UpdateLevelStreaming, viewloc fill) while the
  real D3D11 RHI + OpenXR session stay up: UE ticks ~66-68/s instead of ~6/s. Logs `vr norender: bIsGameRenderingEnabled
  was 1, clearing (hit N)` when the engine re-sets it.
- Godot-side (Godot repo `tools/state_parity.py` + `project/rendering/tmw_state_scene.gd`): `--state-file=`,
  `--state-slot=`, `--state-tcp=<port>`, `--state-feedback`, `--state-log`; `state_parity.py <slug> --port --truth
  [--snap-file=|--slot=|--tcp-port=N]`; Quest app args in `/sdcard/Android/data/com.local.themidnightwalk/files/
  tmw_extra_args.txt` (one line: `--spot=0 --hide-companions --no-msaa --ue-screen-percentage=25 --state-tcp=47100
  --state-feedback --state-log`) + `tmw_render_profile.txt`, `tmw_lock_camera.txt`, `tmw_start_spot.txt`; APK:
  re-export with the FastDev export script (~80-100 s, kills adb -> restart `adb -a nodaemon server start` TASK),
  `adb install -r -g`; android ext rebuild: `bash .oak/tmp/shared/build_android.sh` (37 s; needed when C++ changes).
  Logcat tag `godot`: `TMW_STATE: hooked ...`, `TMW_STATE frame=...`, `TMW_STATE xr: ...`, `TMW_QUEST_PERF: ...`.

## Native replacements
- `native/vectorfield/`: the method's reference example (C rewrite of Niagara's `SampleVectorField`, oracle test
  `vf_test.c` that maps the game exe and calls the original kernel, `run_quest.sh` to run it on the headset
  through Amphora). Build: `work/llvm-mingw-20260721-ucrt-x86_64/bin/{x86_64,arm64ec}-w64-mingw32-clang -O2
  -ffp-contract=off`. Not hooked into the game.
