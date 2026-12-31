// No online play with mkw-recomp's cheating hacks (hacks.h): the settings as the mod reads them, the decision with and
// without the runtime's hacks_lock (plugin API 6), the refusal's log line and toast. A fake cfg_get, lock and toast.
//
//   $zig = "C:\Users\alcmo\tools\zig-x86_64-windows-0.15.2\zig.exe"
//   & $zig cc -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -o scratch\test_hacks.exe `
//       native\probe\tests\test_hacks.c native\probe\src\hacks.c
//   scratch\test_hacks.exe
#include "../src/hacks.h"
#include "../src/rtapi.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

RtApi g_rt;

static int failures, checks;
#define CHECK(c) do { ++checks; if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

// ---- the fakes
static char g_line[512], g_prev_line[512];
static int g_lines;
void mkwmp_log(const char *fmt, ...) {
    memcpy(g_prev_line, g_line, sizeof g_line);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_line, sizeof g_line, fmt, ap);
    va_end(ap);
    ++g_lines;
}

static const char *g_keys[16], *g_values[16];
static int g_n;
static void set(const char *key, const char *value) {
    for (int i = 0; i < g_n; ++i)
        if (!strcmp(g_keys[i], key)) { g_values[i] = value; return; }
    g_keys[g_n] = key, g_values[g_n] = value, ++g_n;
}
static const char *get(const char *key) {
    for (int i = 0; i < g_n; ++i)
        if (!strcmp(g_keys[i], key)) return g_values[i];
    return NULL;
}

static int g_lock_mask, g_lock_calls, g_locked;
static int fake_lock(int locked) {
    ++g_lock_calls;
    g_locked = locked;
    return locked ? g_lock_mask : 0;
}
static char g_toast[400];
static int g_toasts;
static void fake_toast(const char *title, const char *body) {
    snprintf(g_toast, sizeof g_toast, "%s | %s", title, body);
    ++g_toasts;
}

static unsigned g_reported;
static int g_reports;
static void fake_report(unsigned mask) {
    g_reported = mask;
    ++g_reports;
}

static int g_sets, g_applies, g_set_tab, g_set_result;
static char g_set_id[64], g_set_value[16];
static int fake_set(int tab, const char *id, const char *value) {
    ++g_sets;
    g_set_tab = tab;
    snprintf(g_set_id, sizeof g_set_id, "%s", id);
    snprintf(g_set_value, sizeof g_set_value, "%s", value);
    return g_set_result;
}
static void fake_apply(void) { ++g_applies; }

static uint32_t g_raced_now, g_raced_pushes;
static int g_raced_ok = 1;
static int fake_raced(uint32_t *newest, uint32_t *pushes) {
    if (!g_raced_ok) return 0;
    *newest = g_raced_now, *pushes = g_raced_pushes;
    return 1;
}
static void race(uint32_t course) { g_raced_ok = 1, g_raced_now = course, ++g_raced_pushes; }   // the game adds a raced course
static void raced_unreadable(void) { g_raced_ok = 0; }

// the mod's own settings: only the detail distance's marker
static char g_held_setting[32];
static int g_held_puts;
static int fake_setting_get(const char *key, char *out, size_t cap) {
    if (strcmp(key, HACKS_DETAIL_HELD)) return 0;
    snprintf(out, cap, "%s", g_held_setting);
    return 1;
}
static int fake_setting_set(const char *key, const char *value) {
    if (!strcmp(key, HACKS_DETAIL_HELD)) snprintf(g_held_setting, sizeof g_held_setting, "%s", value), ++g_held_puts;
    return 1;
}

int main(void) {
    // ---- the runtime's cfg-bool
    CHECK(!hacks_cfg_bool(NULL) && !hacks_cfg_bool("") && !hacks_cfg_bool("0") && !hacks_cfg_bool("off") && !hacks_cfg_bool("False"));
    CHECK(!hacks_cfg_bool("no") && !hacks_cfg_bool(" OFF ") && !hacks_cfg_bool("maybe"));
    CHECK(hacks_cfg_bool("1") && hacks_cfg_bool("on") && hacks_cfg_bool("TRUE") && hacks_cfg_bool("yes") && hacks_cfg_bool("2") && hacks_cfg_bool("-1"));

    // ---- the scan: only what can be used to cheat
    CHECK(hacks_scan(NULL) == 0 && hacks_scan(get) == 0);
    set("MKW_UNLOCK_ALL", "1"), set("MKW_SKIP_MOVIES", "1"), set("MKW_QUICK_RACE", "vs"), set("MKW_CLASSIC_GP", "1"), set("MKW_CLASSIC_VS", "1");
    CHECK(hacks_scan(get) == 0); // allowed online
    set("MKW_TURBO", "off");
    CHECK(hacks_scan(get) == 0);
    set("MKW_TURBO", "");
    CHECK(hacks_scan(get) == 0);
    set("MKW_TURBO", "2x");
    CHECK(hacks_scan(get) == HACK_TURBO);
    set("MKW_TURBO", "off");
    set("MKW_FREEZE_KEYS", "0");
    CHECK(hacks_scan(get) == 0);
    set("MKW_FREEZE_KEYS", "on");
    CHECK(hacks_scan(get) == HACK_FREEZE);
    set("MKW_FREEZE_KEYS", "");
    set("MKW_SEED", "  ");
    CHECK(hacks_scan(get) == 0);
    set("MKW_SEED", "1234");
    CHECK(hacks_scan(get) == HACK_SEED);
    set("MKW_SEED", "");
    set("MKW_INPUT_SCRIPT", "race.txt");
    CHECK(hacks_scan(get) == HACK_INPUT_SCRIPT);
    set("MKW_INPUT_SCRIPT", "");
    set("MKW_LOGIC_HZ", "60");
    CHECK(hacks_scan(get) == 0);
    set("MKW_LOGIC_HZ", "120");
    CHECK(hacks_scan(get) == HACK_LOGIC_HZ);
    set("MKW_TURBO", "4");
    CHECK(hacks_scan(get) == (HACK_TURBO | HACK_LOGIC_HZ));

    // ---- the words
    char out[200];
    hacks_describe(HACK_TURBO | HACK_LOGIC_HZ, 1, out, sizeof out);
    CHECK(!strcmp(out, "MKW_TURBO MKW_LOGIC_HZ"));
    hacks_describe(HACK_TURBO | HACK_FREEZE, 0, out, sizeof out);
    CHECK(!strcmp(out, "Turbo, Freeze keys"));
    CHECK(hacks_describe(0, 0, out, sizeof out) == 0 && !out[0]);

    // ---- the decision: without the lock the settings; with it only what the runtime could not neutralise (and only the
    // cheating bits of its mask: Unlock everything 64, Straight to 128, Skip movies 256, Classic 16 never count)
    CHECK(hacks_decide(HACK_TURBO, 0, 0) == HACK_TURBO);
    CHECK(hacks_decide(HACK_TURBO | HACK_FREEZE, 1, 0) == 0);
    CHECK(hacks_decide(HACK_TURBO, 1, HACK_SEED) == HACK_SEED);
    CHECK(hacks_decide(0, 1, 16 | 64 | 128 | 256) == 0);
    CHECK(hacks_decide(0, 1, 32 | 256) == HACK_LOGIC_HZ);

    // ---- going online on plugin API 4 / 5 (no lock): refused with a log line and a toast naming the setting
    g_rt.cfg_get = get;
    hacks_set_runtime(NULL, fake_toast);
    set("MKW_LOGIC_HZ", "");
    set("MKW_TURBO", "4");
    CHECK(hacks_going_online() == HACK_TURBO);
    CHECK(strstr(g_line, "hacks: MKW_TURBO on: online refused") == g_line);
    CHECK(g_toasts == 1 && strstr(g_toast, "Online play is off") && strstr(g_toast, "Turbo is on: online play is off while mkw-recomp's hacks are on"));
    CHECK(hacks_going_online() == HACK_TURBO && g_toasts == 1); // the same refusal again: logged, not shown twice
    set("MKW_TURBO", "off");
    CHECK(hacks_going_online() == 0 && hacks_watch() == 0);
    // a hack turned on while online: the session ends (watch)
    set("MKW_FREEZE_KEYS", "1");
    g_lines = 0;
    CHECK(hacks_watch() == HACK_FREEZE && g_lines == 1 && strstr(g_line, "hacks: MKW_FREEZE_KEYS on: online refused (the online session ends)"));
    CHECK(g_toasts == 2 && strstr(g_toast, "Freeze keys is on"));
    set("MKW_FREEZE_KEYS", "0");

    // ---- plugin API 6: locked while online; the live ones neutralised by the runtime do not refuse
    hacks_set_runtime(fake_lock, fake_toast);
    set("MKW_TURBO", "4");
    g_lock_mask = 0;
    CHECK(hacks_going_online() == 0 && g_locked == 1);
    CHECK(hacks_watch() == 0 && g_locked == 1);
    hacks_offline();
    CHECK(g_locked == 0);
    // a boot-only one it could not neutralise (the seed): refused, and the lock released
    g_lock_mask = HACK_SEED | 64;
    CHECK(hacks_going_online() == HACK_SEED && g_locked == 0 && strstr(g_line, "hacks: MKW_SEED on: online refused"));
    CHECK(g_toasts == 3 && strstr(g_toast, "Same randomness every time is on"));
    const int calls = g_lock_calls;
    hacks_offline(); // released already: not asked again
    CHECK(g_lock_calls == calls);

    // ---- the refusal's words: the launcher's way out, and native mode's (the runtime's own Settings > Hacks)
    char text[400];
    CHECK(hacks_refusal_text(0, 1, text, sizeof text) == 0 && !text[0]);
    hacks_refusal_text(HACK_TURBO, 0, text, sizeof text);
    CHECK(!strcmp(text, "Turbo is on: online play is off while mkw-recomp's hacks are on. Close the game and press PLAY in MKWRecompMP: it turns it off."));
    hacks_refusal_text(HACK_TURBO | HACK_FREEZE, 1, text, sizeof text);
    CHECK(!strcmp(text, "Turbo, Freeze keys are on: online play is off while mkw-recomp's hacks are on. Turn them off in Settings > Hacks, then choose Online Play again."));
    hacks_refusal_text(HACK_SEED, 1, text, sizeof text);   // applies when the game starts only
    CHECK(!strcmp(text, "Same randomness every time is on: online play is off while mkw-recomp's hacks are on. Turn it off in Settings > Hacks, then start the game again."));
    CHECK(hacks_refusal_text(HACK_TURBO, 1, text, 8) == 7 && strlen(text) == 7);

    // ---- native mode: the toast says where to turn them off, and the Online tab's card is told what refuses and when
    // nothing does any more
    set("MKW_TURBO", "off");
    g_lock_mask = HACK_LOGIC_HZ;
    hacks_set_native(1, fake_report);
    CHECK(hacks_going_online() == HACK_LOGIC_HZ && g_reports == 1 && g_reported == HACK_LOGIC_HZ);
    CHECK(g_toasts == 4 && strstr(g_toast, "A logic rate other than 60 is on") && strstr(g_toast, "Turn it off in Settings > Hacks, then start the game again.") &&
          !strstr(g_toast, "PLAY in MKWRecompMP"));
    CHECK(hacks_going_online() == HACK_LOGIC_HZ && g_reports == 1 && g_toasts == 4);   // the same refusal: told once
    g_lock_mask = 0;
    CHECK(hacks_going_online() == 0 && g_reports == 2 && g_reported == 0 && g_toasts == 4);   // allowed again: the card goes
    CHECK(hacks_going_online() == 0 && g_reports == 2);
    hacks_offline();
    // what would refuse, before the player tries: with the lock only what applies at the game's start; without it all
    set("MKW_TURBO", "4"), set("MKW_SEED", "7"), set("MKW_UNLOCK_ALL", "1");
    const int locks = g_lock_calls;
    CHECK(hacks_preview() == HACK_SEED && g_lock_calls == locks);   // nothing is locked to know it
    hacks_set_runtime(NULL, fake_toast);
    CHECK(hacks_preview() == (HACK_TURBO | HACK_SEED));
    set("MKW_TURBO", "off"), set("MKW_SEED", "");
    CHECK(hacks_preview() == 0);
    hacks_set_native(0, NULL);

    // ---- Classic Grand Prix and VS: turned off when going online, again when switched on while online, once per try
    hacks_set_runtime(NULL, fake_toast);
    set("MKW_CLASSIC_GP", "1"), set("MKW_CLASSIC_VS", "on");   // as 2.0.8 to 2.0.14 left them
    CHECK(hacks_going_online() == 0);   // no settings_set: nothing asked, nothing refused
    hacks_set_classic(fake_set, fake_apply);
    g_sets = 0, g_applies = 0;
    CHECK(hacks_going_online() == 0 && g_sets == 2 && g_applies == 1 && g_set_tab == HACKS_TAB && !strcmp(g_set_value, "0"));
    CHECK(strstr(g_line, "hacks: MKW_CLASSIC_VS turned off for online play") == g_line);
    CHECK(hacks_watch() == 0 && g_sets == 2 && g_applies == 1);   // not off yet (the frame has not come): not asked again
    set("MKW_CLASSIC_GP", "0"), set("MKW_CLASSIC_VS", "");   // off, and never set
    CHECK(hacks_watch() == 0 && hacks_going_online() == 0 && g_sets == 2);
    set("MKW_CLASSIC_GP", "1");   // the player switched it on while online
    CHECK(hacks_watch() == 0 && g_sets == 3 && g_applies == 2 && !strcmp(g_set_id, "MKW_CLASSIC_GP") && !strcmp(g_set_value, "0"));
    CHECK(hacks_watch() == 0 && g_sets == 3);
    CHECK(hacks_going_online() == 0 && g_sets == 4);   // a new going online tries again
    g_set_result = -1;   // the runtime refuses (no such row): logged, not applied
    set("MKW_CLASSIC_GP", "0"), set("MKW_CLASSIC_VS", "1");
    CHECK(hacks_going_online() == 0 && g_sets == 5 && g_applies == 3 && strstr(g_line, "(refused by the runtime)"));
    set("MKW_TURBO", "4");   // refused online: nothing is changed
    CHECK(hacks_going_online() == HACK_TURBO && g_sets == 5);
    hacks_set_classic(NULL, NULL);

    // ---- mixed Classic VS (2.0.19): the rule. About 1 race in 3 after a course is an intermission; the same course always
    // gives the same answer (every player decides alike); course 0 (unknown) is never one
    int roads = 0;
    for (uint32_t c = 1; c <= 30000; ++c) roads += hacks_road_after(c * 2654435761u);
    CHECK(roads > 9500 && roads < 10500);
    CHECK(!hacks_road_after(0) && hacks_road_after(0x1234567u) == hacks_road_after(0x1234567u));
    CHECK(hacks_mix32(0) == 0 && hacks_mix32(1) == 0x514e28b7u);   // MurmurHash3's fmix32
    uint32_t road = 0, course = 0;
    for (uint32_t c = 1; !road || !course; ++c) *(hacks_road_after(c) ? &road : &course) = c;

    // ---- mixed Classic VS: switched per race from the course the game adds to its raced list, off before the first race
    // here and when leaving
    set("MKW_TURBO", "off"), set("MKW_CLASSIC_GP", "0"), set("MKW_CLASSIC_VS", "0");
    g_set_result = 0, g_sets = 0, g_applies = 0;
    hacks_set_classic(fake_set, fake_apply);
    hacks_set_raced(fake_raced);
    raced_unreadable();   // unreadable when going online: the first read later is the history, not a race
    CHECK(hacks_going_online() == 0 && g_sets == 0);
    race(course);   // the game's history from before this lobby: the same course as the first race here, below
    CHECK(hacks_watch() == 0 && g_sets == 0);
    race(course);   // the first race here, on the same course again: a race all the same
    CHECK(hacks_watch() == 0 && g_sets == 1 && g_applies == 1 && !strcmp(g_set_id, "MKW_CLASSIC_VS") && !strcmp(g_set_value, "1"));
    CHECK(strstr(g_line, "MKW_CLASSIC_VS turned on for online play"));
    for (int i = 0; i < 4; ++i) CHECK(hacks_watch() == 0 && g_sets == 1);   // queued: given a moment
    CHECK(hacks_watch() == 0 && g_sets == 2);   // still not on after 5 ticks: asked again
    set("MKW_CLASSIC_VS", "1");   // the frame came
    CHECK(hacks_watch() == 0 && g_sets == 2);
    race(road);   // a race after which comes an intermission
    CHECK(hacks_watch() == 0 && g_sets == 3 && !strcmp(g_set_value, "0") && strstr(g_line, "MKW_CLASSIC_VS turned off"));
    set("MKW_CLASSIC_VS", "0");
    raced_unreadable();   // unreadable for a moment (a draw has the list cut): the decision stands
    CHECK(hacks_watch() == 0 && g_sets == 3);
    g_raced_ok = 1;
    race(course);
    CHECK(hacks_watch() == 0 && g_sets == 4 && !strcmp(g_set_value, "1"));
    hacks_offline();   // leaving with the set still queued (VS reads 0): off all the same, and nothing set after it
    CHECK(g_sets == 5 && !strcmp(g_set_value, "0") && strstr(g_line, "MKW_CLASSIC_VS turned off: offline"));
    race(course);
    CHECK(hacks_watch() == 0 && g_sets == 5);   // a watch that was under way when the player left
    hacks_offline();   // once
    CHECK(g_sets == 5);
    // a set that never lands: warned in the log after 3 tries
    g_lines = 0;
    CHECK(hacks_going_online() == 0 && g_sets == 5);
    race(course);
    for (int i = 0; i < 11; ++i) hacks_watch();
    CHECK(g_sets == 8 && strstr(g_line, "MKW_CLASSIC_VS is still not on after 3 tries"));
    for (int i = 0; i < 20; ++i) hacks_watch();
    CHECK(g_sets == 12);   // still asked, every 5 ticks, without more lines
    set("MKW_CLASSIC_VS", "1");
    CHECK(hacks_watch() == 0 && strstr(g_line, "MKW_CLASSIC_VS is on at last"));
    hacks_offline();
    set("MKW_CLASSIC_VS", "0");
    // the player's own Classic VS from offline is turned off going online, and not turned on again when leaving
    const int before = g_sets;
    set("MKW_CLASSIC_VS", "1");
    CHECK(hacks_going_online() == 0 && g_sets == before + 1 && !strcmp(g_set_value, "0"));
    set("MKW_CLASSIC_VS", "0");
    hacks_offline();
    CHECK(g_sets == before + 1);
    hacks_set_raced(NULL), hacks_set_classic(NULL, NULL);

    // ---- a frame rate above 60 (mkw-recomp 0.1.29's Graphics > Frame rate over 60, "monitor", "unlimited"): 120 Hz
    // logic, which hacks_lock reports as the logic rate. Named as the frame rate it is; an MKW_LOGIC_HZ asked for keeps
    // the logic rate's words
    set("MKW_TURBO", "off"), set("MKW_LOGIC_HZ", ""), set("MKW_SEED", "");
    static const char *const kFree[] = {"90", "120", "144", "165", "240", "monitor", "unlimited", " 120 ", "1000", "31"};
    for (size_t i = 0; i < sizeof kFree / sizeof kFree[0]; ++i) {
        set("MKW_FPS", kFree[i]);
        CHECK(hacks_scan(get) == HACK_FREE_FPS);
    }
    // the console's rates, 0.1.26's whole list (auto, game, 60, 30, 20, 15), unset, and what 0.1.29's atoi reads as 30 or less
    static const char *const kConsole[] = {"auto", "game", "60", "30", "20", "15", "", "0", "-120", "Monitor"};
    for (size_t i = 0; i < sizeof kConsole / sizeof kConsole[0]; ++i) {
        set("MKW_FPS", kConsole[i]);
        CHECK(hacks_scan(get) == 0);
    }
    set("MKW_FPS", "144");
    set("MKW_LAN", "1");   // LAN play keeps 60 Hz (frame_logic_hz)
    CHECK(hacks_scan(get) == 0);
    set("MKW_LAN", "0");
    set("MKW_LOGIC_HZ", "60");
    CHECK(hacks_scan(get) == HACK_FREE_FPS);
    set("MKW_LOGIC_HZ", "120");
    CHECK(hacks_scan(get) == HACK_LOGIC_HZ);
    // the decision: the lock's logic rate is the frame rate's when no other rate was asked for; without the lock (a
    // runtime before 0.1.29) the setting refuses nothing, and the bit is never read from the lock's mask
    CHECK(hacks_decide(HACK_FREE_FPS, 1, HACK_LOGIC_HZ) == HACK_FREE_FPS);
    CHECK(hacks_decide(HACK_FREE_FPS, 1, HACK_SEED | HACK_LOGIC_HZ | HACK_CODE_MODS) == (HACK_SEED | HACK_FREE_FPS));
    CHECK(hacks_decide(HACK_LOGIC_HZ, 1, HACK_LOGIC_HZ) == HACK_LOGIC_HZ);
    CHECK(hacks_decide(HACK_FREE_FPS, 1, 0) == 0);   // game 1.8.0: the runtime did not run it
    CHECK(hacks_decide(HACK_FREE_FPS, 0, 0) == 0);
    CHECK(hacks_decide(0, 1, HACK_FREE_FPS) == 0);
    // the words
    hacks_describe(HACK_FREE_FPS, 1, out, sizeof out);
    CHECK(!strcmp(out, "MKW_FPS"));
    hacks_refusal_text(HACK_FREE_FPS, 1, text, sizeof text);
    CHECK(!strcmp(text, "The game started at a frame rate above 60 (or with a logic-rate setting): online play does not allow it yet. Set the frame rate to 60 in Settings > Graphics, then start the game again."));
    hacks_refusal_text(HACK_FREE_FPS, 0, text, sizeof text);
    CHECK(!strcmp(text, "The game started at a frame rate above 60 (or with a logic-rate setting): online play does not allow it yet. Set the game's frame rate to 60, then start the game again."));
    hacks_refusal_text(HACK_SEED | HACK_FREE_FPS, 1, text, sizeof text);
    CHECK(!strcmp(text, "Same randomness every time is on: online play is off while mkw-recomp's hacks are on. Turn it off in Settings > Hacks and set the frame rate to 60 in Settings > Graphics (the game started above 60, which online play does not allow yet), then start the game again."));
    hacks_refusal_text(HACK_TURBO | HACK_FREE_FPS, 0, text, sizeof text);
    CHECK(!strcmp(text, "Turbo is on: online play is off while mkw-recomp's hacks are on. Close the game and press PLAY in MKWRecompMP: it turns it off. Set the game's frame rate to 60 too: the game started above 60, which online play does not allow yet."));
    CHECK(hacks_refusal_text(HACK_FREE_FPS, 1, text, 8) == 7 && strlen(text) == 7);
    // going online on 0.1.29 at 144 fps: refused, the toast and the Online tab's card name the frame rate, the lock released
    set("MKW_LOGIC_HZ", "");
    hacks_set_runtime(fake_lock, fake_toast);
    hacks_set_native(1, fake_report);
    g_lock_mask = HACK_LOGIC_HZ;
    int toasts = g_toasts, reports = g_reports;
    CHECK(hacks_going_online() == HACK_FREE_FPS && g_locked == 0 && strstr(g_line, "hacks: MKW_FPS on: online refused") == g_line);
    CHECK(g_toasts == toasts + 1 && strstr(g_toast, "Online play is off | The game started at a frame rate above 60") && strstr(g_toast, "in Settings > Graphics, then start the game again.") &&
          !strstr(g_toast, "Hacks"));
    CHECK(g_reports == reports + 1 && g_reported == HACK_FREE_FPS);
    // MKW_LOGIC_HZ=120 asked for where no frame rate above 60 is run (hacks_set_free_fps not said: game 1.8.0, an older
    // runtime): the logic rate's words as before
    set("MKW_LOGIC_HZ", "120");
    CHECK(hacks_going_online() == HACK_LOGIC_HZ && g_locked == 0 && g_reported == HACK_LOGIC_HZ);
    CHECK(g_toasts == toasts + 2 && strstr(g_toast, "A logic rate other than 60 is on") && strstr(g_toast, "Turn it off in Settings > Hacks, then start the game again."));
    // the card before the first try: the frame rate where the runtime and the game run one (0.1.29, game 1.9.0)
    set("MKW_LOGIC_HZ", "");
    const int locks2 = g_lock_calls;
    CHECK(hacks_preview() == 0);   // hacks_set_free_fps not said: 0.1.26, or game 1.8.0
    hacks_set_free_fps(1);
    CHECK(hacks_preview() == HACK_FREE_FPS && g_lock_calls == locks2);
    hacks_refusal_text(hacks_preview(), 1, text, sizeof text);
    CHECK(strstr(text, "The game started at a frame rate above 60") == text);
    set("MKW_SEED", "7");
    CHECK(hacks_preview() == (HACK_SEED | HACK_FREE_FPS));
    set("MKW_SEED", ""), set("MKW_LOGIC_HZ", "120");
    CHECK(hacks_preview() == HACK_FREE_FPS);   // 0.1.29 ignores mkw.ini's MKW_LOGIC_HZ, but the frame rate still refuses
    set("MKW_LOGIC_HZ", ""), set("MKW_FPS", "60");
    CHECK(hacks_preview() == 0);
    // refused at 144, then Frame rate set to 60 without a restart: the game still runs the rate it started with, which
    // the lock reports and the settings do not show; the words stay the frame rate's, with the restart
    g_lock_mask = HACK_LOGIC_HZ;
    hacks_set_native(1, fake_report);
    int toasts2 = g_toasts;   // the last refusal was the logic rate's (above): this one is shown
    g_toast[0] = 0;
    CHECK(hacks_scan(get) == 0);
    CHECK(hacks_going_online() == HACK_FREE_FPS && g_locked == 0 && g_reported == HACK_FREE_FPS && g_toasts == toasts2 + 1);
    CHECK(strstr(g_toast, "The game started at a frame rate above 60") && strstr(g_toast, "then start the game again.") && !strstr(g_toast, "Settings > Hacks"));
    // a stale logic_hz = 120 in mkw.ini (0.1.29 ignores it) with a frame rate of 144: the frame rate's words too
    set("MKW_LOGIC_HZ", "120"), set("MKW_FPS", "144");
    CHECK(hacks_scan(get) == HACK_LOGIC_HZ);
    CHECK(hacks_preview() == HACK_FREE_FPS);   // the card warns of the frame rate beside the stale logic_hz
    g_lock_mask = 0;   // allowed once in between, so the same refusal is shown again
    CHECK(hacks_going_online() == 0);
    hacks_offline();
    g_lock_mask = HACK_LOGIC_HZ;
    int toasts3 = g_toasts;
    g_toast[0] = 0;
    CHECK(hacks_going_online() == HACK_FREE_FPS && g_locked == 0 && g_toasts == toasts3 + 1);
    CHECK(strstr(g_toast, "The game started at a frame rate above 60 (or with a logic-rate setting)") && !strstr(g_toast, "Settings > Hacks"));
    // the log keeps the cause as found, the line before the refusal's: the lock's mask and the settings
    CHECK(strstr(g_prev_line, "hacks: the runtime's lock reports 0x20") == g_prev_line && strstr(g_prev_line, "the settings now: MKW_LOGIC_HZ"));
    hacks_refusal_text(HACK_SEED | HACK_FREE_FPS, 0, text, sizeof text);   // launcher mode, with the seed
    CHECK(strstr(text, "PLAY in MKWRecompMP") && strstr(text, "the game started above 60"));
    // the card before the first try: a stale logic_hz = 120 in mkw.ini at 60 fps warns of nothing (0.1.29 ignores it)
    set("MKW_FPS", "60");
    CHECK(hacks_preview() == 0);
    g_lock_mask = 0;
    CHECK(hacks_going_online() == 0);   // allowed: what was refused above is told 0
    hacks_offline();
    // a warning the start did not bear out (144 chosen after the game started at 60): the next allowed going online
    // clears the card, once
    set("MKW_LOGIC_HZ", ""), set("MKW_FPS", "144");
    CHECK(hacks_preview() == HACK_FREE_FPS);
    reports = g_reports;
    CHECK(hacks_going_online() == 0 && g_reports == reports + 1 && g_reported == 0);
    hacks_offline();
    const int lines = g_lines;
    CHECK(hacks_going_online() == 0 && g_reports == reports + 1 && g_lines == lines);   // allowed: nothing logged
    hacks_offline();
    set("MKW_LOGIC_HZ", "");
    hacks_set_runtime(NULL, fake_toast);   // no lock: a runtime before 0.1.29, the setting refuses nothing
    set("MKW_FPS", "144");
    CHECK(hacks_preview() == 0 && hacks_going_online() == 0);
    hacks_offline();
    hacks_set_free_fps(0), hacks_set_native(0, NULL);
    set("MKW_FPS", "");

    // ---- a refusal while online keeps the runtime's lock until the player has left (0.1.29's finish key, Laps and Items
    // stay inert for what is left of the session); a watch after leaving takes nothing again
    hacks_set_runtime(fake_lock, fake_toast);
    g_lock_mask = 0;
    CHECK(hacks_going_online() == 0 && g_locked == 1);
    g_lock_mask = HACK_SEED;   // MKW_CTL's "ctl set MKW_SEED 1" while online
    toasts = g_toasts;
    CHECK(hacks_watch() == HACK_SEED && g_locked == 1 && g_toasts == toasts + 1 && strstr(g_line, "online refused (the online session ends)"));
    int calls2 = g_lock_calls;
    CHECK(hacks_watch() == 0 && g_lock_calls == calls2 && g_locked == 1);   // the session ended: nothing decided, still held
    hacks_offline();   // the game left (ov_nifm_cancel)
    CHECK(g_locked == 0 && g_lock_calls == calls2 + 1);
    // a watch tick under way when the player left: it locks nothing again
    g_lock_mask = 0;
    CHECK(hacks_going_online() == 0 && g_locked == 1);
    hacks_offline();
    calls2 = g_lock_calls;
    CHECK(hacks_watch() == 0 && g_locked == 0 && g_lock_calls == calls2);
    hacks_offline();
    CHECK(g_lock_calls == calls2);   // released already: not asked again
    // going online asked again while a session is on and refused: the same as a watch's refusal
    CHECK(hacks_going_online() == 0 && g_locked == 1);
    g_lock_mask = HACK_SEED;
    CHECK(hacks_going_online() == HACK_SEED && g_locked == 1);
    CHECK(hacks_watch() == 0 && g_locked == 1);
    hacks_offline();
    CHECK(g_locked == 0);
    // refused before any session: released at once, as before
    CHECK(hacks_going_online() == HACK_SEED && g_locked == 0);
    g_lock_mask = 0;
    hacks_set_runtime(NULL, NULL);

    // ---- the detail distance online (2026-12-31): a fixed value other than the console's 2 is held at 2 and put back
    // when leaving; "dynamic" stays
    CHECK(hacks_detail_other("3") && hacks_detail_other("4") && hacks_detail_other("1") && hacks_detail_other("1.5"));
    CHECK(hacks_detail_other("8") && hacks_detail_other("16") && hacks_detail_other(" 3 ") && hacks_detail_other("0.5"));
    CHECK(!hacks_detail_other(NULL) && !hacks_detail_other("") && !hacks_detail_other("2") && !hacks_detail_other("2.0"));
    CHECK(!hacks_detail_other("dynamic") && !hacks_detail_other("0.4") && !hacks_detail_other("17") && !hacks_detail_other("3x"));
    set("MKW_TURBO", "off"), set("MKW_SEED", ""), set("MKW_CLASSIC_GP", "0"), set("MKW_CLASSIC_VS", "0");
    set("MKW_DETAIL_DISTANCE", "4");
    g_set_result = 0, g_sets = 0, g_applies = 0;
    hacks_set_classic(fake_set, fake_apply);
    // not set up (an older runtime, the PS5 build): left alone
    CHECK(hacks_going_online() == 0 && g_sets == 0);
    hacks_offline();
    CHECK(g_sets == 0);
    hacks_set_detail(fake_setting_get, fake_setting_set);
    hacks_detail_recover();   // no marker: nothing
    CHECK(g_sets == 0 && g_held_puts == 0);
    // going online at Ultra's 4: kept, the row set to 2, applied
    CHECK(hacks_going_online() == 0 && g_sets == 1 && g_applies == 1 && g_set_tab == HACKS_GRAPHICS_TAB);
    CHECK(!strcmp(g_set_id, "MKW_DETAIL_DISTANCE") && !strcmp(g_set_value, "2") && !strcmp(g_held_setting, "4"));
    CHECK(strstr(g_line, "hacks: detail distance 4 held at the console's 2 while online") == g_line);
    for (int i = 0; i < 4; ++i) CHECK(hacks_watch() == 0 && g_sets == 1);   // queued: given a moment
    CHECK(hacks_watch() == 0 && g_sets == 2);   // still 4 after 5 ticks: asked again
    set("MKW_DETAIL_DISTANCE", "2");   // the frame came
    CHECK(hacks_watch() == 0 && g_sets == 2 && !strcmp(g_held_setting, "4"));
    // High picked online (3): kept instead, held at 2 at once
    set("MKW_DETAIL_DISTANCE", "3");
    CHECK(hacks_watch() == 0 && g_sets == 3 && !strcmp(g_set_value, "2") && !strcmp(g_held_setting, "3"));
    set("MKW_DETAIL_DISTANCE", "2");
    // leaving: the kept value back, the marker cleared
    hacks_offline();
    CHECK(g_sets == 4 && !strcmp(g_set_value, "3") && !g_held_setting[0] && strstr(g_line, "hacks: detail distance back to 3: offline"));
    hacks_offline();   // once
    CHECK(g_sets == 4);
    // the console's, unset or "dynamic": nothing set going online or leaving
    static const char *const kLeft[] = {"2", "", "dynamic"};
    for (size_t i = 0; i < sizeof kLeft / sizeof kLeft[0]; ++i) {
        set("MKW_DETAIL_DISTANCE", kLeft[i]);
        CHECK(hacks_going_online() == 0 && hacks_watch() == 0 && g_sets == 4);
        hacks_offline();
        CHECK(g_sets == 4);
    }
    // "dynamic" picked online while 1.5 was held: the player's choice, nothing put back
    set("MKW_DETAIL_DISTANCE", "1.5");
    CHECK(hacks_going_online() == 0 && g_sets == 5 && !strcmp(g_held_setting, "1.5"));
    set("MKW_DETAIL_DISTANCE", "dynamic");
    CHECK(hacks_watch() == 0 && g_sets == 5 && !g_held_setting[0] && strstr(g_line, "dynamic chosen online: 1.5 is not put back"));
    hacks_offline();
    CHECK(g_sets == 5);
    // a set that never lands (an environment's value): warned after 3 tries
    set("MKW_DETAIL_DISTANCE", "6");
    CHECK(hacks_going_online() == 0 && g_sets == 6);
    for (int i = 0; i < 11; ++i) hacks_watch();
    CHECK(g_sets == 8 && strstr(g_line, "detail distance is still 6 after 3 tries"));
    set("MKW_DETAIL_DISTANCE", "2");
    CHECK(hacks_watch() == 0 && strstr(g_line, "detail distance is the console's at last"));
    hacks_offline();
    CHECK(g_sets == 9 && !strcmp(g_set_value, "6"));
    // a refusal while online (Turbo without the lock) ends the session: the distance goes back as when leaving
    set("MKW_DETAIL_DISTANCE", "4");
    CHECK(hacks_going_online() == 0 && g_sets == 10);
    set("MKW_DETAIL_DISTANCE", "2"), set("MKW_TURBO", "4");
    hacks_set_runtime(NULL, fake_toast);
    CHECK(hacks_watch() == HACK_TURBO && g_sets == 11 && !strcmp(g_set_value, "4") && !g_held_setting[0]);
    set("MKW_TURBO", "off");
    hacks_offline();
    CHECK(g_sets == 11);
    // the runtime refuses the row: logged, not applied
    set("MKW_DETAIL_DISTANCE", "3");
    g_set_result = -1;
    const int applies = g_applies;
    CHECK(hacks_going_online() == 0 && g_sets == 12 && g_applies == applies && strstr(g_line, "refused by the runtime"));
    g_set_result = 0;
    set("MKW_DETAIL_DISTANCE", "2");
    hacks_offline();
    // the game ends while online (last: hacks_exit is the process's end): the marker stays, and the next start puts the
    // distance back while the row still reads 2; a row the player changed since keeps theirs
    set("MKW_DETAIL_DISTANCE", "4");
    CHECK(hacks_going_online() == 0 && !strcmp(g_held_setting, "4"));
    set("MKW_DETAIL_DISTANCE", "2");
    hacks_exit();
    CHECK(!strcmp(g_set_value, "4") && !strcmp(g_held_setting, "4"));
    const int sets = g_sets;
    hacks_set_detail(fake_setting_get, fake_setting_set);   // the next start
    hacks_detail_recover();
    CHECK(g_sets == sets + 1 && !strcmp(g_set_value, "4") && !g_held_setting[0] && strstr(g_line, "back to 4 (the game ended while online)"));
    snprintf(g_held_setting, sizeof g_held_setting, "4");
    set("MKW_DETAIL_DISTANCE", "1");
    hacks_detail_recover();
    CHECK(g_sets == sets + 1 && !g_held_setting[0]);
    hacks_set_detail(NULL, NULL), hacks_set_classic(NULL, NULL), hacks_set_runtime(NULL, NULL);

    printf("test_hacks: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
