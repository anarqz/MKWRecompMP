// SPDX-License-Identifier: GPL-3.0-or-later
// The item boxes' and the items' sounds on player 1's DualSense speaker, or every sound of the game ("all sounds").
//
// The game's sounds: three "audio" routes of the runtime (port/runtime/plugin/mkw_audio.h), each a list of the sounds'
// names as the game's files spell them. While the player has a route's row on and holds a DualSense, the route is
// MOVEd: the runtime's mixer leaves its voices out of the TV's sound and hands them to this thread, mono at 48 kHz,
// already at the game's level for that sound (its distance, the effects and master volumes). Off, the route goes back
// to the TV: nothing is lost when the speaker cannot be opened.
//
// The speaker: libSceAudioOut's pad-speaker port of the user who started the title (player 1, as pad_ps5.c),
// sceAudioOutOpen(user, PADSPK = 4, 0, 256 frames, 48000 Hz, S16 mono = 0), stereo (1) if mono is refused; its level
// to 0 dB (sceAudioOutSetMixLevelPadSpk 32768: the system's default is about -9 dB, too quiet next to the TV). The
// port type and the formats are the published SDK's values, as several projects use them (WujekFoliarz/duaLib, MIT;
// punktfunk client-ps5, Apache-2.0; read for the facts only: shadPS4, GPL). sceAudioOutOutput blocks for a grain:
// it is what paces this thread. The runtime has already called sceAudioOutInit (platform/sdl_ps5.c).
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ds5.h"
#include "mkw_audio.h"
#include "speaker.h"
#include "speaker_mix.h"

// Plain imports (the SDK's stubs export them all): the console's loader leaves a weak import NULL (pad_ps5.c).
int sceUserServiceGetInitialUser(int32_t *user);
int sceAudioOutOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int32_t port, const void *samples);
int sceAudioOutClose(int32_t port);
int sceAudioOutSetMixLevelPadSpk(int32_t port, int32_t level);

enum { PORT_PADSPK = 4, FORMAT_S16_MONO = 0, FORMAT_S16_STEREO = 1, MIX_LEVEL_0DB = 32768, RATE = 48000 };
enum { ROUTE_ITEMBOX, ROUTE_ITEMS, ROUTE_ALL, ROUTE_COUNT };

// (c) picking up an item box, anyone's: the box breaking (yours "Human", another racer's "Other"), the food boxes, the
// item panels and the item car's drop, and your item roulette spinning and stopping. Not the vote roulette of the
// lobby (SE_UI_VoteRoulette*, another prefix) nor a box appearing.
static const char *const kItemBox[] = {
    "SE_Obj_ItemBox_Break_*", "SE_CmnObj_ItemBoxFood_Break*", "SE_Obj_ItemPanel_Active_*",
    "SE_MobVehicle_Car_ItemCar_ItemPop_*", "SE_UI_ItemRoulette_*", "SE_UI_Roulette_*",
};
// (d) the items: every SE_Item_* (each item's use, flight, hits and loops), the feather, a Bullet Bill's hit, the
// throw, the crown's and the bombs' bounces, the incoming item's alarm. Not the Super Star's music, which is music.
static const char *const kItems[] = {
    "SE_Item_*",       "SE_ItemFeather_*", "SE_Hit_Item_*",   "SE_Driver_ItemThrow*",
    "SE_Collide_Item_*", "Ap_Land_Item_*", "SE_UI_ItemAlarm*", "!SE_Item_Star_BGM_*",
};
// "All sounds": every other named sound, music and voices too. A voice belongs to the first route whose patterns take
// it (audio_route.c), so this one is added last: the item boxes and the items stay on their own routes, and "all"
// moves the three together.
static const char *const kAll[] = {"*"};

static const MkwPluginApi *g_api;
static const MkwAudioApi *g_audio;
static int g_route[ROUTE_COUNT];
static const int kSetting[ROUTE_COUNT] = {DS5_SET_SPEAKER_ITEMBOX, DS5_SET_SPEAKER_ITEMS, -1};   // -1: only "all"
static atomic_int g_stop;
static pthread_t g_thread;
static int g_started;

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}

typedef struct {
    int32_t port;   // -1 closed
    int stereo;
} Speaker;

static int speaker_open(Speaker *s) {
    int32_t user = -1;
    int r = sceUserServiceGetInitialUser(&user);
    if (r < 0) return r;
    s->stereo = 0;
    s->port = sceAudioOutOpen(user, PORT_PADSPK, 0, SPK_GRAIN, RATE, FORMAT_S16_MONO);
    if (s->port < 0) {
        int mono = s->port;
        s->port = sceAudioOutOpen(user, PORT_PADSPK, 0, SPK_GRAIN, RATE, FORMAT_S16_STEREO);
        s->stereo = 1;
        if (s->port < 0) {
            r = s->port;
            s->port = -1;
            g_api->log("ds5: the controller's speaker did not open (user %d): mono %#x, stereo %#x", (int)user,
                       (unsigned)mono, (unsigned)r);
            return r;
        }
    }
    int level = sceAudioOutSetMixLevelPadSpk(s->port, MIX_LEVEL_0DB);
    g_api->log("ds5: the controller's speaker is open (user %d, port %d, %s; level 0 dB: %#x)", (int)user,
               (int)s->port, s->stereo ? "stereo" : "mono", (unsigned)level);
    return 0;
}

static void speaker_close(Speaker *s) {
    if (s->port < 0) return;
    sceAudioOutOutput(s->port, NULL);   // the grain still queued plays out
    sceAudioOutClose(s->port);
    s->port = -1;
    g_api->log("ds5: the controller's speaker is closed");
}

static void *speaker_thread(void *arg) {
    (void)arg;
    static SpkFifo fifo[ROUTE_COUNT];
    static float in[1024], mix[SPK_GRAIN];
    static int16_t out[SPK_GRAIN * 2];
    Speaker spk = {-1, 0};
    int mode[ROUTE_COUNT] = {MKW_AUDIO_ROUTE_OFF, MKW_AUDIO_ROUTE_OFF, MKW_AUDIO_ROUTE_OFF};
    uint64_t retry_at = 0;
    int rate_logged = 0, fail_logged = 0;
    while (!atomic_load(&g_stop)) {
        int ds5 = ds5_detected(), on = ds5 && ds5_setting(DS5_SET_ENABLED), want[ROUTE_COUNT], any = 0;
        int rate = g_audio->rate();
        if (rate && rate != RATE) {   // no resampler here: Mario Kart World renders at 48 kHz
            if (!rate_logged) rate_logged = 1, g_api->log("ds5: the game's sound runs at %d Hz, not 48000: no speaker", rate);
            on = 0;
        }
        const int all = ds5_setting(DS5_SET_SPEAKER_ALL);
        for (int r = 0; r < ROUTE_COUNT; r++)
            any |= want[r] = g_route[r] && spk_route_on(on, all, kSetting[r] >= 0 && ds5_setting(kSetting[r]));
        if (!ds5 && spk.port >= 0) speaker_close(&spk);   // the controller went: the next one may be another user's
        if (any && spk.port < 0 && now_ms() >= retry_at && speaker_open(&spk) < 0) retry_at = now_ms() + 5000;
        int active = 0;
        for (int r = 0; r < ROUTE_COUNT; r++) {
            int m = want[r] && spk.port >= 0 ? MKW_AUDIO_ROUTE_MOVE : MKW_AUDIO_ROUTE_OFF;
            if (m != mode[r]) {
                g_audio->route_set(g_route[r], m);
                mode[r] = m;
                spk_fifo_clear(&fifo[r]);
            }
            active |= m != MKW_AUDIO_ROUTE_OFF;
        }
        if (!active) {
            usleep(20000);
            continue;
        }
        memset(mix, 0, sizeof mix);
        for (int r = 0; r < ROUTE_COUNT; r++) {
            if (mode[r] == MKW_AUDIO_ROUTE_OFF) continue;
            for (int n; (n = g_audio->route_read(g_route[r], in, 1024)) > 0;) spk_fifo_push(&fifo[r], in, n);
            spk_fifo_take(&fifo[r], mix, SPK_GRAIN);
        }
        if (mode[ROUTE_ALL] != MKW_AUDIO_ROUTE_OFF) spk_soften(mix, SPK_GRAIN, SPK_ALL_GAIN);   // the whole game: headroom
        if (spk.stereo) {
            int16_t mono[SPK_GRAIN];
            spk_to_s16(mix, mono, SPK_GRAIN, 1.0f);
            for (int k = 0; k < SPK_GRAIN; k++) out[2 * k] = out[2 * k + 1] = mono[k];
        } else {
            spk_to_s16(mix, out, SPK_GRAIN, 1.0f);
        }
        int r = sceAudioOutOutput(spk.port, out);   // blocks for one grain
        if (r < 0) {
            if (!fail_logged) fail_logged = 1, g_api->log("ds5: the controller's speaker refused a grain: %#x", (unsigned)r);
            speaker_close(&spk);
            retry_at = now_ms() + 5000;
        }
    }
    for (int r = 0; r < ROUTE_COUNT; r++)
        if (mode[r] != MKW_AUDIO_ROUTE_OFF) g_audio->route_set(g_route[r], MKW_AUDIO_ROUTE_OFF);
    speaker_close(&spk);
    return NULL;
}

int ds5_speaker_start(const MkwPluginApi *api) {
    g_api = api;
    g_audio = mkw_audio_get(api);
    if (!g_audio || g_audio->size < offsetof(MkwAudioApi, rate) + sizeof g_audio->rate) {
        api->log("ds5: this runtime has no \"audio\" extension: the sounds stay on the TV");
        return 0;
    }
    g_route[ROUTE_ITEMBOX] = g_audio->route_add(kItemBox, (int)(sizeof kItemBox / sizeof *kItemBox));
    g_route[ROUTE_ITEMS] = g_audio->route_add(kItems, (int)(sizeof kItems / sizeof *kItems));
    g_route[ROUTE_ALL] = g_audio->route_add(kAll, (int)(sizeof kAll / sizeof *kAll));   // last: see kAll
    if (!g_route[ROUTE_ITEMBOX] && !g_route[ROUTE_ITEMS] && !g_route[ROUTE_ALL]) return 0;
    g_started = pthread_create(&g_thread, NULL, speaker_thread, NULL) == 0;
    api->log("ds5: speaker routes %d (item boxes), %d (items) and %d (all sounds); thread %s", g_route[ROUTE_ITEMBOX],
             g_route[ROUTE_ITEMS], g_route[ROUTE_ALL], g_started ? "running" : "NOT started");
    return g_started;
}

void ds5_speaker_stop(void) {
    if (!g_started) return;
    atomic_store(&g_stop, 1);
    pthread_join(g_thread, NULL);
    g_started = 0;
}
