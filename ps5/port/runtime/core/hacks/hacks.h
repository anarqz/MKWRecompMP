// Hacks that the console does not have, for playing and above all for developing faster: each
// one off by default, with its MKWMP_* key for the scripts and its row in the Hacks tab (ui/menu/settings_tabs.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>

// ---- turbo (turbo.c): the game runs `speed` times faster. MKWMP_TURBO = off | hold | toggle (F2) | on | until,
// MKWMP_TURBO_SPEED = 2..8. The present pacer and the vsync thread run `speed` times faster and the guest clock
// (rt_ticks) too, so the parts of the game that count frames and the parts that read the clock both speed up; the
// window shows at most 60 of those frames a second.
int turbo_speed(void);                     // the factor in effect now: 1 when off
void turbo_poll(void);                     // once per game present: the key and the settings
uint64_t turbo_clock(uint64_t real_ticks); // the guest clock for a host tick count (main.c rt_ticks)
uint64_t rt_ticks_real(void);              // main.c: the host's clock in guest ticks; rt_ticks is turbo_clock of it
int turbo_drop_present(uint64_t now_ns);   // 1: leave this frame out of the window (gfx_present.c)

// ---- skip movies (skip.c): MKWMP_SKIP_MOVIES=1 presses A while a cup opening plays
void skip_file_opened(const char *path);   // fs_host.c: a romfs file opened
void skip_movie_closed(void);              // ov_codec.c: a VP9 decoder finalized
int skip_opening_playing(void);            // a cup opening's file opened and its decoder not closed yet (game.c)
void skip_input(uint64_t *buttons);        // input.c: the buttons the game gets this tick

// ---- fixed seed (seed.c): MKWMP_SEED=<number> for the system's random entropy
int seed_random(uint64_t sub, uint64_t *out);   // svc.c GetInfo 11: 1 and *out when MKWMP_SEED is set
int seed_time(int64_t *out);                    // ov_system.c: the clock with MKWMP_SEED; 0 without it
uint64_t seed_tick(uint64_t lr);                // patches.c set seed: the clock value the game seeds with at lr

// ---- freeze (freeze.c): F3 / F4 with MKWMP_FREEZE_KEYS=1, or ctl pause | step [N] | resume
void freeze_set(int on, int64_t steps);  // on: stop after `steps` more frames
void freeze_present(void);               // the game's present: waits while frozen

// ---- unlock everything (unlock.c): MKWMP_UNLOCK_ALL=1 edits Play/account.sav when the game opens it
int unlock_save(uint8_t *save, uint64_t size);  // the changes made; 0 for a save of another layout

// ---- (MKWMP, mkw-recomp 0609eaba) players 2 to 4's settings page kept between starts (keep_players.c):
// MKWMP_KEEP_PLAYERS=1
void keep_players_init(void);              // boot.c: after race_scene_init, before hostfn_seal

// ---- (MKWMP, mkw-recomp e51b0c90) a race's hacks (race.c, 1.8.0 and 1.9.0): F6 finishes it (MKWMP_FINISH_KEY=1),
// MKWMP_LAPS=1..9 on a course of 3, MKWMP_ITEMS = game | none | mushrooms | shells | random; none in a time trial, with
// MKWMP_LAN or while the hacks are locked
void race_hacks_init(void);                 // boot.c: before hostfn_seal
void race_hacks_poll(void);                 // once per game present: the key
void race_finish(void);                     // the key's work; ctl finish
void race_hacks_host(uint64_t patch_page);  // patches.c: the host functions of set racehacks

// ---- (MKWMP, mkw-recomp e51b0c90) the race without its HUD (hide_hud.c, 1.8.0 and 1.9.0): F7 with MKWMP_HUD_KEY=1;
// shown again, and F7 ignored, while the hacks are locked
void hide_hud_poll(void);                   // once per game present: the key
void hide_hud(int want);                    // 1 hides it, 0 shows it, -1 the other way: the key's work; ctl hud
void hide_hud_host(uint64_t patch_page);    // patches.c: the host functions of set hidehud

// ---- Classic Grand Prix and VS (classic.c): MKWMP_CLASSIC_GP=1 / MKWMP_CLASSIC_VS=1, every race of a Grand Prix cup / of
// VS is laps on one course
void classic_seen(void *p, size_t n);      // ov_zstd.c: n bytes the host zstd decoder wrote (the archive, when it is)
void classic_poll(void);                   // menu.cpp, each frame: a setting changed, the game's copies follow

// ---- the lock (lock.c, plugin API 6 hacks_lock): a plugin says the player is online; turbo, freeze, the input
// script's playback and (MKWMP, mkw-recomp e51b0c90) the race's finish, laps, items and hidden HUD are ignored while it
// holds, and the controller's hack pairs are the game's buttons again (input/input.c hack_listening). hacks_lock
// returns the MKW_HACK_* on since the start that no lock takes back (the seed, the logic rate).
int hacks_locked(void);
int hacks_lock(int on);
#ifdef __PROSPERO__
void hacks_lock_poll(void);   // (ps5) once per game present: the credits set off while locked (lock.c)
#endif
int seed_used(void);        // seed.c: a seed came from MKWMP_SEED this run
