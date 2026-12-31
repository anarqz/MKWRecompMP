# What the port takes from mkw-recomp

The PS5 port follows Adrià's mkw-recomp (adriadam10/mkw-recomp) release by release. Each section lists, for one step of
upstream, what was brought over (Taken), what was not and why (Left out), and what waits for a later change (Later),
by upstream commit. A change brought over says so where it lands: "(MKWMP, mkw-recomp <commit>)" in its comment.

Settings keep the port's `MKWMP_` prefix where upstream writes `MKW_`. The PS5 supports Mario Kart World 1.9.0; 1.8.0
is best effort: its addresses come along when upstream gives them, and only 1.9.0 is checked.

## 0.1.28 → 0.1.29

Every one of the range's 101 commits (`v0.1.28..v0.1.29`, the merge a7dc0715 included) is triaged below; the round was
taken batch by batch (batches 1, 2, 3a, 3b, 4 and 5, all done), and the Status column says where each taken commit stands. Taken work that needs code from
before 0.1.28 brings it along, marked "backfill" in its batch: 14fe63bb, ab16be09 and 10cb8b17 (ancestors of v0.1.28)
in batch 1; 56b62d84, 4f3f135f and b8fcff96 (0.1.28) in batch 3a; ab8ba75f (0.1.19), 0609eaba and c0923754 (0.1.28) in batch 3b.

### Triage

| Upstream | Subject | Decision | Status |
|---|---|---|---|
| 0a596a66 | docs(changelog): 0.1.28, what XeSS needs and where it has been seen | Left out: Docs | - |
| 61044ebc | docs(changelog): 0.1.28 tested | Left out: Docs | - |
| 7ee40507 | feat(tools): syntax.py checks C in seconds; summary.py --around lists the long frames near a phase | Left out: Upstream's run, image and replay tools | - |
| 7dcf756f | fix(tools): syntax.py moves the include folders on Windows too | Left out: Upstream's run, image and replay tools | - |
| e9f049a7 | refactor(update): the update is done by recomp-update, shared with other recomps | Left out: Launcher, updates, PC setup | - |
| 3341a90d | fix(setup): an update is set up while the player plays on when the played version has no GPU in its record | Left out: Launcher, updates, PC setup | - |
| b8525a0d | test(update): update_e2e.sh installs an older package first, and checks that the server is its own | Left out: Launcher, updates, PC setup | - |
| 0bc27fb6 | feat(runner): a run whose binary turns preemption off is of no use, and stops | Left out: Upstream's run, image and replay tools | - |
| 9a883494 | test(prepare): the package carries the data the setup reads under tools/, not only its scripts | Left out: Launcher, updates, PC setup | - |
| bae7809b | fix(build): --pgo FILE keeps preemption on in one executable | Later: Trained profile (PGO): LLVM 22 profiles against clang 18; needs a console measurement | not this round |
| 8a5f6d5a | fix(aspect): the intro video's skip prompt stays on the picture with the HUD at the screen edges (#1404) | Left out: Wider than 16:9 and the screen-edge HUD: the PS5 is 16:9 | - |
| d529d862 | fix(temporal): 3-4 player views are told by the game's dispatch, so DLSS at 2160 lines no longer shows one view (#1401) (#1413) | Left out: Temporal upscalers: not in this tree | - |
| 8e1738cb | fix(temporal): Quality at 2160 lines draws the scene at 2560x1440, not 2793x1571 (#1414) (#1417) | Left out: Temporal upscalers: not in this tree | - |
| b1cf0d83 | fix(patches): 1.0.0 draws the 3D over 1440 lines when MKW_RESOLUTION asks for them (#777) (#1408) | Left out: 1.0.0 over 1440 lines | - |
| 8cc1a8e0 | fix(vk): the snapshot goes on after a zero-copy arena is refused (#1422) | Left out: vk_mem_zc.c / vk_wb_par.c: not in this tree | - |
| 163285a6 | fix(tex): the prefetch goes on near the VRAM budget, into gaps of the blocks VRAM has (#1398) | Left out: Texture prefetch: left out since 0.1.21 | - |
| bbb3fa72 | perf(vk): the replay thread's helpers run on the frame's cores (#1419) | Left out: PS5 threads start on the process mask, not their creator's | - |
| 47f805bb | perf(vk): the uniform snapshot keeps each range once (#1420) | Taken | done, batch 1 (77e00225) |
| 6b81bc0b | perf(platform): spin waits on AArch64 pause with ISB (#1405) | Left out: AArch64 only | - |
| 5a4273fe | fix(vk): pipeline creation feedback has room for every stage (#1406) | Taken | done, batch 1 (77e00225) |
| 12b913b0 | fix(glyphs): draw the button icon sheet off the render path (#1424) | Taken | done, batch 1 (77e00225) |
| 22f4a0ab | fix(hdr): on Wayland the paper white is HDR10's 203 nits, not 80 | Left out: Wayland only | - |
| a436b24a | docs(performance): the RTX 5070's run of #1399 | Left out: Docs | - |
| 2c41b015 | fix(tools): replay_ab.py compares the settings of the chunks, and refuses them in a serial replay | Left out: Upstream's run, image and replay tools | - |
| 24176714 | perf(build): the game code and the Linux runtime are compiled with a trained profile (#1412) | Later: Trained profile (PGO): LLVM 22 profiles against clang 18; needs a console measurement | not this round |
| 9333e451 | perf(vk): no serial head in the replay's chunks with 12 processors or more (#1410) | Later: A setting to measure on the console first (MKWMP_REPLAY_PAR_HEAD=0) | not this round |
| 6a1900b5 | fix(tools): replay_ab.py --par records in chunks, and says so when it does not | Left out: Upstream's run, image and replay tools | - |
| 413df8cc | fix(vk): the threads that build a pipeline library leave the replay's processor | Left out: PS5 threads start on the process mask, not their creator's | - |
| a92312a7 | refactor(vk): the write-back's workers wait with plat_pause | Left out: vk_mem_zc.c / vk_wb_par.c: not in this tree | - |
| d40d0d89 | fix(vk): the transient buffers of the draws are coherent memory (#1427) | Taken | done, batch 1 (77e00225) |
| 3164a8f1 | perf(vk): the replay records in chunks with a temporal upscaler on (#1409) | Left out: Temporal upscalers: not in this tree | - |
| 844d4358 | feat(launcher): the start screen opens in fullscreen when the player left it so | Left out: Launcher, updates, PC setup | - |
| f40e9325 | perf(vk): recording chunks are cut by cost with 12 processors too (#1421) | Left out: Chunks by cost, never taken here | - |
| 37b3dfda | perf(recomp): one pair of page marks for a row of stores, none for the stack (#1411) | Taken | done, batch 4 |
| 11b31d5a | fix(presence): the Discord profile no longer says "In the menus" while driving | Left out: Discord: no client on the console | - |
| 36cdbb92 | fix(aspect): the menus' lists are cut, and their ends copied, where a wide screen draws them (#1418) | Left out: Wider than 16:9 and the screen-edge HUD: the PS5 is 16:9 | - |
| 319fc225 | fix(tools): a run's unit has its own name, wt.py finds the main checkout, q.py takes a bare offset | Left out: Upstream's run, image and replay tools | - |
| 2629652d | feat(tools): screens.sh takes a stretch of menus in pictures, from one screen on | Left out: Upstream's run, image and replay tools | - |
| fc0256e4 | feat(tools): pgo.py train does the whole training cycle of a game version | Later: Trained profile (PGO): LLVM 22 profiles against clang 18; needs a console measurement | not this round |
| 1d7743ad | feat(hacks): a Grand Prix cup can start at the race you choose, the last one alone too (MKW_GP_RACE) | Taken | done, batch 3a |
| 74279e71 | perf(prepare): on Windows too, the game code is compiled with the trained profile (#1293) | Later: Trained profile (PGO): LLVM 22 profiles against clang 18; needs a console measurement | not this round |
| 4cf5847d | feat(tools): a run says which screen it is for and ends when it cannot get there (MKW_GOAL) | Left out: Upstream's run, image and replay tools | - |
| 9abf9323 | feat(input): a press script's hold can end at a phase ("until <node>") | Taken | done, batch 1 (77e00225) |
| 276b7515 | perf(vk): ASTC textures decoded with less GPU time (#1428) | Taken | done, batch 2 (21fd3ddb) |
| 31189077 | feat(diag): a test run ends by naming the hooks the game never called | Taken | done, batch 1 (77e00225) |
| 81643e53 | fix(tools): whether a run is needed is asked of the sources of its binary, not of this checkout's | Left out: Upstream's run, image and replay tools | - |
| 060c0c67 | perf(vk): a texture whose pages were written and whose own bytes were not is not uploaded again (#1429) | Taken | done, batch 5 |
| 52d6e80d | fix(movies): the end credits' music no longer stops and starts below 60 fps (#1178) | Taken | done, batch 3a |
| 0b5ee7e1 | feat(hacks): the end credits after any cup, and the course each cup starts on chosen in the menu | Taken | done, batch 3a |
| 20eca344 | fix(hacks): the first course of each cup is chosen by its name on the start screen too | Taken | done, batch 3a |
| 08f01788 | fix(tests): a C++ cut without the STL takes the C headers, or it fails on Windows | Left out: Windows test fix | - |
| 1fa6b017 | docs(logic-hz): read batch e3 | Left out: logic-hz reading notes | - |
| e51b0c90 | feat(hacks): finish the race, hide the HUD, the laps and the items of a race | Taken | done, batch 3b |
| 42e7ec86 | docs(logic-hz): read batch d07 | Left out: logic-hz reading notes | - |
| 5f489de7 | docs(logic-hz): read batch d08 | Left out: logic-hz reading notes | - |
| 99ddad35 | docs(logic-hz): read batch d09 | Left out: logic-hz reading notes | - |
| 7239dd6e | docs(logic-hz): read batch d10 | Left out: logic-hz reading notes | - |
| a9930f38 | docs(logic-hz): read batch d11 | Left out: logic-hz reading notes | - |
| 7c5091fd | docs(logic-hz): read batch d12 | Left out: logic-hz reading notes | - |
| 3ea82e85 | docs(logic-hz): read batch d13 | Left out: logic-hz reading notes | - |
| e0fcadbf | docs(logic-hz): read batch d14 | Left out: logic-hz reading notes | - |
| 7ca792a8 | docs(logic-hz): read batch d15 | Left out: logic-hz reading notes | - |
| 292098f4 | docs(logic-hz): read batch d16 | Left out: logic-hz reading notes | - |
| 63bbb592 | docs(logic-hz): read batch d17 | Left out: logic-hz reading notes | - |
| 0eb3e613 | docs(logic-hz): read batch d18 | Left out: logic-hz reading notes | - |
| 9f1abaa1 | docs(logic-hz): read batch d19 | Left out: logic-hz reading notes | - |
| 0bf25d6d | docs(logic-hz): read batch e2a | Left out: logic-hz reading notes | - |
| c1fa4972 | docs(logic-hz): read batch e2b | Left out: logic-hz reading notes | - |
| 4539060c | docs(logic-hz): read batch e2c | Left out: logic-hz reading notes | - |
| 605bc00f | docs(logic-hz): read batch e2d | Left out: logic-hz reading notes | - |
| 15e57fc8 | docs(logic-hz): read batch e2e | Left out: logic-hz reading notes | - |
| db85336a | docs(logic-hz): read batch e2f | Left out: logic-hz reading notes | - |
| 77c95b9c | docs(logic-hz): read batch e4 | Left out: logic-hz reading notes | - |
| cbfb0d36 | perf(release): the -noavx2 runtimes are compiled with the trained profile too | Later: Trained profile (PGO): LLVM 22 profiles against clang 18; needs a console measurement | not this round |
| 95d2461d | fix(glyphs): each split-screen player sees their own controller's buttons (#1426) | Left out: Per-player icon sheets: every PS5 pad is a PlayStation one | - |
| a7dc0715 | Merge the readings of batches d07-d19, e2a-e2f, e3 and e4 of logic-hz (#1433-#1453) | Left out: Merge of the logic-hz reading notes | - |
| 1bea808c | fix(timing): 551 more per-step counters and constants of 1.9.0 follow N | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 2e9b15a4 | fix(timing): the counters whose other half has no free register are left out whole | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 763a0e7d | fix(timing): what a counter triggers runs once above 60 Hz, and the boot no longer stops at 120 | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 2e0dc3c5 | fix(upscaler): turning the upscaler off in the menu ends its copy of the draw data (#1402) | Left out: Temporal upscalers: not in this tree | - |
| 4295e5bc | fix(timing): above 60 Hz an image is one step of its own length | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 601a9752 | fix(timing): time trial's clock and the menus' buttons are right at 120 fps | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 6cf6a0d2 | feat(tools): disasm.py takes a game version and several places at once | Left out: Upstream's run, image and replay tools | - |
| 88c521f7 | feat(tools): race_rates.py plays the same race at several frame rates and compares how long it lasts | Left out: Upstream's run, image and replay tools | - |
| 7069c617 | perf(launcher): ten frames a second while its window is in the background (#1455) | Left out: Launcher, updates, PC setup | - |
| 127833d9 | fix(aspect): the world map's icons keep their place with the HUD at the screen edges (#1093) (#1459) | Left out: Wider than 16:9 and the screen-edge HUD: the PS5 is 16:9 | - |
| ceecea4f | fix(aspect): the Knockout Tour's rally select fills a picture wider than 16:9 (#1093) (#1460) | Left out: Wider than 16:9 and the screen-edge HUD: the PS5 is 16:9 | - |
| c0fdb727 | fix(diag): priv_log writes the memory census without trace = perf (#1425, #1066) | Left out: The PC's player log | - |
| 7db312b3 | feat(graphics): a dynamic detail distance, by kind (1.8.0, 1.9.0) (#1454) | Taken | done, batch 3a |
| 7205e9b6 | fix(aspect): a split screen's countdown and FINISH are in the middle of each player's view (#1093) (#1461) | Left out: Wider than 16:9 and the screen-edge HUD: the PS5 is 16:9 | - |
| 74caedf3 | feat(boot): 120 in the Frame rate setting, a free frame rate in races with game time from the clock (1.9.0) (#1456) | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 973823a9 | fix(timing): what #1433 to #1453 left open in the counters of 1.9.0 (#1457) | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| d2faf245 | feat(diag): MKW_FN_WATCH names every object, past the function's line limit | Taken | done, batch 1 (77e00225) |
| 2f1cf4ca | feat(imagen): the pictures are compared by their worst piece, not only the whole frame's mean | Left out: Upstream's run, image and replay tools | - |
| 270e30d7 | feat(boot): the free frame rate in the menus and the loads too, and frame generation on top of it (1.9.0) | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 32aca9e9 | fix(runner): run.py at takes a leave (-PREV,NODE) from the command line again | Left out: Upstream's run, image and replay tools | - |
| 6206218b | fix(logic): landings on a new slope, and actions that ran on two images (1.9.0) (#1465) | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| 620ea853 | refactor(logic): the generated lines of 1.9.0 as logic_steps.py writes them (#1465) | Later: Free frame rate above 60 on 1.9.0 (logichz set): a round of its own | not this round |
| ddec3500 | fix(input): the quick race presses A until the next screen starts (#1463) | Taken | done, batch 1 (77e00225) |
| 6acaaa6d | fix(boot): free roam started from the title menu counts as driving (#1399) | Taken | done, batch 1 (77e00225) |
| 915b2206 | docs(changelog): 0.1.29 | Left out: Docs | - |

Taken 18, Later 16, Left out 67: 101 commits.
### Batch 1: small runtime fixes, no new game code (30/12/2026)

Taken:

| Upstream | What | Where |
|---|---|---|
| 6acaaa6d (#1399) | Free roam started from the title menu counts as driving: it starts only IntoRace2, which is now a race node (`RT_RACE_INTO`), and the title menu arms it (`RT_RACE_TITLE`). IntoRace2's name getter slots for 1.0.0, 1.8.0 and 1.9.0 are upstream's (1.9.0 checked by upstream on a PC, not yet on the console) | `core/boot/race_scene.c`, `version.c`, `version.h` |
| ab16be09 (part; backfill from before 0.1.28) | `race_scene_time_trial()`: from the time trial's menu until the title menu, VS or the return to the title (`RT_RACE_TT_ON`, `RT_RACE_TT_OFF`). Only the node roles and the getter; its log line leaves out the logic rate, which the port has not | `race_scene.c`, `core/base/host.h` |
| 10cb8b17 (part; backfill from before 0.1.28) | `race_scene_course()`: the course is on screen, a race and its standings after the finish | `race_scene.c`, `host.h` |
| 14fe63bb (backfill from before 0.1.28: 0.1.19) | A script line "<frame> <button> <hold> <every>" holds the button and lets it go for 6 ticks of every <every> (untimed lines only); the quick Grand Prix's last A pulses, so its results move on | `input/input_script.c` |
| 9abf9323 | "... until <node>": a line's hold ends when that phase starts, or never begins once it has. A line still waiting for its own start (the port's `Node*n+`, a later occurrence) is not cancelled by an earlier start of the until phase (a fix of the review, after 77e00225) | `input_script.c` |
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

Two things to know before it ships:

- **These SPIR-V words have never run anywhere.** The old header came from another glslc; this one is shaderc 2023.8's
  build of the new shader (`embed_spv.py` now writes that glslc on the header's third line, and
  `test_vk_astc.py` builds the words again where that glslc is at hand). `--probe-astc` on the console is what
  checks them against the CPU decoder.
- **The texpre write-back files are encoded again once.** `vk_astc_encoder_id` hashes the decoder's words (only the
  words: the header's comments do not count), so the first boot after this update re-encodes every console's
  write-back files. The release notes have to say so.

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

### Batch 3a: movies, credits, the Grand Prix hacks, the minimap, the detail distance (30/12/2026)

Four patch sets new to the port's 1.8.0 and 1.9.0 tables, at their end in upstream's order (`submap`, `credits`,
`movierate`, `lodread`; `test_patches_order.py` keeps the released ones in place), each original word as the port's
`sha256:` prefix of upstream's. gen.py checked all 27 sites against the 1.9.0 game and made the game's C again in 32 s;
1.8.0's come along unchecked. The patch page's new hosts sit where the port had nothing: 0xb00-0xb9f (the 20 readers'
pointers), 0xc00-0xc30 (movies), 0xc70 (detail distance).

Taken:

| Upstream | What | Where |
|---|---|---|
| 52d6e80d (#1178) | The full-screen movies and the end credits' names keep real time below 60 fps (set `movierate`, `MKWMP_MOVIE_RATE_PATCH`, on): a movie takes the frame's ticks in pictures, two at most, with 16 MiB of the decoder's work memory for its player's second picture. Without upstream's page marks (`mem_mark`: the port has no `MKW_PAGE_MARKS`, and neither the stack frame nor the credits' page is GPU memory) and without 74caedf3's 120 Hz branch: the interval is the present's | `core/boot/movie_rate.c`, `movie_rate.h` (new), `patches.c`, the tables |
| 4f3f135f (backfill from 0.1.28) | Hide free roam's minimap (`MKWMP_HIDE_FREE_MAP`, Hacks tab, off; set `submap`, one word) | the tables, `cfg.c`, `settings_tabs.cpp` |
| 0b5ee7e1, 20eca344 | The end credits after any cup (`MKWMP_SHOW_CREDITS`, Hacks tab, off; set `credits`: `cmp w8, w9` becomes `cmp w8, w8`), and the first course of each cup chosen in the Hacks tab by its English name (`row_gp_course`) | the tables, `cfg.c`, `settings_tabs.cpp` |
| 56b62d84 (classic.c part; backfill from 0.1.28) | `MKWMP_GP_COURSE`: every cup starts on that course (`gp_first_course`); a name that is not a course of the archive is logged and left alone | `core/hacks/classic.c`, `cfg.c` |
| 1d7743ad | `MKWMP_GP_RACE` (Hacks tab, 1-4): every cup starts at that race, its course list cut in place (`gp_from_race`) | `classic.c`, `cfg.c`, `settings_tabs.cpp` |
| b8fcff96 (backfill from 0.1.28; #1355), 7db312b3 (#1454) | The detail distance live on 1.8.0 and 1.9.0 (the preparation method's vtable slot, `lod_prepare_slot` / `_fn`; 1.9.0 reads `LODDistanceRatio` and never uses it, so the setting did nothing there), and `dynamic` (set `lodread`, `MKWMP_LOD_READ`, on: each of the 20 readers of the factor loads its own from the patch page; simpler models from 1/8 of the console's distance, objects drawn from half of it up while frames come late). A split race's players come from the controller applet's last answer (`ov_hid_players`, new in `sdk/ov/ov_input.c`), where upstream counts the views of the replay's frame (`vk_exec_frame_views`, a shadow census the port has not): after a split race, a race of one counts 30 fps as on time until the game shows the applet again | `core/boot/lod_distance.c` (new), `version.c`, `version.h`, `boot.c`, `patches.c`, `sdk/fs/romfs_res.c` (`detail_ratio`), `cfg.c`, `settings_tabs.cpp`, `host.h` |
| the texts of all of these | Every new menu text and the Detail distance's new description in the port's 20 languages, from upstream's own translations (`UI_MENU_TEX_QUALITY_DYNAMIC` only as the detail distance's "Dynamic") | `i18n/ui/*.po`, `mkw.pot`, `gfx/nvn/host/ui_text.h` |

The tests came along as `test_movie_rate.py`, `test_lod_distance.py`, `test_patches_credits.py`,
`test_patches_submap.py`, `test_patches_order.py`, `test_settings_gp_course.py` and two cases in `test_classic.py`. The
site tests read the port's `sha256:` words; the patch page for `movierate`'s comes from the `curves` set (the port has no
`fpcam`).

Left out:

| Upstream | Why |
|---|---|
| b8fcff96, 7db312b3: the detail distance's 6 and 8 (3x and 4x) | Up to 4 (2x the console's) on the PS5's GPU; the code still takes up to 8 from mkwmp.ini |
| 4f3f135f: 1.0.0's site, and its move of 1.0.0's `uiproj` and `pointer` sets | The PS5 plays 1.9.0 (1.8.0 best effort); the port's 1.0.0 table has neither set |
| 4f3f135f: the test against a game's copy | gen.py checks every site's word against the game on each build |
| 0b5ee7e1, 1d7743ad, 7db312b3: the whole-tab test of `settings_tabs.cpp` | The port has no test of the whole tab; the courses' row has its own |

Not seen yet: none of this has run on the console. To check there: the credits after a cup below 60 fps (no silences),
a cup started at race 4 and on another course, the minimap gone, and `dynamic` in a race of one and of four.
### Batch 3b: the race's hacks, the controller pairs, players 2 to 4 (30/12/2026)

Two patch sets at the end of the port's 1.8.0 and 1.9.0 tables, in upstream's order: `racehacks` (4 sites, on) and
`hidehud` (1 site, off until F7 hides the HUD). That makes 16 sets, `RT_MAX_PATCH_SETS` exactly: the next batch that
brings a set has to raise the limit (`core/boot/gamelib.h`, which the game code's id hashes). gen.py checked the 5 new
sites against the 1.9.0 game (gen 31 s). Their hosts take the free 0xbc0-0xbe0 of the patch page.

Taken:

| Upstream | What | Where |
|---|---|---|
| e51b0c90 | Four Hacks rows, 1.8.0 and 1.9.0: finish the race (`MKWMP_FINISH_KEY`, F6, `ctl finish`), its laps (`MKWMP_LAPS`, 1-9 on a course of 3), the items (`MKWMP_ITEMS`), and hide the HUD (`MKWMP_HUD_KEY`, F7, `ctl hud`). As upstream: `hacks_apply()` is `!hacks_locked() && !MKWMP_LAN && !race_scene_time_trial()`, `hide_hud` shows the HUD under the lock, the input pairs listen to nothing under it, and the four rows are greyed with `locked_next`. Without the page marks of the laps and the roulette's mask (`mem_mark`: no GPU memory, see the fixes after this batch) | `core/hacks/race.c`, `hide_hud.c` (new), `version.c`, `version.h`, `boot.c`, `patches.c`, `nvn_api_obj.c`, `ctl.c`, `cfg.c`, `settings_tabs.cpp`, the tables |
| e51b0c90: `ui_layout_name` | hide_hud.c finds its layouts by name: upstream's signature code of the screen-edge HUD (`hud_layout_sig`) and only the 25 layouts hide_hud.c names (22 hidden, the world map and the two pause menus), the same in 1.8.0 and 1.9.0 and none sharing a signature with another layout. No screen-edge HUD | `core/boot/hud_layouts.c` (new), `host.h` |
| ab8ba75f (backfill from 0.1.19), e51b0c90 | The hacks' keys on the controller (`MKWMP_HACK_PAD`, Hacks tab): the modifier with ZR turbo, ZL freeze, R one frame, X finish, L the HUD, each only while its hack is on; the pair never reaches the game, the modifier alone does. On the PS5 the modifier is L3 only (`off|lstick`, default `lstick`): Minus is the touch pad, which opens the menu by itself, and the row names the DualSense's R2, L2, R1 (two PS5 texts made from upstream's translations by those names). L3 + R3 stays the performance overlay's. DS5Experience binds no button (its pad filter turns ZR/ZL into A/B with "R2 accelerates", after the pairs are taken). So Turbo's hold and toggle and the Freeze keys row come back on the PS5, which had dropped them for want of a key | `input/input.c`, `input.h`, `input_map.c`, `input_sdl.c`, `cfg.c`, `settings_tabs.cpp` |
| 0609eaba (backfill from 0.1.28), c0923754 (its row, 0.1.28) | Players 2 to 4 keep their Smart Steering, Auto-Accelerate and Tilt Controls (`MKWMP_KEEP_PLAYERS`, at start; the profile's `local-players.txt`). Without 8b6c156f's benchmark | `core/hacks/keep_players.c` (new), `version.c`, `version.h`, `boot.c`, `cfg.c`, `settings_tabs.cpp` |
| the texts of all of these | Every new menu text in the port's 20 languages from upstream's translations, and `UI_MENU_HACK_PAD_L3`, `UI_MENU_HACK_PAD_DESC_PS5` from them with ZR, ZL, R as R2, L2, R1 | `i18n/ui/*.po`, `mkw.pot`, `gfx/nvn/host/ui_text.h` |

The lock in the PS5 build: MKWRecompMP's built-in plugin (`native/probe`, compiled in by `tools/build/build.py --plugin`,
which writes `builtin_plugins.c`; `plugin.c` `load_builtin` starts it with the API table `api_template`, whose
`.hacks_lock` is `core/hacks/lock.c` `hacks_lock`) keeps that pointer (`backend_plugin.c` `hacks_set_runtime`, as
`hacks.c` `g_lock`), calls `g_lock(1)` going online and once a second while online (`decide_now`) and `g_lock(0)` when
the player leaves (`hacks_offline`). Every hack of this batch reads `hacks_locked()`.

Tests: `test_race_hacks.py`, `test_hide_hud.py`, `test_keep_players.py` (upstream's, MKWMP_ keys and the port's
`sha256:` site words), `test_hud_layouts.py`, `test_hack_pairs.py` and `test_settings_hacks_lock.py`. The lock's cases:
no finish by key or ctl, the laps back to 3 before an online race and kept there, the game's items for every choice,
the HUD shown and F7 and `ctl hud` refused, every pair the game's, every live row greyed.

Left out:

| Upstream | Why |
|---|---|
| e51b0c90, ab8ba75f: `binds_page.cpp`'s F2-F7, `ov_probe.c`'s gate case, `tools/run/vpad.py` | The port's remapping page keeps no F keys for the hacks; the probe's case is `test_hack_pairs.py` here; no virtual pad on the PS5 |
| e51b0c90: its README rows for `MKW_HUD_POSITION` | No screen-edge HUD in the port |

To know: `native/probe/src/hacks.h` (outside ps5/, not touched) still says the PS5 port has none of these hacks; it
counts on the runtime's lock for them, which this batch gives the PS5. Finish (X) and the HUD (L) name the game's
buttons in their descriptions: Square and L1 on a DualSense. Not seen on the console yet: F6 or L3 + Square in a race,
the laps, each item choice, L3 + L1 in a race and in photo mode, players 2 to 4 kept, and all of them refused online.
### Fixes after batch 3b (30/12/2026, from Fable's review of d073a366 and 6f6961d9)

- **The "until" fix of d073a366 was too broad** (`input/input_script.c`): it also kept lines waiting for their node's
  first start, which upstream cancels, so MKWMP_QUICK_RACE's `PartsSelectEx+180 A 4320000 90 until VSStageSelect`
  would pulse A for hours if VSStageSelect came first. Only a line waiting for a later start (`Node*n+`, n > 1) is
  left alone now; test "until first, node later".
- **The detail distance on 1.9.0, neutral for those who had it.** The setting's default is "2", the console's 1x (the
  scale is the game's LODDistanceRatio, 2 in 1.0.0; the row shows it halved), and `mkwmp.ini.ps5` sets none. But the
  Quality presets wrote 1, 1.5, 3 or 4, which 1.9.0 never applied before batch 3a (it reads LODDistanceRatio and does
  not use it): players on Low, Medium, High or Ultra would have got 0.5x to 2x LOD, unmeasured on the PS5. On the PS5
  the presets leave it at 2 now, and a value a preset wrote (Quality still on that preset) goes back to 2 once, at
  start (`lod_distance.c` `detail_from_preset`); a value chosen in the row turns Quality to Custom, so it stays, and so
  does `dynamic`.
- **Online, stricter than upstream (PS5 only).** While the hacks' lock is held: the detail distance is the console's
  for every reader (a fixed value scales all 20, and nothing proves them all draw-only; `dynamic` stays, it scales only
  the two kinds that draw), and the end credits' set `credits` is off (`lock.c` `hacks_lock_poll`, once per present:
  nobody checked that the Knockout Tour's ceremony does not share main+0x1d5f380, and a player watching the credits
  alone after an online tour would be kicked as idle). Both come back when the lock is released. Tests for both.
- **The `mem_mark` calls** left out of `movie_rate.c` (`host_movie_room`, `host_credits_count`), `classic.c`
  `live_scan` and `race.c` (the laps and the roulette's mask) stay out: batch 4 brings no `mem_mark` (upstream's marks
  answer all its write tracking, and its check mode wants every host write marked), and the port's soft write watch is
  asked about GPU memory only, which none of those writes is.
- **MKWMP_GP_RACE 3 or 4** leaves its cups' groups fewer than LIVE_MIN slots, so Classic does not switch them live,
  as upstream: harmless online, which plays no Grand Prix cups.
### Fixes after Fable's review of b26c9866 and 1c43ca6f (30/12/2026)

- **The shortcuts' texts on a DualSense.** Switch X is the west button, Square, in the Xbox layout that
  MKWMP_PAD_LAYOUT=auto picks for a DualSense (`sdl_ps5.c` labels east Circle, so `pad_east_a` is 0), and north,
  Triangle, in the Nintendo one (`input_map.c` NINTENDO_PADS / XBOX_PADS); L is L1. On the PS5 the Finish and Hide the
  HUD rows are "... shortcut" and say L3 + Square / L1, the Freeze keys row says L3 + L2 / R1 instead of F3 / F4, and
  the shortcuts' row names Square and L1 too: five new `_PS5` texts and one longer one in the 20 languages, written
  here (not upstream's). Each says it needs Controller shortcuts on, as nothing else triggers them on a console.
- **Greyed under the lock (PS5):** Show credits (the set is off then) and Detail distance (the console's applies then).
- **The detail distance's reset is now one real reset (PS5):** at the first start of 2.1.11 any stored value other
  than 2 becomes 2, and `MKWMP_LOD_RESET=1` (Graphics section) marks it done, so what the player sets afterwards
  stays. Quality follows by itself (the menu shows the preset the four values match, Custom otherwise). The earlier
  check of the Quality key against its preset's value is gone, and so is the detail row's Custom write.
- `race.c` `finish_asked` tests `hacks_apply()` too; `lock.c` ends with a newline.
- **Left as it is:** a press script's line that waits for a later start (`Node*n+`, n > 1) of its node keeps its hold
  through an "until" phase that comes before that start, so if that phase never comes again it holds (and pulses)
  for its whole length. Telling "this until belongs to the line's cup" from "an earlier one" needs the until phase's
  occurrence too (`until Node*n`): not small, and no script in ps5/ uses `*n` (only the tests).
### Nits left by that review (31/12/2026)

- **The shortcuts' row names Triangle too** (`UI_MENU_HACK_PAD_DESC_PS5`): "Square finishes the race (Triangle with the
  Nintendo button layout)", as the Finish row says, in the 20 languages with each one's own words from that row.
- **zh-Hant says 一幀 for "one more frame"** in that row, as its Freeze keys row does (it said 一格).
- **`detail_reset_once` when mkwmp.ini is not written** is tested: the start plays at the console's distance, and the
  next one, finding the old file, resets and tries to save again (`test_lod_distance.py`, "unsaved").
### Batch 4: the page marks of a row of stores (31/12/2026)

The port's soft write watch (`ps5_write_watch = 1` in `mkwmp.ini.ps5`) is upstream's page marks under another name:
every store of the game's code marks the 4 KiB pages of its first and last byte (`cpu.h` `WW_MARK` in `ST8`-`ST128`),
and only the Vulkan back end reads the marks, for GPU memory. So upstream's merge of them applies as it is.

Taken:

| Upstream | What | Where |
|---|---|---|
| 37b3dfda | The stores through one base register in a row of plain instructions share one pair of marks, of their lowest and highest byte, set after the last of them; a store through SP, or through X29 where the function keeps it as its frame pointer, marks nothing. A row ends at a label, a patched site, a span's bounds, a control transfer, a barrier, an atomic or a store-release. `marks.py` as upstream's, with the port's `WW_MARK` (inside its atomics and `DC ZVA`) also ending a row; `RT_MARK` is the mark of one byte's page on `WW_MARK`'s table, `UST8`-`UST128` the stores without a mark | `recomp/marks.py` (new), `gen.py`, `runtime/cpu/cpu.h`, `simd.h` |
| its test | Upstream's cases, plus the port's lifter on real words (portable SIMD, as `gen.py`'s), planned, built against `cpu.h` with the soft watch on and run on host memory; `gen.py`'s `Emitter` on a function with a loop's label and a patched site | `tests/translator/test_marks.py` |

The planned stores and marks also build with the PS5 toolchain's own flags (`-Werror`). Not measured on the console:
upstream's numbers (the marks a third of the game code's instructions, more than half its stores) are a PC's. To
check there: the textures that change in a race (the minimap, the item roulette, the course's animated ones) still
change, and MKWMP_WW_CHECK=1 finds no texture the watch missed.

Left out:

| Upstream | Why |
|---|---|
| 37b3dfda: its README's MKW_PAGE_MARKS=check | The port has no check mode of the marks; MKWMP_WW_CHECK=1 hashes the tracked textures instead |

### Batch 5: textures kept when only their neighbours or the same bytes were written (31/12/2026)

The write watch answers by whole pages. A texture rarely starts or ends on one, so a write to its neighbour there
uploaded it again (deswizzled, and for ASTC decoded and encoded again on the GPU), and so did the game loading over a
live texture what it already held. Each upload now keeps two hashes of the storage, of its bytes on the pages it shares
and of all of them, and a check that finds its pages written compares them first. Neither batch adds a patch set, so
RT_MAX_PATCH_SETS stays as it is (the handoff note saying they needed it raised was wrong).

Taken:

| Upstream | What | Where |
|---|---|---|
| 060c0c67 | `vk_tex_keep.c` as upstream's, on 4 KiB pages (the soft watch's and the generation table's), `MKWMP_TEX_KEEP` (on; 0 uploads as before). The hashes count only when the storage held still from the hash to the end of the upload's read: the watch is asked again after the read (`upload` now wraps `upload_` and calls `tex_keep_read`), and an ASTC the GPU did not decode drops them. `make_fresh` and `make_fresh_snap` ask `tex_kept` before `ww_check_tex`, so MKWMP_WW_CHECK=1 still checks a kept texture. The perf line counts what was kept | `runtime/gfx/vk/tex/vk_tex_keep.c` (new), `vk_tex_upload.c`, `vk_tex_internal.h`, `vk_tex_slots.c`, `core/base/cfg.c` |
| 060c0c67: `mem_io_over` | The list of reads into guest memory in flight (64 slots, then every range counts while any is past them): a file read is marked before (`mem_thaw`) and after it, not while the kernel writes, so a hash taken meanwhile cannot be trusted. `mem_io_begin` thaws and lists, `mem_io_end` marks (`mem_host_wrote`) and then unlists, around `fs_host.c` `host_read_at`, RomFS `read_at` and its memory and package copies | `core/memory/memory.c`, `core/base/host.h`, `sdk/fs/fs_host.c`, `sdk/fs/romfs.c` |
| its test | Upstream's cases through the port's `make_fresh` and `make_fresh_snap`, both with MKWMP_WW_CHECK=1 too; the list of reads on its own | `tests/runtime/test_vk_tex_keep.py` |

The changed files build with the PS5 toolchain's own flags. Not measured on the console (upstream's counts, 7,137 kept
neighbour checks and 2,815 repeated loads in four races, are a PC's). To check there: `MKWMP_TRACE` with perf shows
the kept counts on the re-upload line; the race's changing textures still change; MKWMP_WW_CHECK=1 finds no miss.

Left out:

| Upstream | Why |
|---|---|
| 060c0c67: `tex_keep_gen` / `tex_keep_made`, the creation hash | Taken from the ASTC alpha cache (`vk_tex_alpha.c`), which the port does not have: a texture over 64 KiB gets its whole hash at its second upload instead of its first |
| 060c0c67: the prefetch's and `vk_texture_host_rewrote`'s calls | The port has neither |
| 060c0c67: `mem_io_*` keeping swap and udmabuf pages in place | The port has neither; its list only answers `mem_io_over` |
| its test's 16 KiB pages | The soft watch's pages are 4 KiB |
