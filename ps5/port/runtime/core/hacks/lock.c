// (MKWMP, from anarqz/mkw-recomp's core/hacks/lock.c at native-ui 1e8bfb49, MIT) The hacks' lock (plugin API 6,
// MkwPluginApi.hacks_lock): while a plugin says the player is online, the hacks that can be used to cheat are ignored
// whatever mkwmp.ini or the environment says, where each is read: turbo (turbo.c), freeze (freeze.c) and the input
// script's playback (input/input_script.c); the menu's Hacks tab greys their rows out with Same randomness
// (ui/menu/settings_tabs.cpp). (MKWMP, mkw-recomp 579ce8e4) The frame rate is automatic too (core/boot/game.c
// fps_setting; the Screen tab greys Frame rate out): a fixed rate the console does not hold runs the race slower than
// real time, so that player falls behind. The seed applies at start and cannot be taken back live: hacks_lock says when it is on.
// (MKWMP has no logic rate setting: MKW_HACK_LOGIC_HZ is never returned.) The other hacks (Classic GP / VS,
// unlock everything, the quick race, skip movies) are left as they are.
#include <stdatomic.h>
#include <string.h>

#include "cfg.h"
#include "gamelib.h"
#include "hacks.h"
#include "host.h"
#include "mkw_plugin.h"

static _Atomic int locked;

int hacks_locked(void) { return atomic_load_explicit(&locked, memory_order_relaxed); }

int hacks_lock(int on) {
    int was = atomic_exchange(&locked, on != 0);   // a frozen game runs again at its next present (freeze.c)
    int stuck = 0;
    if (on && (seed_used() || *cfg_value("MKWMP_SEED"))) stuck |= MKW_HACK_SEED;   // the generators seeded at start
    // (MKWMP, mkw-recomp #1050, API 7) mods' exefs/ code changes built into the game's code: no lock takes them
    // out, and a patch that changes the game's pacing (a 30 FPS one) changes its speed
    if (on && rt_game_code_mods() > 0) stuck |= MKW_HACK_CODE_MODS;
    static _Atomic int last_stuck = -1;   // a plugin may call this every second: a line only when something changed
    int stuck_changed = atomic_exchange(&last_stuck, on ? stuck : -1) != (on ? stuck : -1);
    if ((on != 0) != (was != 0) || (on && stuck_changed))
        rt_log("hacks: %s by a plugin%s%s%s", on ? "locked" : "unlocked", stuck ? "; on since the start:" : "",
               stuck & MKW_HACK_SEED ? " seed" : "", stuck & MKW_HACK_CODE_MODS ? " code mods" : "");
    return stuck;
}

#ifdef __PROSPERO__
// (ps5, stricter than upstream) Once per game present: the end credits after any cup (MKWMP_SHOW_CREDITS, set credits)
// are off while the lock is held, and back as they were once it is released. Nobody checked that the Knockout Tour's
// ceremony does not share the awards' main+0x1d5f380, and a player watching the credits alone after an online tour
// would be kicked as idle. (core/boot/lod_distance.c holds the detail distance at the console's the same way.)
void hacks_lock_poll(void) {
    static int done, held = -1, was;   // done: the lock's state handled; held: the credits set's index while held off
    int on = hacks_locked();
    if (on == done) return;
    done = on;
    const RtGame *g = rt_game();
    if (on) {
        for (int i = 0; i < g->npatch_sets; i++)
            if (!strcmp(g->patch_sets[i].name, "credits")) held = i;
        if (held < 0) return;   // no such set in this game code: nothing to hold
        was = __atomic_load_n(&g->patch_on[held], __ATOMIC_RELAXED);
        rt_patch_switch(held, 0);
        if (was) rt_log("hacks: the end credits after any cup are off while locked");
    } else if (held >= 0) {
        rt_patch_switch(held, was);
        held = -1;
    }
}
#endif
