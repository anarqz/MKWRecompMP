// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// No online play with mkw-recomp's cheating hacks (hacks.h).
#include "hacks.h"

#include "log.h"
#include "rtapi.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same(const char *a, const char *b) {
    for (; *a && *b; ++a, ++b)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

// the value without the blanks around it, in buf
static const char *trimmed(const char *v, char *buf, size_t cap) {
    if (!v) return "";
    while (*v == ' ' || *v == '\t') ++v;
    size_t n = strlen(v);
    while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t' || v[n - 1] == '\r' || v[n - 1] == '\n')) --n;
    if (n >= cap) n = cap - 1;
    memcpy(buf, v, n);
    buf[n] = 0;
    return buf;
}

int hacks_cfg_bool(const char *value) {
    char buf[64];
    const char *v = trimmed(value, buf, sizeof buf);
    if (!*v || same(v, "0") || same(v, "off") || same(v, "false") || same(v, "no")) return 0;
    if (same(v, "1") || same(v, "on") || same(v, "true") || same(v, "yes")) return 1;
    char *end = NULL;
    const long n = strtol(v, &end, 10);
    return end && end != v && !*end && n != 0;
}

// set: there is a value (not empty after the blanks)
static int set(const char *value) {
    char buf[64];
    return *trimmed(value, buf, sizeof buf) != 0;
}

// 0.1.29's core/boot/game.c fps_free_asked: MKW_FPS beyond the console's rates ("monitor", "unlimited", or a number over
// 30 that is not 60, as atoi reads it). 0 for 60, 30, 20, 15, auto, game and unset.
static int fps_free_asked(const char *v) {
    if (!strcmp(v, "monitor") || !strcmp(v, "unlimited")) return 1;
    const long n = strtol(v, NULL, 10);
    return n > 30 && n != 60;
}

// A free frame rate asked for, MKW_LAN off: 0.1.29's frame_logic_hz then runs 120 Hz logic (an MKW_LOGIC_HZ of mkw.ini
// it ignores)
static int free_fps_scan(const char *(*get)(const char *key)) {
    char buf[64];
    return get && !hacks_cfg_bool(get(MKWMP_CFG("LAN"))) && fps_free_asked(trimmed(get(MKWMP_CFG("FPS")), buf, sizeof buf));
}

unsigned hacks_scan(const char *(*get)(const char *key)) {
    if (!get) return 0;
    unsigned mask = 0;
    char buf[64];
    // Turbo: on unless empty or "off" (its values are speeds; "0", "false", "no" read as off too)
    const char *t = trimmed(get(MKWMP_CFG("TURBO")), buf, sizeof buf);
    if (*t && !same(t, "off") && !same(t, "0") && !same(t, "false") && !same(t, "no")) mask |= HACK_TURBO;
    if (hacks_cfg_bool(get(MKWMP_CFG("FREEZE_KEYS")))) mask |= HACK_FREEZE;
    if (set(get(MKWMP_CFG("SEED")))) mask |= HACK_SEED;
    if (set(get(MKWMP_CFG("INPUT_SCRIPT")))) mask |= HACK_INPUT_SCRIPT;
    const char *hz = trimmed(get(MKWMP_CFG("LOGIC_HZ")), buf, sizeof buf);
    if (*hz && strcmp(hz, "60") != 0) mask |= HACK_LOGIC_HZ;
    else if (free_fps_scan(get)) mask |= HACK_FREE_FPS;   // 0.1.29's frame_logic_hz: 120 Hz logic for it
    return mask;
}

static const struct {
    unsigned bit;
    const char *key, *words;
} kHacks[] = {
    {HACK_TURBO, MKWMP_CFG("TURBO"), "Turbo"},
    {HACK_FREEZE, MKWMP_CFG("FREEZE_KEYS"), "Freeze keys"},
    {HACK_SEED, MKWMP_CFG("SEED"), "Same randomness every time"},
    {HACK_INPUT_SCRIPT, MKWMP_CFG("INPUT_SCRIPT"), "An input script"},
    {HACK_LOGIC_HZ, MKWMP_CFG("LOGIC_HZ"), "A logic rate other than 60"},
    {HACK_FREE_FPS, MKWMP_CFG("FPS"), "A frame rate above 60"},
};

size_t hacks_describe(unsigned mask, int keys, char *out, size_t cap) {
    if (!out || !cap) return 0;
    out[0] = 0;
    size_t n = 0;
    for (size_t i = 0; i < sizeof kHacks / sizeof kHacks[0]; ++i) {
        if (!(mask & kHacks[i].bit)) continue;
        const int w = snprintf(out + n, cap - n, "%s%s", n ? (keys ? " " : ", ") : "", keys ? kHacks[i].key : kHacks[i].words);
        if (w < 0 || (size_t)w >= cap - n) {
            n = strlen(out);
            break;
        }
        n += (size_t)w;
    }
    return n;
}

unsigned hacks_decide(unsigned scanned, int locked, int lock_mask) {
    // locked: the runtime neutralised the live ones; what it could not (and is on) is in its mask
    if (locked) {
        unsigned mask = (unsigned)lock_mask & HACKS_BLOCKING;
        // its logic rate with no MKW_LOGIC_HZ asked for: the frame rate above 60 set it (0.1.29's frame_logic_hz)
        if ((mask & HACK_LOGIC_HZ) && (scanned & HACK_FREE_FPS)) mask = (mask & ~(unsigned)HACK_LOGIC_HZ) | HACK_FREE_FPS;
        return mask;
    }
    return scanned & HACKS_BLOCKING;   // a runtime without the lock has no free frame rate: HACK_FREE_FPS refuses nothing
}

// ---- the runtime
static int (*g_lock)(int);
static void (*g_toast)(const char *, const char *);
static volatile int g_locked;     // hacks_lock(1) was called and not released
static volatile int g_session;    // going online was allowed and nothing ended it since (a refusal, hacks_offline)
static volatile int32_t g_lock_decide;   // a decision (and its lock) and hacks_offline one at a time
static volatile unsigned g_shown; // the mask last refused (shown once per change)

static int g_native;              // the runtime's own overlay has Settings > Hacks (hacks_set_native)
static void (*g_report)(unsigned);
static int g_free_fps;            // hacks_set_free_fps
static volatile int g_preview_said;   // hacks_preview warned of something (the card shows it until told 0)

static void decide_lock(void) {
    while (__atomic_exchange_n(&g_lock_decide, 1, __ATOMIC_ACQUIRE)) {}
}
static void decide_unlock(void) { __atomic_store_n(&g_lock_decide, 0, __ATOMIC_RELEASE); }

void hacks_set_runtime(int (*lock)(int), void (*toast)(const char *, const char *)) {
    g_lock = lock;
    g_toast = toast;
}

void hacks_set_native(int native, void (*report)(unsigned mask)) {
    g_native = native;
    g_report = report;
}

// The frame rate's own words: not one of the hacks, a setting online play does not take yet (hacks.h)
#define FPS_WAY_NATIVE "the frame rate to 60 in Settings > Graphics"
#define FPS_WAY_LAUNCHER "the game's frame rate to 60"

size_t hacks_refusal_text(unsigned mask, int native, char *out, size_t cap) {
    char words[200];
    if (!out || !cap) return 0;
    out[0] = 0;
    const int fps = (mask & HACK_FREE_FPS) != 0;
    int w;
    if (!hacks_describe(mask & ~(unsigned)HACK_FREE_FPS, 0, words, sizeof words)) {
        if (!fps) return 0;
        // the rate the game started at counts (core/boot/game.c frame_logic_hz caches it), whatever the setting says now,
        // and an MKW_LOGIC_HZ of the environment sets it too (cfg_get cannot tell it from mkw.ini's): the game started again
        w = snprintf(out, cap, "The game started at a frame rate above 60 (or with a logic-rate setting): online play does not allow it yet. Set %s, then start the game again.",
                     native ? FPS_WAY_NATIVE : FPS_WAY_LAUNCHER);
        return w < 0 ? 0 : (size_t)w < cap ? (size_t)w : cap - 1;
    }
    const int many = strchr(words, ',') != NULL;
    if (!native)   // the runtime's menu is closed to players (menu_redirect): the launcher takes them out at its next online start
        w = snprintf(out, cap, "%s %s on: online play is off while " MKWMP_RUNTIME_NAME "'s hacks are on. Close the game and press PLAY in MKWRecompMP: it turns %s off.%s",
                     words, many ? "are" : "is", many ? "them" : "it",
                     fps ? " Set " FPS_WAY_LAUNCHER " too: the game started above 60, which online play does not allow yet." : "");
    else   // what only applies when the game starts needs the game started again
        w = snprintf(out, cap, "%s %s on: online play is off while " MKWMP_RUNTIME_NAME "'s hacks are on. Turn %s off in Settings > Hacks%s%s.", words,
                     many ? "are" : "is", many ? "them" : "it",
                     fps ? " and set " FPS_WAY_NATIVE " (the game started above 60, which online play does not allow yet)" : "",
                     mask & (HACK_SEED | HACK_LOGIC_HZ | HACK_FREE_FPS) ? ", then start the game again" : ", then choose Online Play again");
    return w < 0 ? 0 : (size_t)w < cap ? (size_t)w : cap - 1;
}

void hacks_set_free_fps(int possible) { g_free_fps = possible != 0; }

// Where the runtime and the game run a frame rate above 60 (hacks_set_free_fps), the logic rate is named with it in
// every case: the settings read now cannot say what the game started with (a rate changed since without a restart, a
// stale MKW_LOGIC_HZ in mkw.ini that 0.1.29 ignores, one of the environment that it does not)
static unsigned fps_named(unsigned mask) {
    if (g_free_fps && (mask & HACK_LOGIC_HZ)) mask = (mask & ~(unsigned)HACK_LOGIC_HZ) | HACK_FREE_FPS;
    return mask;
}

unsigned hacks_preview(void) {
    const unsigned scanned = hacks_scan(g_rt.cfg_get);
    // with hacks_lock the runtime makes the live ones inert while online: only what applies at the game's start is
    // sure to refuse, a frame rate above 60 among them where the runtime and the game run one (it sets the logic rate).
    // There an MKW_LOGIC_HZ is no warning: 0.1.29 ignores mkw.ini's (a stale one would warn of what never refuses), and
    // one of the environment cannot be told from it; the lock's refusal names it all the same.
    const unsigned mask = !g_lock ? scanned & HACKS_BLOCKING
                          : g_free_fps ? (scanned & HACK_SEED) | (free_fps_scan(g_rt.cfg_get) ? (unsigned)HACK_FREE_FPS : 0u)
                                       : scanned & (HACK_SEED | HACK_LOGIC_HZ);   // the frame rate also beside a stale mkw.ini logic_hz
    if (mask) g_preview_said = 1;   // the card may show it: cleared at the next allowed going online
    return mask;
}

// The decision, with the lock taken where the runtime has one. watching (hacks_watch): only while a session allowed
// before is on, so a tick under way while the player leaves (or after a refusal) locks nothing again. *live (may be
// NULL): such a session was on.
static unsigned decide_now(int watching, int *live) {
    decide_lock();
    const int was = g_session;
    if (live) *live = was;
    if (watching && !was) {
        decide_unlock();
        return 0;
    }
    const unsigned scanned = hacks_scan(g_rt.cfg_get);
    unsigned decided;
    int lock_said = -1;   // the lock's own mask, for the log of a refusal (-1: no lock)
    if (g_lock) {
        const int mask = lock_said = g_lock(1);
        g_locked = 1;
        static volatile int code_said;
        if ((mask & HACK_CODE_MODS) && !code_said) {
            code_said = 1;
            mkwmp_log("hacks: the game runs with a mod's exefs code built in (allowed online; it may change the game's pacing)");
        }
        decided = fps_named(hacks_decide(scanned, 1, mask));
    } else {
        decided = hacks_decide(scanned, 0, 0);
    }
    g_session = !decided;   // a refusal ends the session: the lock stays held until hacks_offline
    decide_unlock();
    if (decided && lock_said >= 0) {   // the cause as found, for a report: HACK_FREE_FPS may stand for either
        char keys[160];
        hacks_describe(scanned, 1, keys, sizeof keys);
        mkwmp_log("hacks: the runtime's lock reports %#x (seed 0x8, logic rate 0x20, code mods 0x200); the settings now: %s",
                  (unsigned)lock_said, keys[0] ? keys : "none");
    }
    return decided;
}

static void refused(unsigned mask, const char *what) {
    char keys[160];
    hacks_describe(mask, 1, keys, sizeof keys);
    mkwmp_log("hacks: %s on: %s", keys, what);
    if (g_shown == mask) return;
    g_shown = mask;
    if (g_report) g_report(mask);
    if (g_toast) {
        char body[360];
        hacks_refusal_text(mask, g_native, body, sizeof body);
        g_toast("Online play is off", body);
    }
}

static void classic_release(void);

void hacks_offline(void) {
    decide_lock();
    if (g_locked && g_lock) g_lock(0);
    g_locked = 0;
    g_session = 0;
    decide_unlock();
    classic_release();
}

// ---- Classic Grand Prix: off for everyone online. Classic VS: off, or with a reader of the raced course on for 2 races
// in 3 (hacks.h)
enum { RETRY_TICKS = 5, LOUD_AFTER = 3 };   // hacks_watch ticks (about 1 s each) between tries; tries before a warning
static int (*g_set)(int, const char *, const char *);
static void (*g_apply)(void);
static int (*g_raced)(uint32_t *, uint32_t *);   // hacks_set_raced
static volatile int32_t g_lock_classic;    // enforce and release one at a time (the online thread, the watch, a leave)
static int g_live;                         // between going online and leaving: nothing is set outside it
static unsigned g_tick;                    // classic_enforce calls
static unsigned g_tried_at[2], g_tries[2]; // the tick of the last try per switch and the tries for what is wanted now
static int g_want_seen[2];                 // the value those tries were for
static int g_have_base;                    // the raced list was read once since going online
static uint32_t g_pushes;                  // its head and count then, or at the last decision
static uint32_t g_decided;                 // the raced course of the last decision (0: none yet)
static int g_vs_want;                      // what that decision wants of MKW_CLASSIC_VS
static int g_vs_ours;                      // this mod asked for MKW_CLASSIC_VS on (off again when leaving online)

static void classic_lock(void) {
    while (__atomic_exchange_n(&g_lock_classic, 1, __ATOMIC_ACQUIRE)) {}
}
static void classic_unlock(void) { __atomic_store_n(&g_lock_classic, 0, __ATOMIC_RELEASE); }

void hacks_set_classic(int (*set)(int, const char *, const char *), void (*apply)(void)) {
    classic_lock();
    g_set = set;
    g_apply = apply;
    g_tries[0] = g_tries[1] = 0, g_tried_at[0] = g_tried_at[1] = 0, g_want_seen[0] = g_want_seen[1] = -1;
    classic_unlock();
}

void hacks_set_raced(int (*now)(uint32_t *newest, uint32_t *pushes)) {
    classic_lock();
    g_raced = now;
    g_have_base = 0, g_decided = 0, g_vs_want = 0;
    classic_unlock();
}

uint32_t hacks_mix32(uint32_t h) {   // MurmurHash3's finaliser
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return h;
}

int hacks_road_after(uint32_t course) { return course && hacks_mix32(course) % 3 == 0; }

// MKW_CLASSIC_VS as the rule wants it now (1: on). A course the game adds to its raced list (its head or count moved,
// also for the same course again) decides; the list as it was when going online is history and decides nothing.
static int vs_wanted(void) {
    uint32_t last = 0, pushes = 0;
    if (!g_raced || !g_raced(&last, &pushes)) return g_decided ? g_vs_want : 0;
    if (!g_have_base) {
        g_have_base = 1, g_pushes = pushes;
    } else if (pushes != g_pushes) {
        g_pushes = pushes;
        if (last) {
            g_decided = last;
            g_vs_want = !hacks_road_after(last);
            mkwmp_log("hacks: race on %08x: the next race is %s (MKW_CLASSIC_VS %s)", last,
                      g_vs_want ? "on a course" : "an intermission", g_vs_want ? "on" : "off");
        }
    }
    return g_decided ? g_vs_want : 0;
}

// ---- The detail distance online (hacks.h): a fixed distance other than the console's is held at 2 while online and put
// back when leaving. Shares the Classic switches' lock, settings_set, ticks and life (going online, the watch, leaving).
static int (*g_held_get)(const char *, char *, size_t);   // hacks_set_detail: the mod's own settings
static int (*g_held_put)(const char *, const char *);
static char g_held[16];             // the player's distance to put back ("": none)
static unsigned g_detail_tried_at, g_detail_tries;
static int g_exiting;               // hacks_exit: the process goes, the queued put-back never lands

void hacks_set_detail(int (*get)(const char *key, char *out, size_t cap), int (*put)(const char *key, const char *value)) {
    classic_lock();
    g_held_get = get;
    g_held_put = put;
    g_held[0] = 0, g_detail_tries = 0;
    classic_unlock();
}

int hacks_detail_other(const char *value) {
    char buf[32];
    const char *v = trimmed(value, buf, sizeof buf);
    if (!*v) return 0;   // unset: the console's
    char *end = NULL;
    const double d = strtod(v, &end);
    // as 0.1.29's lod_distance.c reads it: the factor d / 2, the console's outside 0.25 to 8 ("dynamic" too, which only
    // ever draws less, and stays)
    return end && end != v && !*end && d / 2 >= .25 && d / 2 <= 8 && d != 2;
}

static void held_store(const char *v) {
    snprintf(g_held, sizeof g_held, "%s", v);
    if (g_held_put) g_held_put(HACKS_DETAIL_HELD, g_held);
}

// 1 when it asked the runtime to change the row. Called with the lock held, while online.
static int detail_enforce_locked(int fresh) {
    if (!g_held_put) return 0;
    if (fresh) g_detail_tries = 0;
    char buf[32];
    const char *v = trimmed(g_rt.cfg_get(HACKS_DETAIL), buf, sizeof buf);
    if (!hacks_detail_other(v)) {
        if (*v && strcmp(v, "2") && g_held[0]) {   // the player chose "dynamic" (or what reads as the console's) online
            mkwmp_log("hacks: detail distance %s chosen online: %s is not put back", v, g_held);
            held_store("");
        } else if (g_detail_tries >= LOUD_AFTER) {
            mkwmp_log("hacks: detail distance is the console's at last");
        }
        g_detail_tries = 0;
        g_detail_tried_at = g_tick - RETRY_TICKS;
        return 0;
    }
    if (strcmp(g_held, v)) {   // a new value to put back: the player's from offline, or one picked online (a preset)
        held_store(v);
        g_detail_tries = 0;
        mkwmp_log("hacks: detail distance %s held at the console's 2 while online", v);
    } else if (g_detail_tries && g_tick - g_detail_tried_at < RETRY_TICKS) {
        return 0;   // asked: give it a moment
    }
    g_detail_tried_at = g_tick;
    const int r = g_set(HACKS_GRAPHICS_TAB, HACKS_DETAIL, "2");
    if (++g_detail_tries == LOUD_AFTER)   // a queued set that never lands, or a value the environment pins
        mkwmp_log("hacks: detail distance is still %s after %u tries%s", v, g_detail_tries, r ? " (refused by the runtime)" : "");
    else if (r && g_detail_tries < LOUD_AFTER)
        mkwmp_log("hacks: detail distance not set to the console's: refused by the runtime");
    return !r;
}

// Leaving online: the player's distance back (called with the lock held). The marker goes only when the game keeps
// running: at the process's end the queued set never lands, and the next start puts it back (hacks_detail_recover).
static int detail_release_locked(void) {
    if (!g_held[0] || !g_set) return 0;
    const int r = g_set(HACKS_GRAPHICS_TAB, HACKS_DETAIL, g_held);
    mkwmp_log("hacks: detail distance back to %s: offline%s", g_held, r ? " (refused by the runtime)" : "");
    if (g_exiting) g_held[0] = 0;
    else held_store("");
    return !r;
}

void hacks_detail_recover(void) {
    classic_lock();
    char held[16] = "", buf[32];
    if (!g_held_get || !g_held_put || !g_rt.cfg_get || !g_held_get(HACKS_DETAIL_HELD, held, sizeof held) || !held[0]) {
        classic_unlock();
        return;
    }
    const char *v = trimmed(g_rt.cfg_get(HACKS_DETAIL), buf, sizeof buf);
    int changed = 0;
    if ((!*v || !strcmp(v, "2")) && g_set && hacks_detail_other(held)) {   // still what online held it at
        const int r = g_set(HACKS_GRAPHICS_TAB, HACKS_DETAIL, held);
        changed = !r;
        mkwmp_log("hacks: detail distance back to %s (the game ended while online)%s", held, r ? " (refused by the runtime)" : "");
    }
    g_held_put(HACKS_DETAIL_HELD, "");
    classic_unlock();
    if (changed && g_apply) g_apply();
}

void hacks_exit(void) {
    g_exiting = 1;   // the detail distance's marker stays for the next start (detail_release_locked)
    hacks_offline();
}

// The switches it asked the runtime to change (bit 1 Grand Prix, 2 VS, 4 the detail distance). Called with the lock held.
static unsigned classic_enforce_locked(int fresh) {
    static const char *const keys[2] = {HACKS_CLASSIC_GP, HACKS_CLASSIC_VS};
    if (!g_set || !g_rt.cfg_get) return 0;
    if (fresh) {   // each going online tries again, and decides again from the next race on
        g_live = 1;
        g_tries[0] = g_tries[1] = 0, g_want_seen[0] = g_want_seen[1] = -1;
        g_have_base = 0, g_decided = 0, g_vs_want = 0;
    }
    if (!g_live) return 0;   // left online meanwhile
    ++g_tick;
    const int want[2] = {0, vs_wanted()};
    unsigned changed = 0;
    for (unsigned i = 0; i < 2; ++i) {
        if (hacks_cfg_bool(g_rt.cfg_get(keys[i])) == want[i]) {
            if (g_tries[i] >= LOUD_AFTER) mkwmp_log("hacks: %s is %s at last", keys[i], want[i] ? "on" : "off");
            g_tries[i] = 0, g_want_seen[i] = want[i];
            g_tried_at[i] = g_tick - RETRY_TICKS;   // as wanted: a change after it (the player's) is set at once
            continue;
        }
        if (g_want_seen[i] != want[i]) g_tries[i] = 0, g_want_seen[i] = want[i];   // a new decision: at once
        else if (g_tick - g_tried_at[i] < RETRY_TICKS) continue;                  // asked: give it a moment
        g_tried_at[i] = g_tick;
        const int r = g_set(HACKS_TAB, keys[i], want[i] ? "1" : "0");
        if (++g_tries[i] == LOUD_AFTER)   // a queued set that never lands, or a value the environment pins
            mkwmp_log("hacks: %s is still not %s after %u tries%s: this game may race a different course than the others",
                      keys[i], want[i] ? "on" : "off", g_tries[i], r ? " (refused by the runtime)" : "");
        else if (g_tries[i] < LOUD_AFTER)
            mkwmp_log("hacks: %s turned %s for online play%s", keys[i], want[i] ? "on" : "off",
                      r ? " (refused by the runtime)" : "");
        if (!r) {
            changed |= 1u << i;
            if (i == 1 && want[i]) g_vs_ours = 1;
        }
    }
    if (detail_enforce_locked(fresh)) changed |= 4;
    if (changed && g_apply) g_apply();
    return changed;
}

static unsigned classic_enforce(int fresh) {
    classic_lock();
    const unsigned changed = classic_enforce_locked(fresh);
    classic_unlock();
    return changed;
}

// Leaving online: nothing is set any more, and Classic VS goes back off if this mod asked for it on (offline it would make
// every VS race a course), also when that set is still queued
static void classic_release(void) {
    classic_lock();
    g_live = 0;
    g_have_base = 0, g_decided = 0, g_vs_want = 0;
    int changed = 0;
    if (g_vs_ours && g_set) {
        g_vs_ours = 0;
        const int r = g_set(HACKS_TAB, HACKS_CLASSIC_VS, "0");
        mkwmp_log("hacks: %s turned off: offline%s", HACKS_CLASSIC_VS, r ? " (refused by the runtime)" : "");
        changed |= !r;
    }
    changed |= detail_release_locked();
    if (changed && g_apply) g_apply();
    classic_unlock();
}

unsigned hacks_going_online(void) {
    int live = 0;
    const unsigned mask = decide_now(0, &live);
    if (!mask) {
        // what was refused, or what the card warned of before the first try, is allowed (the preview can be wrong: the
        // game's start decides)
        if ((g_shown || g_preview_said) && g_report) g_report(0);
        g_shown = 0, g_preview_said = 0;
        classic_enforce(1);
        return 0;
    }
    if (live) {   // asked again while a session is on: it ends as a watch's refusal does, the lock held until the player has left
        classic_release();
        refused(mask, "online refused (the online session ends)");
        return mask;
    }
    hacks_offline();   // no session yet: nothing to keep fair
    refused(mask, "online refused");
    return mask;
}

unsigned hacks_watch(void) {
    const unsigned mask = decide_now(1, NULL);
    if (!mask) {
        classic_enforce(0);   // the player switched one on while online (or nothing: no session)
        return 0;
    }
    // the session ends (npln.c makes the game leave); the lock stays held until it has (hacks_offline): released now,
    // 0.1.29's finish key, Laps and Items would act in what is left of this session
    classic_release();
    refused(mask, "online refused (the online session ends)");
    return mask;
}
