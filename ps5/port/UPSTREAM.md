# What the port takes from mkw-recomp

The PS5 port follows Adrià's mkw-recomp (adriadam10/mkw-recomp) release by release. Each section lists, for one step of
upstream, what was brought over (Taken), what was not and why (Left out), and what waits for a later change (Later),
by upstream commit. A change brought over says so where it lands: "(MKWMP, mkw-recomp <commit>)" in its comment.

Settings keep the port's `MKWMP_` prefix where upstream writes `MKW_`. The PS5 supports Mario Kart World 1.9.0; 1.8.0
is best effort: its addresses come along when upstream gives them, and only 1.9.0 is checked.

## 0.1.28 → 0.1.29

### Batch 1: small runtime fixes, no new game code (30/12/2026)

Taken:

| Upstream | What | Where |
|---|---|---|
| 6acaaa6d (#1399) | Free roam started from the title menu counts as driving: it starts only IntoRace2, which is now a race node (`RT_RACE_INTO`), and the title menu arms it (`RT_RACE_TITLE`). IntoRace2's name getter slots for 1.0.0, 1.8.0 and 1.9.0 are upstream's (1.9.0 checked by upstream on a PC, not yet on the console) | `core/boot/race_scene.c`, `version.c`, `version.h` |
| ab16be09 (part) | `race_scene_time_trial()`: from the time trial's menu until the title menu, VS or the return to the title (`RT_RACE_TT_ON`, `RT_RACE_TT_OFF`). Only the node roles and the getter; its log line leaves out the logic rate, which the port has not | `race_scene.c`, `core/base/host.h` |
| 10cb8b17 (part) | `race_scene_course()`: the course is on screen, a race and its standings after the finish | `race_scene.c`, `host.h` |
| 14fe63bb | A script line "<frame> <button> <hold> <every>" holds the button and lets it go for 6 ticks of every <every> (untimed lines only); the quick Grand Prix's last A pulses, so its results move on | `input/input_script.c` |
| 9abf9323 | "... until <node>": a line's hold ends when that phase starts, or never begins once it has | `input_script.c` |
| ddec3500 (#1463) | The quick race presses a screen's last A until the next screen starts, so the turbo cannot outrun a screen's load | `input_script.c` |
| 47f805bb (#1420) | The uniform snapshot keeps each bound range once (`MKWMP_USNAP_DEDUP`, default 1, "ab" to measure): ~39,000 bindings that are ~3,200 regions no longer go through the sort and merge. Both collectors (the submission's and the second pass's) use it; a slice of the parallel merge takes 256 ranges at least, not 1024 | `gfx/vk/mem/vk_usnap.c`, `core/base/cfg.c` |
| d40d0d89 (#1427) | The draws' transient buffers require coherent memory; the stand-in zero buffer and a capture's staging are flushed. Every host-visible memory type of an AMD GPU is coherent, so on the PS5 this changes nothing but says so | `gfx/vk/exec/vk_exec_cb.c`, `vk_exec_view.c`, `gfx/vk/mem/vk_mem_cap.c` |
| 5a4273fe (#1406) | Pipeline creation feedback gives the stage count and an array for it (a Mali driver wrote through the null pointer) | `gfx/vk/pipe/` |
| 12b913b0 (#1424) | The button icon sheet is drawn on its own thread when the icons change; the texture upload only copies the finished picture, and the old icons stay on screen meanwhile. On the PS5 the change is the DualSense's labels against a keyboard's | `ui/glyphs/glyphs.c`, `glyphs.h`, `gfx/vk/tex/vk_tex_upload.c` |
| d2faf245 | `MKWMP_FN_WATCH` names each object's first call, and one after a second without calls, past the function's line limit | `core/diag/seqwatch.c` |
| 31189077 | A test run (`--seconds`, `MKWMP_SEQ_EXIT`) ends with a log line naming the patch page's hooks the game never called | `cpu/dispatch.c`, `core/boot/patches.c`, `boot.c`, `seqwatch.c`, `host.h` |

Their tests came along, flat in `tests/runtime/` and cut to the port's code: `test_race_scene.py`,
`test_input_script_until.py`, `test_vk_usnap_collect.py`, `test_vk_exec_cb_scratch.py`, `test_glyphs.py`,
`test_dispatch_uncalled.py` (upstream's in `test_dispatch.py`, which the port has not) and `test_seqwatch_objects.py`
(likewise `test_seqwatch.py`).

Left out:

| Upstream | Why |
|---|---|
| 6acaaa6d: `race_scene_roam()`, `race_scene_races()` | Nothing in the port reads them (upstream: the Discord profile and the logic rate) |
| 31189077: the report at ctl's exit | The port's seqwatch has no ctl exit |
| 12b913b0: `input_pointer_map` | The port has no mouse pointer bindings; the rest of the file is upstream's |
| d40d0d89: three kinds of scratch memory (`MKW_SCRATCH_MEM`) | The port has one kind; it gets the coherent flag |
| bbb3fa72 (#1419), 413df8cc | Helper threads leaving or inheriting the replay's processor: every PS5 thread starts on the process's mask (`platform/ps5.c` `thread_main`), not its creator's |
| f40e9325 (#1421) | Cuts the recording chunks by cost, which the port never took (`MKW_REPLAY_PAR_COST`) |

Later:

| Upstream | Why |
|---|---|
| 9333e451 (#1410) | No serial head in the replay's chunks with 12 or more processors. To be measured on the console as a setting (`MKWMP_REPLAY_PAR_HEAD=0` with `MKWMP_AB`) before it becomes the default; its pass-hazard half needs code the port has not |

### Batch 2: the ASTC decoder (30/12/2026)

Taken:

| Upstream | What | Where |
|---|---|---|
| 276b7515 (#1428) | The 8x8 footprint (94 % of the game's ASTC texels) gets a decoder pipeline of its own, with the footprint as a specialization constant so that the driver folds the divisions by it (`pipe8`; any other footprint, or a failed `pipe8`, takes `pipe`). A block's colour quantization comes from a table (`TAB_CQ`, 9 x 112 bytes after the unquantization rows) instead of a search of up to 21 levels. Upstream: 75.5 -> 64.5 us of GPU time per M texel on an RTX 3080 Ti, bit-exact over 14 footprints. `vk_astc_release` destroys `pipe8` | `gfx/vk/tex/vk_astc.c`, `shaders/texture/astc_decode.comp` |
| 276b7515 | `tools/shaders/embed_spv.py`, which the headers named but this tree lacked, as upstream has it after the commit: the source named with / and hashed as LF, so a header made in a Windows checkout says the same | `tools/shaders/embed_spv.py` |
| 276b7515 | `runtime/gfx/vk/spv/astc_decode_spv.h` made again with it in WSL's Ubuntu 24.04, with the glslc that `ps5/build/build.sh` installs (shaderc 2023.8): `uv run tools/shaders/embed_spv.py runtime/shaders/texture/astc_decode.comp` gives the same bytes again. spirv-val passes; the two constants are SpecId 0 and 1 | `gfx/vk/spv/astc_decode_spv.h` |

The test came along as `tests/runtime/test_vk_astc.py`: the table against the specification's search, where the shader
reads it, the release of every object once, and the header against its shader's hash.

Left out:

| Upstream | Why |
|---|---|
| 276b7515: `dec_img8`, the release of the direct store's pipelines and layouts | The port has no direct store (`dec_img`, `IMAGE_OUT`): its decoder writes a buffer, and its BC1/BC7 encoders and the texpre write-back are untouched |
| 276b7515: the BC7 copy's extent and scratch allocator parts of the test | Unchanged code here, and not this commit's |
| 276b7515: nine other headers made again (framegen, HDR, temporal) | Upstream's words did not change; the port's framegen headers are other shaders. 8 of the port's 14 headers carry a source hash that matches neither the LF nor the CRLF source (`bc7_encode`, `fg_*`, `hdr_*`, `solid`), so upstream's `test_embed_spv.py` would fail here; and the WSL glslc gives other (equivalent) words than whatever made them, so remaking them would change shaders nobody asked to change |

Later:

| Upstream | Why |
|---|---|
| `test_embed_spv.py` | Once the 8 headers above are made again from their sources and checked on the console |
