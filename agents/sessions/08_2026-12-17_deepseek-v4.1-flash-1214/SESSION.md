# Session 08: [deepseek 1214], DeepSeek V4.1 Flash 1214 (2026-12-17)

Started 2026-12-17 from Oak, picking up after session 07 ([quick]).
Tag for commits: `[deepseek 1214]`, body `Work by: [deepseek 1214] (DeepSeek V4.1 Flash 1214)`.

## Task from the user
- Continue the project from the handoff in `agents/sessions/07_2026-12-17_quick-smart/HANDOFF.md`.
- User priority order: 3.1 cut the remaining ~13 ms of the exporter snapshot, then 3.2 validate the cold tier in
  a moving scene, 3.3 app to 72 fps, 3.4 remaining Branch B items, 3.6 per-component parity.
- User: "Remember to use the advisor when needed (the gemini one specified in the project docs)" - the Gemini "Neon"
  web chat in the user's Brave profile (hidden desktop, CDP 9333, chat 6ff762dd86cb6196; mechanics in session 06
  HANDOFF.md "ADVISOR" + `.oak/tmp/temp5/gem.py`, `.oak/tmp/temp6/send6.py`). Advice is advisory (D-009).

## Log
- Read AGENTS.md -> agents/README.md -> STATUS.md, DECISIONS.md, INDEX.md, session 07 HANDOFF.md + SESSION.md,
  DEVICE.md, PLAN_BRANCH_B.md, TOOLS.md.
- Session 08 folder created; adb server task started; headset reachable.

## 3.1 Exporter snapshot cost (done; commits ee1891d, af8b976, 8f910c9)
Method: added real timers around every phase (g_stg_ms[32], slots documented in tmw_snap.h; `TMW_STAGES=1`),
measured on PC (`scripts/pc/exp_bench.py`, now logs to `.oak/tmp/temp9/expb/`, passes TMW_SNAP_LOG=1) and Quest
(`LINGER_S=120 bash scripts/quest_hybrid.sh <tag> tick:0 190 TMW_TCP_PORT=47100 TMW_SNAP_MS=100 TMW_COLD_EVERY=16`).
Every change validated on PC with `TMW_CHECK_CACHE=1 TMW_COLD_CHECK=1` (must be 0 bad / 0 would-miss).

Findings (measured, in order of surprise):
1. The ~13 ms "rest" was the per-snapshot `.tmwsnap` FILE WRITE to /sdcard: fopen/fwrite/fclose = 9-19 ms on Quest
   (in continuous mode `quest_hybrid.sh` sets TMW_SNAP_PATH -> one file per snapshot). logf_ + fflush was only
   0.1-0.3 ms per snapshot. Fix: `snap_now()` streams only in continuous mode when a transport exists (shm or TCP
   listener); `TMW_SNAP_FILES=1` forces files; one-shot snapshots (TMW_SNAP_FRAME/FRAMES/DELAY/capture) keep files.
2. The STG stage timers themselves cost ~5 ms per snapshot on Quest (QPC ~200 ns under Wine/FEX x ~25k calls):
   loop 12.4-13.7 ms with timers on vs 7.2-10.3 off, same build (s8_q8 vs s8_q7). Timers now off by default.
3. `comp_cache_refresh` (every 120 snapshots) did `obj_name()` + class-chain strcmp per one of ~67k UObjects:
   41 ms PC / 149 ms Quest hitch. Now class-mask cached: ~2 ms.
4. `find_prop` was called ~15k times per snapshot; now a per-class hot property table (54 names) is resolved once
   per class pointer (check run: find_prop calls 56M -> 0.18M).
5. `assets_build_decl`, MID loop, crc32, blob assembly, tcp accept, logf were all < 0.05 ms in deltas (keyframes
   are the only place where assembly/crc matter; not a target).
6. Cold tier: one `rd_ok(obj, cpsz)` covers all in-object watches (was ~25 rd_ok per skipped entity); watches are
   sorted and overlapping ranges merged; inline compares; `cold_setup` reuses the layout key (identity keys +
   TArray headers) when unchanged and only re-reads values.

Changes (all lossless; nothing changes the wire bytes):
- snap_now file gating (above), per-snapshot log lines gated (keyframes, first 10, every 100th, check runs;
  `TMW_SNAP_LOG=1` = every snapshot), "snap_write: start/walk done" only with TMW_SNAP_LOG.
- cls_info_n: class name + type mask + hot TProp table in one probe; vobj_m (class masks) in the walk; CI_FOG /
  CI_SKY / CI_DIRLIGHT / CI_SPOTLIGHT / CI_RECTLIGHT / CI_LEVEL bits; fog/sky/light checks via mask.
- per-walk-slot entity index g_walk_eidx (validated g_ents[idx].obj == o) skips the emap probe.
- walk: cached comps validated with one rd_ok(c, 0x28) + direct header reads; whash cleared via used-slot list.
- MPC list collected in the main loop; mid_id_of hash map; widget class name asset id cache per class.
- cold tier: enc-cpsz range check, merged watches, layout reuse (see above).

Numbers (Quest, UE alone, delta snapshot, TMW_SNAP_MS=100, timers off):
- cold tier 16: 30-41 ms (start) -> 19-21 (file skip + MPC) -> 16-19 (masks etc.) -> 10.1-13.6 (timers off,
  layout reuse) -> 8.2-10.5 ms (s8_q10: walk 1.9-2.9, loop 6.0-7.9, rest ~0.3).
- lossless (cold off): 42-62 ms (session 07) -> 18.4-21 (s8_q9) -> 11.9-13.5 ms (s8_q11: walk 2.1-2.8, loop 8.8-11.0).
- PC: cold tier 7.0 -> 3.4 ms; check-mode delta 32.5 -> 14.9 ms.
- Periodic walk hitch gone (was +20 ms every 120 snapshots on Quest, refresh now ~2 ms).
- s8_co1 (app --hybrid sp25 + UE TMW_SNAP_MS=33 cold16): UE delta 8-12 ms with a TCP client connected (tcp_publish included),
  app VrApi 70-71/72 App 8.2-8.3 ms, proc_ms 15.5-16.9, rcpu 6.5-7.8, 1337 nodes, state 268 frames / 22.7 s (~12 Hz: UE tick
  60-80 ms while the app runs, ~40 ms alone) -> 3.1 closed with the app connected.

## 3.2 Cold tier in motion (PC validated)
- scripts/pc/exp_bench.py, TMW_COLD_EVERY=16 TMW_COLD_CHECK=1 (full-process everything, count what the cold path would
  miss): potboy_valley 0 would-miss (re-run s8_b10chk/b13chk/b14chk); the_fireplace 444-787 deltas, 56 xform + 1 light +
  9 skeletons changing every snapshot, 0 would-miss (s8_fp_chk2/r1-r3); midnightwalk 1341 deltas, 98 xform/snapshot,
  0 would-miss (s8_mw_chk). Cold tier stays opt-in (advisor D: keep lossless default; check-clean != proof for every trigger).
- The recurring CRASH lines with snap_i=4294967295 ("teardown noise") were a real bug: walk_build ccache loop (rva 0x93f0,
  testb 0x8(%rbx)) after rd_ok() said ok from a stale readable-range table (memory freed by a transition). One case killed
  UE itself in coexistence s8_co2 at tick 10 (level streaming). Fixed (commit f521eca): snap_write under setjmp + VEH
  longjmp -> skip snapshot + force keyframe next; rd_rebuild() in comp_cache_refresh; rd_rebuild costs 4.9 ms PC (nrd=530).
- Open: one PC crash of the_fireplace first snapshot (walk_build+0x350, pop r14 in the TMW_WALK_DIFF tail-call block),
  not reproduced in 30+ runs since (grep before any TMW_WALK_DIFF line; unexplained). Watch for it.

## 3.3 Godot app to 72 fps (in progress)
- Advisor consulted (.oak/tmp/temp9/gemini_resp8.txt; prompt in prompt8.txt). Claims checked against the repo:
  occluders = Godot OccluderInstance3D/ArrayOccluder3D (not Embree); "loop should be 0.2-0.5 ms" ignores FEX (PC 4.2 ms x ~2.4);
  keep lossless default; bisect native heap (MEMORY_STATIC vs Native Heap vs smaps) - adopted.
- App alone sp25 after strip (s8_app25): 72 fps, proc_ms 12.5-13.9, rcpu 5.9-6.2, dc 450, tris 363k, PSS 3.95 GB.
  s_conn (find_child TMWWorldBridge every frame, no bridge in --hybrid) = 1.44-1.58 ms/frame, s_lf (_lf_update rebuild) 0.58.
- Fixes (godot_hybrid 8294de6): skip world-bridge search in hybrid, _lf_update change detection, prof timers for slice
  sub-parts + state driver (boot_controller drives update(), auto_update off), perf line prints setup_ms(raw ~0.1 ms)/mem_static_mb.
  s8_app26: proc_ms 10.65-10.75, slice 0.21 (s_lf 0.16), state 0.02-0.05 ms/frame, mem_static 821 MB, Native Heap 1.37 GB.
- Occluders A/B (s8_app25noc --no-occlusion-culling): proc_ms 11.3 -> 9.8, rcpu 5.9 -> 3.2-3.6, dc 440 -> 1360, tris 361k ->
  748k, VrApi App 7.7 -> 10.7, PSS 3.97 -> 3.38 GB (the 540 MB [anon] mapping disappears, Native Heap -60 MB). So occluders:
  +575 MB, +4 ms CPU, -900 dc / -3 ms GPU. Cap option exists: --occ-max-tris=N per sublevel (s8_co1 cap 0 = 4.57M Potboy +
  3.84M Monster). s8_app26cap: cap 1M/sublevel A/B pending.
- Coexistence after the UE-crash fix: s8_co2 (before UE died at tick 10, during load): proc_ms 16.4-21.4 while UE loads.
- s8_co2b (fixed app + --occ-max-tris=1000000 + guarded exporter), state 312 frames in 17.6 s = 17.7 Hz:
  UE survived the transition (guard: snapshot 9 aborted (rva 0x94e5) -> rd_rebuild -> KEYFRAME 10, 1 MB). App during stream:
  fps 53-62, proc_ms 30-60; VrApi App 8.8-9.0 (GPU fine), TW 2.0, Stale 14-29 -> CPU starvation, not GPU. Free RAM 664 MB
  at t=94 s and app swap PSS 720 MB (libc heap 1.37 GB: 675 MB resident + 700 MB swap). GD_PROF during stream: state
  0.55-0.68 ms/frame (st_apply 0.09, st_fb 0.20-0.27, st_sync 0.40-0.49, st_lv 0.02). A 1 MB keyframe apply_blob costs
  ~65-95 ms in one frame (state=26 ms/frame avg over 16 frames) -> transition hitch. UE log: frame 8 walk=129 ms (refresh
  with rd_rebuild), deltas 11-23 ms.
- Occluder cap A/B alone (s8_app26cap --occ-max-tris=1000000): 2.03M tris, 368 instances (was 8.6M / 1884), dc 572, VrApi
  App 8.18, proc_ms 10.93, rcpu 5.95-6.06, smaps PSS 1.80 GB, [anon] 139 MB (was 540), Native Heap 1.37 GB, mem_static 773.5.
  CPU is the same as cap 0 -> the ~4 ms CPU is per-frame fixed (raycasts/buffer), not triangle count.
- s8_co2c (--no-occlusion-culling) with UE: state 332 frames in 14.1 s = 23.5 Hz (UE tick ~42 ms, near alone!), app fps
  71-72 during UE boot and 71 during the stream (keyframe hitch min 47), proc med 14.5, VrApi App 11.1, TW 2.06, Stale 1.1.
  => Decision D-013: in --hybrid occlusion culling is OFF by default (UEGlobals.occ_culling_off; --occ-exact or
  --occ-max-tris=N re-enable). Also _apply_levels now follows SEC_LEVELS for every non-persistent sublevel root
  (potboy_valley: 02_Monster_Encounter and 03_Potboy_Valley both 15 = loaded+visible+should_be_*; the_fireplace: only
  01_The_Crater, which the app does not build from spot 0 -> future: build sublevels from SEC_LEVELS).
- s8_app27 (default args = occluders off, alone sp25): dc 1360, tris 748k, proc_ms 10.79, rcpu 3.13-3.23, mem_static 727 MB,
  VrApi App 10.76, TW 0.96. s8_co2d = coexistence with default args: see below.
- Memory picture (smaps_app.sh, pushed to /data/local/tmp): Native Heap 1.37-1.44 GB (mem_static 727-821 MB -> ~550-650 MB
  is non-Godot libc: Vulkan driver etc.), GL mtrack 1.68 GB ("Graphics" 1.85 GB in meminfo), [anon] 540 MB only with
  occluders, /dev/kgsl-3d0 135-139 MB, EGL mtrack 35 MB. App's own PSS 1.67-2.25 GB depending on occluders.
- Device: 6 CPUs: 2x 1.38 GHz + 4x 1.92 GHz (the 4 fast cores carry app main+render+OpenXR and UE/Wine/FEX). simpleperf
  and taskset exist on /system/bin (not tried yet).
- s8_co2d (default args = hybrid occluders off, guarded exporter, cold tier 16): state 415 logged frames (1..420) in 17.8 s
  = 23.6 Hz; guard aborted snapshot 14 (rva 0x94e5) -> keyframe 15. App fps: 70-72 during UE load, 67-70 during the stream
  window, 72 after. Keyframe hitches: first keyframe state=16.86 ms/frame avg (~340 ms in one frame: st_apply 4.94 (~100 ms)
  + st_sync 11.11 (~220 ms for 1337 _ensure_node + 4197 transforms) + st_cam 0.56 + st_fb 2.08); keyframe 15 state=8.17
  (~160 ms: st_apply 4.27, st_sync 3.63). Next target: smooth/chunk the keyframe sync; apply_blob 1 MB = 75-100 ms.
- Advisor answer saved: agents/sessions/08_.../advisor_resp8.txt (.oak/tmp/temp9/gemini_resp8.txt). Adopted: occluder A/B (done,
  D-013), native heap bisect plan (mem_static vs Native Heap vs smaps: done partially: mem_static 727-821 MB, Native Heap
  1.37-1.44 GB, GL mtrack 1.68 GB), keep lossless cold default. Not adopted: "loop 0.2-0.5 ms" (FEX x2.4), 12 Hz alarm
  (stream is 23.6 Hz with occluders off).
