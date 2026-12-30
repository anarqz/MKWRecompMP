// SPDX-License-Identifier: GPL-3.0-or-later
// The speaker's sound in between the game's renderer and the controller (speaker_ps5.c), pure so tests/ check it:
//   - the renderer hands each route a block every 5 ms (240 frames at 48 kHz) and the speaker's port takes 256 frames
//     each 5.3 ms, two clocks that do not tick together. Each route's frames wait in a FIFO that starts playing once
//     SPK_PRIME frames are in (about 10 ms of slack) and starts over when it runs dry, so a late block costs a short
//     silence instead of a click in every grain;
//   - the routes are summed and turned into the port's 16-bit samples, clipped.
#pragma once
#include <stdint.h>
#include <string.h>

enum { SPK_GRAIN = 256, SPK_FIFO = 2048, SPK_PRIME = 512 };   // FIFO: at most about 43 ms behind the picture

typedef struct {
    float buf[SPK_FIFO];
    int n;        // frames waiting, oldest at buf[0]
    int primed;   // playing: it reached SPK_PRIME and has not run dry since
} SpkFifo;

// Appends n frames; past SPK_FIFO the oldest go, so it never lags the picture by more than that.
static inline void spk_fifo_push(SpkFifo *f, const float *x, int n) {
    if (n <= 0) return;
    if (n >= SPK_FIFO) x += n - SPK_FIFO, n = SPK_FIFO, f->n = 0;
    if (f->n + n > SPK_FIFO) {
        int drop = f->n + n - SPK_FIFO;
        memmove(f->buf, f->buf + drop, (size_t)(f->n - drop) * sizeof *f->buf);
        f->n -= drop;
    }
    memcpy(f->buf + f->n, x, (size_t)n * sizeof *x);
    f->n += n;
}

// Adds up to n of its oldest frames into out (out keeps what is already there); returns how many it added. Nothing
// until it is primed; when it has fewer than n it gives what it has and waits to prime again.
static inline int spk_fifo_take(SpkFifo *f, float *out, int n) {
    if (!f->primed && f->n >= SPK_PRIME) f->primed = 1;
    if (!f->primed) return 0;
    int k = f->n < n ? f->n : n;
    for (int i = 0; i < k; i++) out[i] += f->buf[i];
    memmove(f->buf, f->buf + k, (size_t)(f->n - k) * sizeof *f->buf);
    f->n -= k;
    if (f->n == 0 && k < n) f->primed = 0;
    return k;
}

static inline void spk_fifo_clear(SpkFifo *f) { f->n = 0, f->primed = 0; }

// Whether a route plays on the speaker: on is the mod and the speaker allowed (a DualSense, the main switch, 48 kHz),
// all the "every sound" row, own the route's own row (0 for the route of every other sound, which only "all" turns
// on). With "all" on, the item boxes' and the items' routes play whatever their rows say, so every sound is moved.
static inline int spk_route_on(int on, int all, int own) { return on && (all || own); }

// gain * x as the port's 16-bit samples, clipped at full scale.
static inline void spk_to_s16(const float *x, int16_t *out, int n, float gain) {
    for (int i = 0; i < n; i++) {
        float v = x[i] * gain * 32767.0f;
        out[i] = (int16_t)(v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : v != v ? 0 : (int)v);
    }
}
