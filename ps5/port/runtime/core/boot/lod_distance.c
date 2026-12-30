// MKWMP_DETAIL_DISTANCE (Graphics tab), live: how far away objects appear, change to their simpler models and lose their
// shadows.
//
// 1.9.0 reads the console's LODDistanceRatio (2 in System/GymlArchive's general_format, what sdk/fs/romfs_res.c writes the
// setting to) and never uses it: nothing reads it again (a hardware watch on it from the start into a race, 23/12/2026).
// 1.8.0 has the same method in the same slot; whether it uses the ratio is not known, so with this hook it stays 2.
// The factor that counts is a field of the object that prepares the models' levels of detail, 1 from its constructor on.
// Once a frame its method copies it to a global, which multiplies every distance of the models' tables (visible, mesh,
// far model, shadow), but those of the few models marked to ignore it. The hook is on that method's vtable slot, as in
// race_scene.c. The console's 2 is the factor 1.
//
// What stays: the game loads an object at its own distance (500 m the small ones) and shows none before.
//
// (MKWMP, mkw-recomp b8fcff96 and 7db312b3) as upstream's but for the players of a split race, which the replay's shadow
// census (vk_exec_frame_views) told there and the port has not: here the controller applet's last answer
// (sdk/ov/ov_input.c ov_hid_players). The menu offers up to 4 (2x the console's): upstream's 6 and 8 are left out.
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "hacks.h"   // (MKWMP) hacks_locked
#include "host.h"
#include "platform/platform.h"
#include "version.h"

#define LOD_DISTANCE_HOST 0xc70   // patch page offset of host_lod_prepare
enum { LOD_FACTOR = 0x80 };       // the field, a float

static uint64_t orig;

// MKWMP_DETAIL_DISTANCE=dynamic (1.8.0 and 1.9.0): each of the 20 places that multiply a distance by the factor loads its address
// from the patch page (set lodread), so they need not share one. Only two kinds cost a frame anything (A/B blocks in one
// race, RTX 3060 Laptop at 90 fps, bound by the CPU, 26/12/2026): how far a model is drawn at all (VISIBLE), and where
// it changes to simpler ones (SIMPLER). The others stay the console's: 0.0 to 0.1 ms of 11. SIMPLER at 1/8 cannot be told
// apart in still pictures. VISIBLE at 0.35 loses the item boxes down the road, 0.5 keeps them, so it goes no lower.
enum { READERS = 20, READER_PTR = 0xb00, VISIBLE = 0xc400, SIMPLER = 0x13800 };
#define VISIBLE_MIN .5f
#define SIMPLER_AT .125f
static float cell[3];   // the factor of each kind: the others, VISIBLE, SIMPLER

// VISIBLE follows the time an image takes, a little every half second in a race so that nothing pops in a row: shorter
// while images come later than MKWMP_FPS asks (with auto the console's rate: 60, and 30 with three or four players, whose
// race would else count as late for its whole length), back toward the console's while they come on time. The players
// are those the controller applet last handed out: a race of one after a split one counts as one of 30 until the game
// asks again, so its objects are drawn at the console's distance down to 30 fps.
static float visible_now(void) {
    static float k = 1;
    static uint64_t last;
    static double sum;
    static int n;
    uint64_t now = plat_now_ns();
    double ms = last ? (double)(now - last) / 1e6 : 0;
    last = now;
    if (!race_scene_on() || ms > 100) return sum = 0, n = 0, k;
    sum += ms, n++;
    if (sum < 500) return k;
    int fps = atoi(cfg_value("MKWMP_FPS"));   // 0: auto, game
    double avg = sum / n, want = 1000.0 / (fps > 0 ? fps : ov_hid_players() > 2 ? 30 : 60);
    sum = 0, n = 0;
    if (avg > want * 1.02) k *= .85f;   // at 17.5 ms the race already runs at 95 % of its speed
    else if (avg < want * 1.005) k *= 1.03f;
    if (k < VISIBLE_MIN) k = VISIBLE_MIN;
    if (k > 1) k = 1;
    return k;
}

static void factors(float base, float k) {
    static int mode = -1;   // MKWMP_LOD_DYNAMIC=ab: only in the B blocks, to measure
    if (mode < 0) mode = rt_knob("LOD_DYNAMIC", "1");
    cell[0] = cell[1] = cell[2] = base * k;
    if (strcmp(cfg_value("MKWMP_DETAIL_DISTANCE"), "dynamic")) return;
    float v = visible_now();
    if (!RT_KNOB_ON(mode)) return;
    cell[1] = base * v;
    cell[2] = base * SIMPLER_AT;
}

static void host_lod_prepare(Cpu *c) {
    static float base, last;   // what the game had there, and what it was given
    float *f = (float *)(uintptr_t)(c->x[0] + LOD_FACTOR);
    if (*f != last) base = *f;
    float k = (float)cfg_double("MKWMP_DETAIL_DISTANCE") / 2;
    if (!(k >= .25f && k <= 8)) k = 1;
    // (ps5, stricter than upstream) online, under the hacks' lock (lock.c, MKWMP's built-in plugin): the console's
    // distance for every reader, as a fixed value scales all 20 and nothing proves them all draw-only; dynamic stays, it
    // scales only the two kinds that draw (factors). The setting applies again once the lock is released.
#ifdef __PROSPERO__
    int locked = hacks_locked();
    if (locked) k = 1;
#else
    int locked = 0;
#endif
    static float told = 1;
    static int told_locked;
    if (k != told || locked != told_locked)
        rt_log("detail distance: %gx the console's%s", (double)(told = k), (told_locked = locked) ? " (the hacks' lock)" : "");
    *f = last = base * k;
    factors(base, k);
    rt_call(c, orig, 8, c->x[0], c->x[1], c->x[2], c->x[3], c->x[4], c->x[5], c->x[6], c->x[7]);
}

void lod_distance_host(uint64_t patch_page) { rt_register_host(patch_page + LOD_DISTANCE_HOST, host_lod_prepare); }

#ifdef __PROSPERO__
// (ps5) One reset, at the first start of 2.1.11: whatever detail distance mkwmp.ini holds goes back to the console's 2,
// and MKWMP_LOD_RESET=1 says it was done, so what the player sets afterwards stays. 1.9.0 never applied the setting
// before (it reads LODDistanceRatio and does not use it; the setting is live since mkw-recomp b8fcff96), so nobody
// loses a choice they could see, and a Quality preset's 1, 1.5, 3 or 4 from before does not start to change anyone's
// frame rate. The PS5's presets leave the detail distance at the console's now (ui/menu/settings_tabs.cpp).
static void detail_reset_once(void) {
    const char *done = cfg_get("MKWMP_LOD_RESET"), *d = cfg_get("MKWMP_DETAIL_DISTANCE");
    if (done && strcmp(done, "0")) return;
    // a value of the environment hides the ini's: no reset and no marker yet, so a stale ini value is still reset at the
    // first start without it
    if (cfg_from_env("MKWMP_DETAIL_DISTANCE")) return;
    if (d && strcmp(d, "2")) {
        rt_log("detail distance: %s, never applied before this version: the console's again (once)", d);
        cfg_set("MKWMP_DETAIL_DISTANCE", "2");
    }
    cfg_set("MKWMP_LOD_RESET", "1");
    if (!cfg_save()) rt_log("detail distance: mkwmp.ini not written: the reset runs again at the next start");
}
#endif
// With main relocated, before the game runs
void lod_distance_init(uint64_t patch_page) {
#ifdef __PROSPERO__
    detail_reset_once();
#endif
    const RtVersion *v = rt_version();
    if ((v->number == 180 || v->number == 190) && cfg_bool("MKWMP_LOD_READ")) {
        uint64_t *ptrs = (uint64_t *)(uintptr_t)(patch_page + READER_PTR);
        cell[0] = cell[1] = cell[2] = 1;
        for (int i = 0; i < READERS; i++)
            ptrs[i] = (uint64_t)(uintptr_t)&cell[VISIBLE >> i & 1 ? 1 : SIMPLER >> i & 1 ? 2 : 0];
    }
    uint64_t *slot = (uint64_t *)(uintptr_t)rt_main_addr(v->lod_prepare_slot);
    if (!slot || *slot != rt_main_addr(v->lod_prepare_fn)) {
        rt_log("detail distance: game version %s takes it at start only (MKWMP_DETAIL_DISTANCE)", v->display);
        return;
    }
    orig = *slot;
    *slot = patch_page + LOD_DISTANCE_HOST;
}
