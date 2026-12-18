# RC-04 - Android default: occlusion rays per thread 1024
status: pending
where: `godot_hybrid/project/ui/boot_controller.gd` `occ_rays := 1024 if OS.has_feature("android") else -1`
(`--occ-rays=N` overrides; 2048 opt-out = the previous value).
the change (one sentence): the occlusion buffer uses 1024 rays per worker thread (x6 threads = 6144 rays) instead of
2048 (12k rays): a coarser occlusion buffer.
affected: only with occlusion culling ON, which is not the `--hybrid` default (RC-01). Lossy in occlusion accuracy only
(never wrong culling; may miss some occluded geometry).
numeric loss: from the code comment: "identical visual occlusion & slightly lower GPU time" (measured in the remake
before session 08); re-check with the `R-geo`/L4 frame diff at `--occ-exact --occ-rays=1024` vs `2048`.
gain: Embree render-thread CPU -2.5 to -3.7 ms (10.1 -> 6.4 ms) in the standalone remake measurement.
switch to turn it off: `--occ-rays=2048`.
