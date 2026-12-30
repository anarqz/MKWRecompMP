// (MKWMP) The "audio" extension's routes (plugin/mkw_audio.h): a plugin names sounds, the mixer (audio_mixer.c) sums
// the voices that play them into a block per route and pushes it here, and the plugin reads it from a thread of its
// own (DS5Experience plays the items' sounds on the DualSense's speaker this way).
//
// Patterns are set before the game loads any sound (route_add from mkw_plugin_init) and never change after the first
// lookup, so the file threads read them without a lock once nroutes is published. Each route's ring has one writer at a
// time (the render threads push under push_lock: a game may have more than one renderer) and one reader, the plugin.
#include "audio_route.h"

#include <stdatomic.h>
#include <string.h>

#include "host.h"
#include "mkw_audio.h"
#include "platform/platform.h"

enum { PATTERNS = 32, PATTERN_BYTES = 64, RING = 16384, KEEP_MAX = 4096, KEEP_AFTER = 1024 };
_Static_assert((RING & (RING - 1)) == 0, "the ring's size is a power of two");

typedef struct {
    int npat;
    char pat[PATTERNS][PATTERN_BYTES];
    _Atomic int mode;
    _Atomic uint64_t wr, rd, dropped;
    float ring[RING];   // about 340 ms at 48 kHz
} Route;

static Route routes[MKW_AUDIO_ROUTES];
static _Atomic int nroutes, closed, rate_hz;
static PlatMutex push_lock = PLAT_MUTEX_INIT;

static int pattern_matches(const char *pat, const char *name, size_t n) {
    size_t l = strlen(pat);
    if (l && pat[l - 1] == '*') return n >= l - 1 && !memcmp(pat, name, l - 1);
    return n == l && !memcmp(pat, name, n);
}

int audio_route_of_name(const char *name, size_t n) {
    if (!atomic_load_explicit(&closed, memory_order_relaxed)) atomic_store(&closed, 1);
    int count = atomic_load_explicit(&nroutes, memory_order_acquire);
    for (int r = 0; r < count; r++) {
        const Route *q = &routes[r];
        int in = 0, out = 0;
        for (int i = 0; i < q->npat && !out; i++) {
            if (q->pat[i][0] == '!') out = pattern_matches(q->pat[i] + 1, name, n);
            else in |= pattern_matches(q->pat[i], name, n);
        }
        if (in && !out) return r + 1;
    }
    return 0;
}

int audio_route_mode(int route) {
    int count = atomic_load_explicit(&nroutes, memory_order_acquire);
    return route >= 1 && route <= count ? atomic_load_explicit(&routes[route - 1].mode, memory_order_relaxed)
                                        : MKW_AUDIO_ROUTE_OFF;
}

void audio_route_push(int route, const float *mono, int frames, int rate) {
    if (audio_route_mode(route) == MKW_AUDIO_ROUTE_OFF || frames <= 0 || frames > RING) return;
    atomic_store_explicit(&rate_hz, rate, memory_order_relaxed);
    Route *q = &routes[route - 1];
    plat_mutex_lock(&push_lock);
    uint64_t wr = atomic_load_explicit(&q->wr, memory_order_relaxed), rd = atomic_load_explicit(&q->rd, memory_order_acquire);
    if (wr - rd + (uint64_t)frames > RING) {   // the reader stopped reading: this block goes, what it has stays
        atomic_fetch_add_explicit(&q->dropped, 1, memory_order_relaxed);
    } else {
        for (int k = 0; k < frames; k++) q->ring[(wr + (uint64_t)k) & (RING - 1)] = mono[k];
        atomic_store_explicit(&q->wr, wr + (uint64_t)frames, memory_order_release);
    }
    plat_mutex_unlock(&push_lock);
}

// ---- the table
static int api_route_add(const char *const *patterns, int n) {
    int count = atomic_load(&nroutes);
    if (atomic_load(&closed)) {
        rt_log("audio: a plugin's route came after the game started loading its sounds: refused");
        return 0;
    }
    if (count >= MKW_AUDIO_ROUTES || !patterns || n < 1 || n > PATTERNS) {
        rt_log("audio: a plugin's route refused (%d routes already, %d patterns)", count, n);
        return 0;
    }
    Route *q = &routes[count];
    for (int i = 0; i < n; i++) {
        size_t l = patterns[i] ? strlen(patterns[i]) : 0;
        if (!l || l >= PATTERN_BYTES || (patterns[i][0] == '!' && l == 1)) {
            rt_log("audio: a plugin's route refused: pattern %d is empty or longer than %d bytes", i, PATTERN_BYTES - 1);
            return 0;
        }
    }
    for (int i = 0; i < n; i++) memcpy(q->pat[i], patterns[i], strlen(patterns[i]) + 1);
    q->npat = n;
    atomic_store(&nroutes, count + 1);   // release: the patterns are written before a file thread sees the route
    rt_log("audio: route %d: %d pattern(s), the first \"%s\"", count + 1, n, q->pat[0]);
    return count + 1;
}

static int api_route_set(int route, int mode) {
    if (route < 1 || route > atomic_load(&nroutes) || mode < MKW_AUDIO_ROUTE_OFF || mode > MKW_AUDIO_ROUTE_MOVE) return 0;
    int was = atomic_exchange(&routes[route - 1].mode, mode);
    if (was != mode) rt_log("audio: route %d %s", route, mode == MKW_AUDIO_ROUTE_MOVE ? "moved to its plugin"
                                                      : mode == MKW_AUDIO_ROUTE_COPY ? "copied to its plugin" : "off");
    return 1;
}

static int api_route_read(int route, float *out, int max) {
    if (route < 1 || route > atomic_load(&nroutes) || !out || max <= 0) return 0;
    Route *q = &routes[route - 1];
    uint64_t wr = atomic_load_explicit(&q->wr, memory_order_acquire), rd = atomic_load_explicit(&q->rd, memory_order_relaxed);
    if (atomic_load_explicit(&q->mode, memory_order_relaxed) == MKW_AUDIO_ROUTE_OFF) {
        atomic_store_explicit(&q->rd, wr, memory_order_release);   // OFF drops what it kept
        return 0;
    }
    if (wr - rd > KEEP_MAX) rd = wr - KEEP_AFTER;   // fallen behind: keep the newest, close to the picture
    uint64_t n = wr - rd < (uint64_t)max ? wr - rd : (uint64_t)max;
    for (uint64_t k = 0; k < n; k++) out[k] = q->ring[(rd + k) & (RING - 1)];
    atomic_store_explicit(&q->rd, rd + n, memory_order_release);
    return (int)n;
}

static int api_rate(void) { return atomic_load_explicit(&rate_hz, memory_order_relaxed); }

static const MkwAudioApi table = {
    .size = sizeof(MkwAudioApi),
    .version = MKW_AUDIO_VERSION,
    .route_add = api_route_add,
    .route_set = api_route_set,
    .route_read = api_route_read,
    .rate = api_rate,
};

const void *audio_route_api(uint32_t version) { return version <= MKW_AUDIO_VERSION ? &table : NULL; }
