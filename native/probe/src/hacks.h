// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// No online play with mkw-recomp's cheating hacks (the user's rule, 2026-11-28). Only what can be used to cheat counts:
// Turbo, Freeze keys, a fixed seed ("Same randomness every time"), an input script, a logic rate other than 60. Unlock
// everything, Skip movies, Straight to stay allowed. Classic GP and Classic VS are turned off online (below).
// mkw-recomp 0.1.29 added Items (MKW_ITEMS), Laps (MKW_LAPS), the finish key (MKW_FINISH_KEY, F6) and the hide-HUD key
// (MKW_HUD_KEY, F7), all live. Its own lock already makes them inert while a plugin holds it: core/hacks/race.c
// hacks_apply tests hacks_locked() (no finish, laps or items then), hide_hud.c shows the HUD and ignores F7 while locked
// (hide_hud, hide_hud_poll), input/input.c hack_listening gives every hack key's pad pair back to the game, and the menu
// greys their rows out (ui/menu/settings_tabs.cpp locked_next), so a settings_set of them is refused then. The mod adds
// nothing for them: they count as neutralised, as Turbo does, and the lock is held from going online until the player
// has left (hacks_offline), also after a refusal. Older runtimes (0.1.20 to 0.1.28) have none of them; the PS5 port has
// them since its 0.1.29 batch 3b, with the same lock (the pad pairs there are L3 and a button).
// Allowed online, as they change nothing of an online race (0.1.29's source): Unlock everything (the save's unlocks),
// Skip movies; Straight to (MKW_QUICK_RACE, input_script.c: presses through the menus to a time trial, a Grand Prix or
// free roam at start, all offline); Keep players 2-4 (MKW_KEEP_PLAYERS, keep_players.c: local players' Smart Steering
// and Auto-Accelerate, the game's own options, remembered); Hide free roam's map (MKW_HIDE_FREE_MAP, patch set submap:
// free roam's round minimap, the player's own view, not drawn); Show credits (MKW_SHOW_CREDITS, patch set credits: the
// end credits after any Grand Prix cup; see the detail distance below); Grand Prix race and course (MKW_GP_RACE, MKW_GP_COURSE, classic.c: where the 8
// Grand Prix cups start, which online play, VS and Knockout Tour, does not race). All but Skip movies apply at start
// (RESTART in core/base/cfg.c) and the lock leaves them as they are; unlike the seed (RESTART too, refused: the
// game's generators were seeded from it), none of them changes what an online race does, so none is refused.
// A frame rate above 60 (0.1.29's Graphics > Frame rate over 60, "monitor" or "unlimited", game 1.9.0 alone) runs the
// game's logic at 120 Hz (core/boot/game.c frame_logic_hz: MKW_LOGIC_HZ unset, MKW_LAN off), so hacks_lock reports
// MKW_HACK_LOGIC_HZ. It is refused as the logic rate is (not proven fair between two PCs yet), named as the frame rate
// it is: HACK_FREE_FPS below. The rate the game started with counts, which the settings read now cannot always tell (a
// frame rate changed since without a restart, a stale MKW_LOGIC_HZ in mkw.ini that 0.1.29 ignores, one of the
// environment that it does not: cfg_get cannot tell those apart): where hacks_set_free_fps said the runtime and game
// have such rates, every logic rate the lock reports is HACK_FREE_FPS, whose words name both causes and the restart.
// 0.1.26 and older offer no such rate (MKW_FPS auto, game, 60, 30, 20 or 15).
//
// Every runtime: the settings are read with the runtime's cfg_get (g_rt) when the player goes online, then about once a
// second while online. Plugin API 6 also has hacks_lock: locked while online, the runtime neutralises the live hacks
// itself and tells which ones it could not (the boot-only ones); only those count then. A hack that counts refuses
// going online (the probe stays dormant: the game sees no network) or ends the online session; the refusal is logged
// ("hacks: <keys> on: online refused") and shown as a toast where the in-game toasts are drawn.
#ifndef MKWMP_HACKS_H
#define MKWMP_HACKS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The bits of MkwPluginApi.hacks_lock's mask (mkw_plugin.h: MKW_HACK_*) the mod counts as cheating.
enum {
    HACK_TURBO = 1,
    HACK_FREEZE = 2,
    HACK_INPUT_SCRIPT = 4,
    HACK_SEED = 8,
    HACK_LOGIC_HZ = 32,
    HACKS_BLOCKING = HACK_TURBO | HACK_FREEZE | HACK_INPUT_SCRIPT | HACK_SEED | HACK_LOGIC_HZ,
    // Plugin API 7: a mod's exefs code (.ips, .pchtxt) was built into the game. Not blocking: logged once when going
    // online, for a report (a 30 FPS patch changes how the game paces itself).
    HACK_CODE_MODS = 512,
    // The mod's own bit, never in hacks_lock's mask (high, apart from MKW_HACK_*): HACK_LOGIC_HZ as hacks_decide names it
    // when a frame rate above 60 is what set the logic rate (hacks_scan: MKW_LOGIC_HZ unset or 60, MKW_FPS a free rate,
    // MKW_LAN off). Not in HACKS_BLOCKING: without the lock (runtimes before 0.1.29) the setting refuses nothing.
    HACK_FREE_FPS = 1 << 16,
};

// ---- the parsing (pure)
// The runtime's cfg-bool: "0", "off", "false", "no" (any case) and empty are false; "1", "on", "true", "yes" true; another
// integer is true when it is not 0; anything else false.
int hacks_cfg_bool(const char *value);
// The cheating hacks that are on in these settings (get: an MKW_* key's value, NULL when unset), and HACK_FREE_FPS when
// MKW_FPS asks for a free frame rate (0.1.29's fps_free_asked: "monitor", "unlimited", or a number over 30 but 60) with
// MKW_LOGIC_HZ unset or 60 and MKW_LAN off.
unsigned hacks_scan(const char *(*get)(const char *key));
// "Turbo, Freeze keys" (plain words); "MKW_TURBO MKW_FREEZE_KEYS" when keys is set. The length written.
size_t hacks_describe(unsigned mask, int keys, char *out, size_t cap);
// Whether going online (or staying online) is refused. scanned: hacks_scan's mask; locked: 1 when hacks_lock answered,
// with its mask in lock_mask (then only what the runtime could not neutralise counts, and its HACK_LOGIC_HZ is
// HACK_FREE_FPS when scanned says a free frame rate set it). The blocking mask (0: allowed).
unsigned hacks_decide(unsigned scanned, int locked, int lock_mask);

// ---- the runtime (backend_plugin.c sets what it has; the winmm build has neither: settings only, no toast)
// lock: MkwPluginApi.hacks_lock (plugin API 6), or NULL. toast: shows a warning toast in the game, or NULL.
void hacks_set_runtime(int (*lock)(int locked), void (*toast)(const char *title, const char *body));
// Native mode (the mod's pages drawn by the runtime, whose own overlay has Settings > Hacks; no launcher strips the
// settings): native 1 makes the refusal say where the player turns the hacks off. report (may be NULL) is told the
// blocking mask at every refusal that differs from the last one, and 0 when going online is allowed again: the Online
// tab's card. Both off by default.
void hacks_set_native(int native, void (*report)(unsigned mask));
// The refusal's words for a mask, as the toast says them ("Turbo is on: online play is off while..."): the launcher's
// way out, or with native the runtime's Settings > Hacks (and a new start of the game for the seed and the logic
// rate, which only apply then). HACK_FREE_FPS says the game started at a frame rate above 60 (or with a logic-rate
// setting), with the frame rate at 60 (Settings > Graphics with native) and a new start of the game (the rate is fixed
// at start) as the way out. The length written; 0 for no mask. Pure.
size_t hacks_refusal_text(unsigned mask, int native, char *out, size_t cap);
// What would refuse going online now, read from the settings without locking anything: every cheating hack that is
// on; with hacks_lock only the ones the runtime cannot make inert while the game runs (the seed, and the logic rate, or
// where hacks_set_free_fps said the runtime and game have frame rates above 60, one of those instead: 0.1.29 ignores
// mkw.ini's MKW_LOGIC_HZ). A guess from the settings: the next allowed going online tells the report 0 if it warned.
unsigned hacks_preview(void);
// Whether this runtime and game can run a frame rate above 60 (mkw-recomp 0.1.29 or later with game 1.9.0): the
// preview warns for one (and not for MKW_LOGIC_HZ), and the lock's logic rate is named as HACK_FREE_FPS, with the lock's
// mask and the settings logged beside the refusal. Off by default.
void hacks_set_free_fps(int possible);

// The player goes online: locks the runtime's hacks (API 6), then decides. 0: go online; else the blocking mask (the
// refusal logged and shown; the lock is released, unless a session allowed before is still on: then it stays held
// until hacks_offline, as after hacks_watch). Any thread.
unsigned hacks_going_online(void);
// While online, about once a second: the same decision again (nothing is logged while it stays allowed). Non-zero: the
// online session must end (logged and shown once per refusal); the lock stays held until the player has left
// (hacks_offline), so 0.1.29's live hacks (the finish key, Laps, Items) stay inert for what is left of the session.
// After hacks_offline (or a refusal) a watch decides nothing and locks nothing until the next allowed going online: a
// tick under way while the player leaves cannot take the lock again.
unsigned hacks_watch(void);
// The player left online, or the game ends: the runtime's hacks are unlocked. Not at a refusal, which only makes the
// game leave (npln.c: ov_nifm_cancel, the game's own leave, calls this).
void hacks_offline(void);

// ---- Classic Grand Prix and Classic VS (MKW_CLASSIC_GP, MKW_CLASSIC_VS). They change which course a race after the
// first is on (the course itself, not the road to it): two players who differ would load different races. Both were
// forced on from 2.0.8 to 2.0.14 (the user's rule, 2026-12-14) and off from 2.0.15 to 2.0.18 (2026-12-16): with only
// courses the game's rule against recent courses left too few of its 30, and lobbies repeated the same ones; with only
// roads nearly every race was an intermission.
// From 2.0.21 to 2.1.1 (the user's decision, 2026-12-23) both were off online: the game's own intermissions, and the
// vote's Random a course of its own for 3 laps (coursevote.h). From 2.1.2 (the user's decision, 2026-12-28) the mixed
// rule below is on again, with Random still drawn again (coursevote.h); MKWMP_NO_MIXED_CLASSIC=1 (npln.c) turns it off
// for a test, where every player of the lobby must set it. From 2.2.0 (the community's decision, 2027-01-01) npln.c
// no longer gives the rule a reader: both switches stay off online, and the host writes each vote's kinds of race into
// the options themselves (coursevote.h). The rule's code stays for a later use, unused.
// From 2.0.19 to 2.0.20 and from 2.1.2 (the user's decisions, 2026-12-19 and 2026-12-28): Classic Grand Prix stays off
// online; Classic VS makes about 2
// races in 3 a course and 1 an intermission. The rule needs only what every player of a race has: when the game adds a race's
// course c to its list of raced courses (hacks_set_raced: the list's head or count moved, so the same course twice
// counts too), the next race is an intermission when hacks_road_after(c) (mix32(c) % 3 == 0), else a course, and
// MKW_CLASSIC_VS is set to match while race c is run (the runtime rewrites the game's roads live, in seconds, for later
// races). A player who joins at a race's start decides from that race, as the others do. The rule is a fixed split of
// the courses: 1 in 3 of them leads to an intermission, so the share is about 1 in 3 over many courses, not per lobby,
// and two intermissions in a row happen. The host's draw leaves out fewer recent races to keep options (coursevote.h).
// The raced list as it was when going online (the game's history from before this lobby) decides nothing: until the
// first race here the switch is off.
// NOT PROVEN LIVE (2026-12-19): that the runtime's live scan reaches the copies online VS reads its roads from (proven
// for Grand Prix only), when the game adds the raced course, and whether each game or only the host resolves the road
// (if each game does, a player whose switch is behind races a different course). The mod logs every decision
// ("race on ...") and the runtime its scans ("classic: ... vs on for future races: N places").
// Every player of a lobby must run this rule: older mods are refused by the servers' min_mod_version.
// Allowed going online (hacks_going_online 0), and in hacks_watch, a switch that differs from what is wanted is set in
// Settings > Hacks with MkwPluginApi.settings_set: at once for a new decision, again every 5 ticks while the value does
// not follow, with a warning in the log after 3 tries (a set that never lands, an environment that pins the value).
// Leaving online turns Classic VS off again if this mod asked for it on, also while that set is still queued, and nothing
// is set after it. Without a reader (no addresses for the game build, or MKWMP_NO_MIXED_CLASSIC=1) both stay off
// online, as in 2.0.18.
enum { HACKS_TAB = 6 };   // settings_tabs' order: the Hacks tab
#define HACKS_CLASSIC_GP MKWMP_CFG("CLASSIC_GP")
#define HACKS_CLASSIC_VS MKWMP_CFG("CLASSIC_VS")
// set: MkwPluginApi.settings_set (API 6), or NULL (nothing is changed). apply: makes a queued set happen (from
// another thread settings_set only queues it for the next frame the mod's overlay draws), or NULL.
void hacks_set_classic(int (*set)(int tab, const char *id, const char *value), void (*apply)(void));
// now: the game's raced list (coursevote_raced_now): its newest course and its head and count, 1 when read; NULL:
// Classic VS stays off.
void hacks_set_raced(int (*now)(uint32_t *newest, uint32_t *pushes));
// Pure: MurmurHash3's 32-bit finaliser; whether the race after one on `course` is an intermission (0 for course 0).
uint32_t hacks_mix32(uint32_t h);
int hacks_road_after(uint32_t course);

// ---- The detail distance online (MKW_DETAIL_DISTANCE, Settings > Graphics; the user's decision, 2026-12-31). mkw-recomp
// made it live in 0.1.28 (b8fcff96: game 1.8.0 and 1.9.0, up to 4x the console's) and its lock leaves it alone; the
// Quality presets write it (Low 1, Medium 1.5, Console 2, High 3, Ultra 4). A fixed value scales all 20 of the game's
// distance readers and nothing proves them all draw-only, so online it is held at the console's 2, as the PS5 port's
// runtime holds it under its lock (ps5/port/runtime/core/boot/lod_distance.c). "dynamic" stays: it only ever draws less.
// Going online allowed, and in every hacks_watch, a fixed value other than 2 is kept as the player's (in the mod's own
// setting HACKS_DETAIL_HELD, so a game that ends while online puts it back at its next start: hacks_detail_recover) and
// the row set to 2 with settings_set, again every 5 ticks while it does not follow, a warning after 3 tries. A Quality
// preset picked online is kept and held the same way; "dynamic" picked online is the player's, and nothing is put back.
// Leaving online sets the kept value again. The Quality row reads Custom while online. An MKW_DETAIL_DISTANCE of the
// environment pins the value (cfg_get cannot tell it from mkw.ini's): the warning says so, and leaving writes it to mkw.ini.
// Show credits (MKW_SHOW_CREDITS) stays allowed on PC (the same decision): it applies at start only, so no plugin can
// switch it off for a session, and only Grand Prix cups, which online play does not race, end in it. The PS5 port turns
// its patch set off live under the lock (ps5/port/runtime/core/hacks/lock.c), as nobody checked that the Knockout
// Tour's ceremony does not share the awards' code (main+0x1d5f380).
// Only the mod built for mkw-recomp 0.1.28 or later with game 1.8.0 or 1.9.0 calls hacks_set_detail (backend_plugin.c);
// the PS5 build does not.
enum { HACKS_GRAPHICS_TAB = 1 };   // settings_tabs' order: Screen, Graphics, ...
#define HACKS_DETAIL MKWMP_CFG("DETAIL_DISTANCE")
#define HACKS_DETAIL_HELD "detail_held"
// get / put: MkwPluginApi.setting_get / setting_set (the mod's own settings), or NULL (the distance is left alone). Uses
// hacks_set_classic's settings_set and apply.
void hacks_set_detail(int (*get)(const char *key, char *out, size_t cap), int (*put)(const char *key, const char *value));
// Pure: a fixed distance other than the console's, as 0.1.29 reads the setting (a number whose half is 0.25 to 8, not 2).
int hacks_detail_other(const char *value);
// At the start, after hacks_set_classic and hacks_set_detail: a distance online held at 2 when the game ended is put back.
void hacks_detail_recover(void);
// The game ends: hacks_offline, but a kept distance stays in the mod's setting for the next start (the put-back set is
// only queued, and the process goes before it lands).
void hacks_exit(void);

#ifdef __cplusplus
}
#endif

#endif
