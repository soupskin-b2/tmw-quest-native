status: done
What I did: Parsed all 678 shader source files under inputs/shaders (633 .gdshader, 15 .gdshaderinc, 30 compute .glsl/.glslfrag; .import files excluded) with Python 3 stdlib. Resolved res://shaders/ #include chains recursively (deduplicated per root) and counted deterministic static properties after stripping comments and #if 0 / if(false) dead code. Joined listing_tmw_dbg_shaders.txt by shader basename: token ::variant stripped, key count summed per family as JOB.md specifies. Wrote out/T01/audit.csv (678 rows) and this report.
Exact (from the inputs):
- Files: 678 rows; kinds: spatial 631 (includes ue5_sky_fog.gdshader, shader_type sky, mapped to spatial taxonomy), canvas 2, compute 30, inc 15; total own file lines 314102.
- Listing join: 425 keys, 6021 key-instances raw; 6019 instances assigned to shader files after excluding StandardMaterial3D (1894) and empty token (6); multi-shader keys count in each mentioned family per JOB.md. 101 non-StandardMaterial3D families.
- Nonzero texture_call_count rows: 666. Totals over all 678 rows (includes expanded in each root, so shared include code repeats per importer): texture_call_count 7611, texture_call_static_count 7611 (0 calls found in #if 0 or if(false) dead blocks), sampler_count 10239, discard_count 190, hint_screen_depth rows 43, cull_disabled rows 65, unused_uniform_count 474.
- Count of render_mode features: total tokens observed across files; top tokens blend_mix 601, depth_draw_opaque 580, ambient_light_disabled 577, cull_back 564, cull_disabled 65, depth_draw_never 48, unshaded 47.
Estimated / guessed:
- math_ops_estimate = arithmetic operator symbols (+,-,*,/ not exponent signs) plus calls to sqrt,pow,exp,log,normalize,cross,dot,determinant,inverse,transpose after comment/preprocessor stripping; total 623521. dynamic_branch_count counts non-constant if(...) conditions plus ?: ternaries (76941 total); loop_count counts for/while (1713 total). These are static text estimates, not SPIR-V instruction counts.
- texture_call_static_count currently equals texture_call_count because no #if 0 block or if(false){...} dead block exists in the expanded sources; #ifdef/#ifndef branches are kept as compiled-variant-dependent (not dead).
- sampler_count/unused_uniform_count are expanded per root; declared uniforms matched by identifier against code with declaration spans removed (474 never referenced).
Not done, and why: none.

## Top 30 shaders by instances * texture_call_count
| # | shader | instances | texture_calls | static_calls | instances*calls |
|---:|---|---:|---:|---:|---:|
| 1 | ue/gen/0d681e766388_lwlwlwswlclclc.gdshader | 1436 | 18 | 18 | 25848 |
| 2 | ue/m_double_normal_core.gdshader | 1781 | 6 | 6 | 10686 |
| 3 | ue/gen/0f84e9c0e07a_lwlwlwswlclclc.gdshader | 525 | 18 | 18 | 9450 |
| 4 | ue/gen/33f9f9cf482a_lwlwlwswlclclc.gdshader | 240 | 17 | 17 | 4080 |
| 5 | ue/gen/389ad4f33e8f_lwlwlwswlclclc.gdshader | 214 | 18 | 18 | 3852 |
| 6 | ue/gen/5cfb61471ccc_lwlwlwswlclclc.gdshader | 204 | 18 | 18 | 3672 |
| 7 | ue/gen/f422ac4def71_lwlwswlclclc.gdshader | 178 | 17 | 17 | 3026 |
| 8 | ue/gen/5601d18d0a61_lwlwlwswlclclc.gdshader | 143 | 17 | 17 | 2431 |
| 9 | ue/gen/c29fdccb5adc_lwlwlwswlclclc.gdshader | 109 | 18 | 18 | 1962 |
| 10 | ue/gen/e89b2ae25ea3_lwlwlwswlclclc.gdshader | 106 | 18 | 18 | 1908 |
| 11 | ue/ue_mobile_decal_box.gdshader | 205 | 7 | 7 | 1435 |
| 12 | ue/gen/86e3ead47dda_lwlwlwswlclclc.gdshader | 70 | 18 | 18 | 1260 |
| 13 | ue/gen/335802bd2945_lwlwlwswlclclc.gdshader | 41 | 16 | 16 | 656 |
| 14 | ue/M_BP_EasyFog_OneSided.gdshader | 70 | 9 | 9 | 630 |
| 15 | ue/gen/3f78c56ec20a_lwlwlwswlclclc.gdshader | 33 | 18 | 18 | 594 |
| 16 | ue/gen/cf872f0b91a7_lwlwlwswlclclc.gdshader | 31 | 18 | 18 | 558 |
| 17 | ue/gen/6cc28bc86e9f_lwlwlwswlclclc.gdshader | 20 | 18 | 18 | 360 |
| 18 | ue/gen/44bcc61cf2b5_lwsw_2s.gdshader | 49 | 7 | 7 | 343 |
| 19 | ue/gen/5f52c698341b_lwswlwlwlclclc_2s.gdshader | 21 | 15 | 15 | 315 |
| 20 | ue/gen/a12ea91d91de_lwlwswlclclc.gdshader | 21 | 15 | 15 | 315 |
| 21 | ue/gen/b5946ce0add4_lwlwlwlwswlclclc.gdshader | 14 | 19 | 19 | 266 |
| 22 | ue/M_Groundfog.gdshader | 37 | 6 | 6 | 222 |
| 23 | ue/gen/789821f2dde6_lwswswswlclclc.gdshader | 12 | 18 | 18 | 216 |
| 24 | ue/gen/5f9df47e7ba3_lwlwswlclclc.gdshader | 9 | 17 | 17 | 153 |
| 25 | ue/gen/2c9149cd725f_lwlwlwlwlclclc.gdshader | 6 | 20 | 20 | 120 |
| 26 | ue/gen/0f4ae351037a_lwlwswlclclc.gdshader | 7 | 17 | 17 | 119 |
| 27 | ue/gen/918a5c9ac447_lwlwswlwlclclc.gdshader | 7 | 16 | 16 | 112 |
| 28 | ue/gen/789821f2dde6_lwswswlwlclclc.gdshader | 6 | 18 | 18 | 108 |
| 29 | ue/gen/8d9593028d5d_lwlwlwlwswlclclc.gdshader | 5 | 21 | 21 | 105 |
| 30 | ue/gen/16f72765ac8a_lwsw.gdshader | 13 | 7 | 7 | 91 |

## Totals
| metric | total |
|---|---:|
| instances (joined shader families) | 6019 |
| sampler_count | 10239 |
| texture_call_count | 7611 |
| texture_call_static_count | 7611 |
| discard_count | 190 |
| hint_screen_depth (rows=1) | 43 |
| cull_disabled (rows=1) | 65 |
| math_ops_estimate | 623521 |
| dynamic_branch_count | 76941 |
| loop_count | 1713 |
| unused_uniform_count | 474 |
| lines | 314102 |

CSV columns: shader, kind, instances, sampler_count, texture_call_count, texture_call_static_count, discard_count, hint_screen_depth, cull_disabled, render_mode_features, math_ops_estimate, dynamic_branch_count, loop_count, unused_uniform_count, lines.
