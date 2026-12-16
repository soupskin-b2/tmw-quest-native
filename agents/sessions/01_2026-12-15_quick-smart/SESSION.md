# Session 01: [quick], AWS Quick (Smart mode), 2026-12-15 ~19:00-23:20

Reconstructed on 2026-12-16 by session 03 from the git history (this session left no notes of its own). The
first commits carry no agent tag; its last two (`dbfeb9f`, `28c2762`) were committed by session 02 with the body
line "Work by: [quick] (Quick Smart, previous agent)".

## What it did (commits, oldest first)
- `944d144` Original Phase 0 plan: `PLAN.md` in this folder (was in the repo root).
- `508fe6a`, `443a4ac` Turnip for Quest 3: Amphora patches, Quest KGSL GPUOBJ allocator, timestamps polled via
  WAITTIMESTAMP_CTXTID (READTIMESTAMP is denied on Horizon OS), CI build.
- `08f3ecd`, `21aa0b8` `scripts/q.sh` and `scripts/ab.sh`; first boot: the menu renders with `wine.sync=wineserver`
  (Amphora's fsync deadlocks the game).
- `eb46874`, `799fed8`, `036fd9f` Horizon's panel compositor applies swapchain alpha -> DXVK ARM64EC build with
  forced opaque alpha at present; the title screen's 3D scene renders on the Quest.
- `95bc489`, `c28b4b6` Bench and GPU trace tools; UE FXAA's sampler-gradient translation problem fixed by
  per-shader LOD-0 sampling (19.8 -> 2.8 ms).
- `9fd9e99` DXVK app profile with relaxed graphics barriers (a distance-field UAV split the base pass into 67
  render passes; now 2).
- `ce5e07a` Headless OpenXR runtime `tmwxr` (`xr/`), PC and Quest VR bench scripts.
- `dbfeb9f`, `28c2762` Flat-bench evidence; first VR results and the sp100 baseline.

Details of the state it left are in session 02's `HANDOFF.md` sections 3-5.
