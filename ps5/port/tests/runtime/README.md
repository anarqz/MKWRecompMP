# tests/runtime

Pieces of `runtime/` built alone: audio, controllers, memory caps, settings and the menu's texts.

| File | What it checks |
|---|---|
| `test_ui_text.py` | The menu's text catalogs (`i18n/`): the English template has every id of `ui_text.h`, each `.po` is up to date with it, and each translation keeps the English's printf conversions in order (a swapped `%s`/`%d` would make printf read the wrong argument) |
| `test_switch2.py` | The Switch 2 controllers' Bluetooth LE protocol (`runtime/input/switch2_proto.h`): mkw-neo's test (`t_switch2.c`, reports recorded from real Joy-Con 2s) built against our copy |
| `test_cfg.py` | Every setting the in-game menu writes to `mkwmp.ini` is a key `runtime/core/base/cfg.c` reads back (#168: `HDR` was dropped as unknown) |
| `test_defaults.py` | The memory caps a player gets with nothing set (`runtime/gfx/vk/device/vk_defaults.c`), built alone and checked on the GPUs players reported: the Radeon 660M keeps its measured caps, a large discrete GPU is not held to them (issue #31) |
| `test_gfx9_block_ca.py` | The GFX9 RADV guard on block-view COLOR_ATTACHMENT (`runtime/gfx/vk/tex/vk_tex_gfx9.c`), built alone: RADV's pre-RDNA maxImageDimension3D of 2048 skips COLOR_ATTACHMENT for a 3D block-compressed image with mips and depth in blocks (the shape addrlib's swizzle filter empties into a SIGTRAP, the Vega 7 crash of #385), and RDNA, other drivers, 2D, one mip and shallow depth keep their block views |
| `test_lazy_pool.py` | Lazy Vulkan pool backing (`vk_mem_back.c`), built with the allocation stubbed: failed backing counts once and successful backing publishes the buffer without counting a failure |
| `test_audio_update.py` | The actual audren RequestUpdate parser (`runtime/audio/audren.c`, its section cut out and built alone) with synthetic REV11/REV15 records: zeroed unused slots cannot reset playing voice 0, freed slots stop, reused slots reset and output status stays with its slot |
| `test_adpcm.py` | DSP-ADPCM voices (`runtime/audio/audio_mixer.c`, its voice decoding cut out and built alone) against an exact decode of random buffers (`t_adpcm.c`): with a context on every buffer, loops included, the output is the exact decode; without contexts at most a few samples differ (a slot refilled before the walk decoded its last samples); high pitch and sample rate cross more than 128 input samples at once; each sample is decoded about once (#331) |
| `test_power.py` | Xbox pads on Linux's xone driver (`runtime/input/linux_power.c`, built alone with `t_power.c`): the sysfs level band reads as High/Medium/Low, never a percent; charging, full, no battery pack (wired) and per-pad order; a non-Xbox pad never takes an Xbox level; the laptop battery is ignored |
| `test_nup.py` | The runtime's `.nup` reader (`runtime/sdk/fs/nup.c`, built alone with `t_nup.c`) against the setup's (`tools/prepare/nup.py`) on packages of several titles, as Eglantine's `--pack-nup` writes the base game and an update: the same files, the update's over the base's, its ExeFS whole, DLC and the table's order ignored, a package of one title as before |
| `test_framegen.py` | Frame generation's factor (`runtime/gfx/vk/device/vk_framegen.c`, its selector cut out and built alone with the display stubbed): the 120 fps target (60 x2, 30 x4) on 60-240 Hz and fractional refreshes, the swapchain's room, the uneven-refresh note with and without VRR, movies and turbo, and the existing Automatic and fixed factors |
| `test_scene_order.py` | The haze map's draw waits for the main view's scene block (`core/boot/scene_order.c`, whole, with a game made of a few words of memory): ready, late, never there, another pass, `MKWMP_SCENE_ORDER=0` |
| `test_path_score.py` | The score of a stretch of the course against its paths (`core/boot/path_score.c`): the results' hash on a made-up course is the game's, and both patch tables send the one call to its slot |
| `test_curve_thin.py` | Which samples of a recorded curve to keep (`core/boot/curve_thin.c`): within the tolerance, the budget, NaNs, and every patched call goes to its kind's slot |
| `test_main_crash.py` | The crash report (`core/boot/main.c`): a second thread that faults meanwhile waits for it, a fault inside it ends it, and the lifted function of an address |
| `test_fps_auto.py` | `MKWMP_FPS=auto`'s controller (`core/boot/fps_auto.c`) on model frame series: steady intervals, stalls, frames the pacer catches up, the way back to a faster interval |
| `test_kernel_svc.py` | Thread SVCs (`core/kernel/kernel_svc.c`) against Atmosphère's: a new thread starts with its creator's FPCR, core masks and ideal cores |
| `test_hostfn.py` | What `call_original` runs under a plugin's override (`cpu/hostfn.c`): the runtime's own replacement of that name when it has one, the game's function otherwise |
| `test_classic.py` | Classic Grand Prix (`core/hacks/classic.c`): a place its scan found is checked again before it is written, and pages the game frees meanwhile are left out; (mkw-recomp 0.1.29) the first course and the first race of a cup |
| `test_romfs_mods.py` | Mods over the RomFS (`sdk/fs/romfs.c`): one that does not fit this copy of the game is left out with a log line and the next still loads |
| `test_fs_host_nested.py` | Folders inside the save that are not the game's are not listed (`sdk/fs/fs_host.c`) |
| `test_ov_math.py` | The host `powf` (`sdk/ov/powf_usual.h`): a hash of a million results that were the SDK's bits, and the cases left to the SDK |
| `test_ov_mem.py` | The host `memset` (`sdk/ov/ov_mem.c`): exactly the bytes asked, and what it wrote reported |
| `test_ov_media.py` | Decoded Opus keeps the audio tag of its input (`sdk/ov/ov_media.c`), a failed decode tags nothing |
| `test_audio_route.py` | (MKWMP) The plugins' sound routes (`audio/audio_route.c`): patterns and exclusions, refusals, the ring's modes, catch-up and overflow |
| `test_audio_tags.py` | Music, effects and voices told apart by the file the samples came from (`audio/audio_tags.c`): names, BARS archives, copies and the page bitmap |
| `test_audio_mixer_depth.py` | The order the submixes are folded in (`audio/audio_mixer.c` `mix_depths`), splitters and loops included |
| `test_audio_reverb.py` | Reverb3d's 5.1 centre output (`audio/audio_reverb.c`) |
| `test_audio_reverb_early.py` | Reverb3d's surround early reflections: each delay tap to its channel and the LFE |
| `test_tex_deswizzle.py` | Block-linear copies (`gfx/nvn/tex/tex_deswizzle.c`) byte by byte against a reference written from the layout, partial GOBs and boxes included |
| `test_vk_submit_retry.py` | A submission refused for lack of memory is made again (`gfx/vk/device/vk_submit_retry.c`), up to 5 s; another error is returned at once |
| `test_vk_exec_par_late.py` | A chunk thread late from a finished job takes nothing of the next (`gfx/vk/exec/vk_exec_par.c` `take_chunks`) |
| `test_vk_exec_rt.py` | Which targets count as recently rendered, so that a draw may be skipped while its pipeline builds, and an sRGB or UNORM descriptor's own view format (`gfx/vk/exec/vk_exec_rt.c`) |
| `test_vk_mem_upload_oom.py` | A staging buffer that finds memory full waits for no lock whose holder waits for it (`vk_mem_upload.c`, `vk_sync.c`, `vk_mem_log.c`, `vk_texture.c`), the locks scripted |
| `test_vk_tex_keep.py` | (mkw-recomp 060c0c67) A texture whose pages were written and whose own bytes were not keeps its image (`gfx/vk/tex/vk_tex_keep.c` through `vk_tex_upload.c`'s `make_fresh` and `make_fresh_snap`): neighbours, the same bytes again, a storage torn while it goes up or read into by a file, 200 000 random writes; and the list of reads in flight (`core/memory/memory.c` `mem_io_*`) |
| `test_vk_texture.py` | sRGB and UNORM descriptors of one address share one image, and which entry a slot shows (`gfx/vk/tex/vk_texture.c`, `vk_tex_alias.c`, `vk_tex_slots.c`) |
| `test_race_scene.py` | (mkw-recomp 0.1.29) Whether somebody is driving, from the sequence nodes (`core/boot/race_scene.c` whole, `version.c`'s table): free roam from the title menu (IntoRace2 alone), by its own node, a Grand Prix from its countdown, the course on screen at the standings, the time trial from its menu to the title |
| `test_input_script_until.py` | (mkw-recomp 0.1.29) A press script's `until <node>` and `<every>` (`input/input_script.c`): a hold ends at its phase, one not begun never does (nor one waiting for its node's first start), one waiting for a later start is kept for it, the pulse only on untimed lines, every quick race line parses |
| `test_vk_usnap_collect.py` | (mkw-recomp 0.1.29) The uniform snapshot keeps each range once (`gfx/vk/mem/vk_usnap.c` `collect_add`, `MKWMP_USNAP_DEDUP`), nothing remembered from the submission before, the same set past the table's size |
| `test_vk_exec_cb_scratch.py` | (mkw-recomp 0.1.29) The draws' transient buffers require coherent memory (`gfx/vk/exec/vk_exec_cb.c` `scratch`) |
| `test_glyphs.py` | (mkw-recomp 0.1.29) The button icon sheet is drawn off the render path (`ui/glyphs/glyphs.c`): a change starts a thread, the old icons stay until its picture is whole, the upload only copies it |
| `test_movie_rate.py` | (mkw-recomp 0.1.29) The full-screen movies and the credits' names on frames of two ticks (`core/boot/movie_rate.c`), and the set `movierate`'s sites: each a `bl` to its host function on the patch page |
| `test_lod_distance.py` | (mkw-recomp 0.1.29) The detail distance (`core/boot/lod_distance.c` whole): half the setting on the game's own factor, live; `dynamic`'s factors per reader, 30 fps on time with three or four players; the slot left alone when it is not the method; (ps5) the console's distance under the hacks' lock (`dynamic` stays), and the one reset of 2.1.11 (any stored value back to the console's, `MKWMP_LOD_RESET` after it) |
| `test_patches_credits.py`, `test_patches_submap.py` | (mkw-recomp 0.1.29) The sets `credits` (the credits after any cup) and `submap` (no free roam minimap) in the 1.8.0 and 1.9.0 tables: off by default, their one site each |
| `test_patches_order.py` | (mkw-recomp 0.1.29) The sets of the last release keep their place in each table, a new one goes at the end, no more than `RT_MAX_PATCH_SETS` |
| `test_race_hacks.py` | (mkw-recomp e51b0c90) A race's hacks (`core/hacks/race.c` whole): F6 and `ctl finish` finish everyone once, the laps of a course of 3, the items of each choice; none in a time trial, over LAN or under the hacks' lock (laps back at 3, the game's own items); the set `racehacks`'s sites against the version rows |
| `test_hide_hud.py` | (mkw-recomp e51b0c90) The hidden HUD (`core/hacks/hide_hud.c` whole) over model layouts: F7, the map and the pause menus, the site live only while hidden; under the hacks' lock F7 and `ctl hud` hide nothing; every name it uses is in `core/boot/hud_layouts.c`; the set `hidehud`'s site |
| `test_hud_layouts.py` | (mkw-recomp e51b0c90) A layout's signature (`core/boot/hud_layouts.c`) over a model pane tree, as upstream's `recomp/hud_layouts.py` computes it: clones and panes below depth 3 change nothing |
| `test_keep_players.py` | (mkw-recomp 0609eaba) Players 2 to 4's choices (`core/hacks/keep_players.c` whole): kept, given back at the next start, bad lines ignored, all slots or none |
| `test_hack_pairs.py` | (mkw-recomp ab8ba75f, e51b0c90) The hacks' controller pairs (`input/input_map.c` `input_hack_gate`, `input/input.c` `hack_listening`): the PS5's L3 + R2, L2, R1, X, L, no Minus there, L3 + R3 left to the overlay; under the hacks' lock every pair is the game's |
| `test_lock_credits.py` | (ps5) The end credits' set off while the hacks' lock is held and back as it was after (`core/hacks/lock.c` `hacks_lock_poll`) |
| `test_settings_hacks_lock.py` | Every live hack's row in the Hacks tab is greyed out under the hacks' lock (`locked_next`), PS5 and PC; (ps5) Show credits and Detail distance too |
| `test_settings_gp_course.py` | (mkw-recomp 0.1.29) The Hacks tab's first course of each cup: 30 courses and the cup's own, under their English names |
| `test_dispatch_uncalled.py` | (mkw-recomp 0.1.29) The patch page's hooks a test run never called (`cpu/dispatch.c` `rt_host_uncalled`) |
| `test_vk_astc.py` | (mkw-recomp 0.1.29) The ASTC decoder (`gfx/vk/tex/vk_astc.c`): the colour quantization table is the specification's search it replaces, where the shader reads it; the release destroys every pipeline once, the 8x8 one's too; the SPIR-V header is its shader's |
| `test_seqwatch_objects.py` | (mkw-recomp 0.1.29) `MKWMP_FN_WATCH` names every object past the function's line limit (`core/diag/seqwatch.c` `fn_new_object`) |

C sources the tests here build with the compiler at hand and run:

| File | Built by | What it checks |
|---|---|---|
| `t_switch2.c` | `test_switch2.py` | The Switch 2 controllers' protocol (`runtime/input/switch2_proto.h`): from seedds/mkw-neo (MIT), with reports and replies recorded from a left and a right Joy-Con 2 |
| `t_audio_update.c` | `test_audio_update.py` | Voice slots in RequestUpdate: `audren.c`'s update section (`request.inc`, cut out by the test) with the mixer and platform stubbed |
| `t_nup.c` | `test_nup.py` | Lists a package's files as `nup.c` gives them to the RomFS (the platform layer stubbed on stdio); `t_nup PACKAGE count` only counts them, also on a real package |
| `t_adpcm.c` | `test_adpcm.py` | DSP-ADPCM voices: `audio_mixer.c`'s voice decoding (`voice.inc`, cut out by the test) against an exact decode of the same random buffers, five sample rates, seven pitches up to 3.9 (plus a high-rate case at 192 kHz and pitch 64), with and without contexts; prints output samples, wrong samples and decodes |
| `t_power.c` | `test_power.py` | Xbox batteries on xone: `linux_power.c` against a fake sysfs tree; prints found, state, percent and coarse |
