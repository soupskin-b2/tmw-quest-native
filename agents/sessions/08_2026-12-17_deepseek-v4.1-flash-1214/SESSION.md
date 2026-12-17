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
