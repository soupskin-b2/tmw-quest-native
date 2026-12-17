# Session 08 handoff ([deepseek 1214], DeepSeek V4.1 Flash 1214)

Log: `SESSION.md` (same folder). Advisor answer: `advisor_resp8.txt` (Gemini "Neon", advisory only, D-009).

## Done this session
- **3.1 closed** (commits `ee1891d`, `af8b976`, `8f910c9`, `190a26a`): exporter delta snapshot on Quest UE alone, timers off:
  cold tier 16 **8.2-10.5 ms**, lossless **11.9-13.5 ms** (was 42-62); PC 3.4 ms cold / 4.2 ms lossless. The old "~13 ms rest"
  was the per-snapshot /sdcard file write (9-19 ms); stage timers cost ~5 ms on Quest by themselves (now opt-in `TMW_STAGES=1`).
  With the hybrid app connected over TCP (33 ms requested): UE delta 8-12 ms, stream 12 Hz (s8_co1) / **23.6 Hz** (s8_co2d, D-013).
- **3.2 cold tier validated on PC in motion**: `TMW_COLD_EVERY=16 TMW_COLD_CHECK=1`: potboy_valley, the_fireplace (56 xform +
  1 light + 9 skels changing per snapshot), midnightwalk (98 xform): **0 would-miss**. Default still opt-in (D: keep lossless).
- **Bug found + fixed (D-012, `f521eca`)**: the recurring `CRASH ... snap_i=4294967295 mod_rva=0x93f0` lines were the walk_build
  ccache loop reading memory freed by a transition (stale `rd_ok` range table). It killed UE once in coexistence (s8_co2,
  tick 10). Now `snap_write` runs under setjmp; VEH longjmps out, `rd_rebuild()`, next snapshot is a keyframe. `rd_rebuild`
  also runs in `comp_cache_refresh`. Verified live twice (`guard: snapshot 9/14 aborted ...`).
- **3.3 Godot hybrid app** (godot_hybrid commits `8294de6`, `ec4a702`):
  - `_connect_runtime_spawns` searched the whole tree for TMWWorldBridge every frame (no bridge in --hybrid): 1.44-1.58 ms/frame.
    `_lf_update` rebuilt light records every frame (0.58). Fixed: slice 2.08 -> 0.20 ms/frame; state driver 0.02-0.65 ms/frame.
  - prof timers (`--gd-prof`): s_conn/s_hand/s_seq/s_gdf/s_dd/s_lf, state/st_apply/st_sync/st_lv/st_cam/st_fb; perf line adds
    setup_ms (raw ~0.1) and mem_static_mb.
  - occlusion culling A/B (D-013): occluders = +575 MB PSS (540 MB anon buffer), +4 ms CPU/frame, -900 dc / -3 ms GPU.
    In `--hybrid` occlusion culling is now **off by default** (`UEGlobals.occ_culling_off`, `--occ-exact` or `--occ-max-tris=N`
    re-enables; cap 1M halves tris/memory with the same CPU). `_apply_levels` follows SEC_LEVELS for every non-persistent root.
  - Numbers (Quest sp25, `--hybrid`): alone 72 fps, proc_ms 10.7 (occluders off: 9.8-10.8, rcpu 3.1-3.2, dc 1360, App 10.8 ms);
    with UE: 70-72 fps during UE load, 67-70 during the stream window (keyframe hitches), 72 after; stream 23.5-23.6 Hz.
    Memory: Native Heap 1.37-1.44 GB, mem_static 727-821 MB, GL mtrack 1.68 GB, [anon] 540 MB only with occluders.

## Open / next
1. **Keyframe apply hitch** (~340 ms first keyframe, ~160 ms second: st_apply 75-100 ms for a 1 MB blob + st_sync ~220 ms for
   1337 `_ensure_node` + 4197 transforms). Smooth it (chunk across frames) or optimize `_ensure_node`.
2. **SEC_LEVELS-driven build**: the app still builds sublevels from the boot spot's UE_STREAMING_GROUPS (02+03+persistent);
   the_fireplace's UE has only 01_The_Crater. Build/reside by SEC_LEVELS (needs the 13-21 s build made incremental or prewarmed).
3. Native heap bisect: ~550-650 MB of the libc heap is not Godot static memory (Vulkan driver?); menu-floor smaps run.
4. Cold tier default decision is the user's (data: lossless 12-13.5 ms vs cold 8-10.5 ms Quest; check clean).
5. 3.4 Branch B items (XR loop live, VR boot, RHI-less XR session, dynamic-state driver features) and 3.6 parity framework —
   not started this session.
6. Open oddity: one PC crash the_fireplace first snapshot (walk_build+0x350 = TMW_WALK_DIFF block tail, env not set; not
   reproduced in 30+ runs; `xstack` logging in crash_filter will identify it if it recurs).

## Commands
- Coexist (default hybrid args): `PKG=com.local.tmwhybrid APP_ARGS="--hybrid --spot=0 --hide-companions --no-msaa --ue-screen-percentage=25 --state-log --state-tcp=47100 --state-feedback --gd-prof" COLD_EVERY=16 bash scripts/h1_coexist.sh <tag> 25 1 150`
  then `python .oak/tmp/temp9/co_timeline.py <tag>` for the 10 s buckets (fps, proc_ms, rcpu, state rate, VrApi App/TW).
- App alone: same with `25 0 80`; add `--occ-exact` to compare occluders on.
- APK: `cd godot_hybrid && bash tools/export_hybrid_apk.sh` (kills adb server; restart `adb -a nodaemon server start` as a TASK,
  re-connect 192.168.0.232:5555, `adb install -r -g project/builds/TMWHybrid_FastDev.apk`). Check the APK mtime changed!
- PC bench: `python scripts/pc/exp_bench.py <tag> <secs> <scene> [TMW_COLD_EVERY=16 TMW_COLD_CHECK=1 ...]`.
