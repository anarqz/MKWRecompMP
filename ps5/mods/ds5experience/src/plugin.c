// SPDX-License-Identifier: GPL-3.0-or-later
// DS5Experience: the DualSense's features in Mario Kart World on the PS5. A built-in plugin of the title
// (ps5/build/build.sh --plugin mods/ds5experience), started as the mod DS5Experience (its folder on the console:
// mods/DS5Experience, with its texts); its pages are ui.c's.
//
// What runs where:
//   - mkw_plugin_init (the main thread, before the game loads): the settings, the pad filter, the worker thread;
//   - the pad filter (the game's input reads): R2 and L2 as the accelerator and the brake when the player wants it,
//     and whether player 1 holds the accelerator. It only moves bits: no wait, no guest code;
//   - the worker thread: finds player 1's controller about once a second (pad.h) and sends the right trigger's effect
//     when what it should be changes (triggers.h), at most 30 times a second. Its calls into libScePad are the only
//     ones of the mod, so they need no lock;
//   - the speaker's thread (speaker.h): the item boxes' and the items' sounds on the controller's speaker;
//   - on_exit: the triggers let go before the process ends (an effect stays on the controller until it is replaced),
//     and the sounds go back to the TV.
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ds5.h"
#include "pad.h"
#include "speaker.h"
#include "triggers.h"

static const MkwPluginApi *g_api;
// the defaults, on a DualSense: everything on but r2_accel, which changes the game's own buttons, and speaker_all, which
// takes the whole sound off the TV: the player turns those on
static volatile int g_set[DS5_SET_COUNT] = {1, 1, 0, 1, 1, 1, 0};
static volatile int g_detected, g_accel, g_stop;
static pthread_t g_worker;
static int g_worker_started;

const char *const ds5_setting_key[DS5_SET_COUNT] = {"enabled", "triggers", "r2_accel", "rumble", "speaker_itembox",
                                                    "speaker_items", "speaker_all"};

int ds5_setting(int which) {
    return which >= 0 && which < DS5_SET_COUNT ? __atomic_load_n(&g_set[which], __ATOMIC_RELAXED) : 0;
}

void ds5_setting_store(int which, int on) {
    if (which < 0 || which >= DS5_SET_COUNT) return;
    __atomic_store_n(&g_set[which], on ? 1 : 0, __ATOMIC_RELAXED);
    if (g_api && g_api->setting_set) g_api->setting_set(ds5_setting_key[which], on ? "1" : "0");
}

void ds5_settings_load(int (*get)(const char *key, char *out, size_t cap)) {
    for (int i = 0; i < DS5_SET_COUNT && get; i++) {
        char v[8];
        if (get(ds5_setting_key[i], v, sizeof v)) __atomic_store_n(&g_set[i], v[0] == '1', __ATOMIC_RELAXED);
    }
}

int ds5_detected(void) { return __atomic_load_n(&g_detected, __ATOMIC_ACQUIRE); }

// The game reads player 1's pad: with "R2 accelerates" on, R2 (ZR) presses A and L2 (ZL) presses B instead. L1 (L)
// still uses an item and R1 (R) still hops and drifts, as they do in the game's own layout.
static void pad_filter(MkwPad *pad, void *user) {
    (void)user;
    if (pad->player != 0) return;
    if (ds5_detected() && ds5_setting(DS5_SET_ENABLED) && ds5_setting(DS5_SET_R2_ACCEL)) {
        if (pad->buttons & 1ull << MKW_PAD_ZR) pad->buttons = (pad->buttons & ~(1ull << MKW_PAD_ZR)) | 1ull << MKW_PAD_A;
        if (pad->buttons & 1ull << MKW_PAD_ZL) pad->buttons = (pad->buttons & ~(1ull << MKW_PAD_ZL)) | 1ull << MKW_PAD_B;
    }
    __atomic_store_n(&g_accel, (pad->buttons >> MKW_PAD_A & 1) != 0, __ATOMIC_RELAXED);
}

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

static void *worker(void *arg) {
    (void)arg;
    Ds5Pad pad = {0, 0, -1, -1};
    Ds5Trig sent = {DS5_TRIG_OFF, 0, 0};
    int sent_valid = 0, logged_ok = 0, logged_fail = 0;
    uint64_t next_poll = 0;
    while (!__atomic_load_n(&g_stop, __ATOMIC_ACQUIRE)) {
        uint64_t t = now_ms();
        if (t >= next_poll) {
            next_poll = t + 1000;
            if (ds5_pad_poll(&pad, g_api->log)) {
                __atomic_store_n(&g_detected, pad.ds5, __ATOMIC_RELEASE);
                sent_valid = 0;   // another handle: send the effect again
                ds5_ui_invalidate();
            }
        }
        Ds5TrigIn in = {
            .on = pad.ds5 && ds5_setting(DS5_SET_ENABLED) && ds5_setting(DS5_SET_TRIGGERS),
            .r2_accel = ds5_setting(DS5_SET_R2_ACCEL),
            .driving = 1,
            .accel = __atomic_load_n(&g_accel, __ATOMIC_RELAXED),
            .offroad = 0,
        };
        Ds5Trig want = ds5_r2_effect(&in);
        if (pad.pad && (!sent_valid || !ds5_trig_same(want, sent))) {
            int r = ds5_pad_r2(want.mode, want.position, want.strength);
            if (r == 0 && !logged_ok)
                logged_ok = 1, g_api->log("ds5: R2 effect sent (mode %d, position %d, strength %d)", want.mode,
                                          want.position, want.strength);
            if (r < 0 && !logged_fail)
                logged_fail = 1, g_api->log("ds5: scePadSetTriggerEffect refused R2's effect (mode %d): %#x", want.mode,
                                            (unsigned)r);
            sent = want, sent_valid = 1;   // a refusal is not sent again at each turn: the next change or poll tries
        }
        usleep(33000);
    }
    ds5_pad_release();
    return NULL;
}

static void on_exit_cb(void *user) {
    (void)user;
    ds5_speaker_stop();
    if (!g_worker_started) return;
    __atomic_store_n(&g_stop, 1, __ATOMIC_RELEASE);
    pthread_join(g_worker, NULL);
    g_worker_started = 0;
}

MKW_PLUGIN_EXPORT int mkw_plugin_init(const MkwPluginApi *api, uint32_t api_version, const char **message) {
    (void)api_version;
    if (!api || api->size < offsetof(MkwPluginApi, input_filter) + sizeof api->input_filter || !api->input_filter) {
        *message = "DS5Experience needs a runtime with the plugin API's pad filter (version 4)";
        return 1;
    }
    g_api = api;
    ds5_settings_load(api->setting_get);
    api->input_filter(pad_filter, NULL);
    api->on_exit(on_exit_cb, NULL);
    g_worker_started = pthread_create(&g_worker, NULL, worker, NULL) == 0;
    ds5_speaker_start(api);   // its routes now: before the game loads a sound
    api->log("ds5: DS5Experience started (game %s); worker %s", api->game_version ? api->game_version : "?",
             g_worker_started ? "running" : "NOT started");
    return 0;
}

MKW_PLUGIN_EXPORT int mkw_ui_init(const MkwUiApi *ui, uint32_t ui_version, const char **message) {
    (void)ui_version;
    if (!ds5_ui_register(ui)) {
        *message = "DS5Experience could not register its pages";
        return 1;
    }
    return 0;
}
