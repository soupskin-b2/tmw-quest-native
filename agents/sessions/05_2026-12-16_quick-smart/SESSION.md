# Session 05: [quick], AWS Quick (Smart mode), 2026-12-16 ~10:57-

Working with the user through Oak. Commits are tagged `[quick]`, body "Work by: [quick] (AWS Quick, Smart mode)".

## Start
- Read session 04's D1 results. Gates (session 03 `PLAN.md` section 4): G1 fails (GPU floor 75 ms at sp100 with no
  fragment work, >= 53 ms even with an ideal multiview; RenderThread 15-23 ms/frame) -> Branch A can't reach 72 Hz
  at full resolution. G2 passes (GameThread real work 6.8 ms/frame at 72 fps). Reading notes on session 04 below.
- **User decision 11:02: the hybrid (Branch B) is acceptable in principle.** Started B.1 on the PC.

## Notes on session 04's results
- Its correction stands: `t.MaxFPS` in Engine.ini is overwritten by GameUserSettings `FrameRateLimit`; session 03's
  "GameThread 88% busy at 72 fps" headless numbers were uncapped.
- RenderThread: 0.55 cores at both 30 and 37 fps, i.e. its cost follows wall time, not frames: part of it is waiting
  that would shrink at a higher frame rate (session 04 read it the other way round). Real per-frame work is still
  over budget either way.
- Samples vs /proc/stat differ by 20-25% with `lost_count: 0`: unexplained, so ranges are reported.

## B.1 (PC): what does rendering-off lose?
See `B1_FINDINGS.md`. Tools: `scripts/pc/statediff.py`, `statediff_cmp.py`.

## End (11:22)
The user had to stop the session early. Branch B handed to DeepSeek with full control: `HANDOFF.md`.
Left open: pose check, LastRenderTime, extra CPU in forced-on mode, checkpoints, scene-capture Blueprints
(all listed in `HANDOFF.md` step 1).
