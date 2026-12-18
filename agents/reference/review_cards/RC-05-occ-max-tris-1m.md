# RC-05 - occluder triangle cap 1M per sublevel (`--occ-max-tris=1000000`)
status: pending (only relevant with `--occ-exact`, i.e. not the `--hybrid` default)
where: `--occ-max-tris=N` CLI arg, `level_occluders.gd` (`max_sub_tris`, sorted by size, skips an occluder that does
not fit).

the change (one sentence): cap the occluder meshes at 1M triangles per sublevel (largest first).
affected: occlusion accuracy only (fewer occluders = less culled, never wrong culling); measured with the A/B
s8_app26cap at sp25, Quest: 8.6M -> 2.03M occluder tris, 1884 -> 368 instances.
gain: PSS -375 MB (anon occlusion buffer 540 -> 139 MB), mem_static 821 -> 773.5 MB; draw calls 451 -> 572
(vs 1360 with no occluders); GPU App 7.8 -> 8.18 ms; CPU the same as full occluders (proc 10.9, rcpu 6.0).
switch to turn it off: omit `--occ-max-tris` (cap 0 = all occluders).
