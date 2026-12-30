// SPDX-License-Identifier: GPL-3.0-or-later
// speaker_mix.h: the speaker's FIFO waits for SPK_PRIME frames, then gives them in order a grain at a time, gives what
// it has and primes again when it runs dry, drops the oldest past SPK_FIFO; two routes add up; the 16-bit samples
// are clipped. cc -std=c11 -I src tests/test_speaker_mix.c && ./a.out
#include <stdio.h>

#include "speaker_mix.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static SpkFifo a, b;

int main(void) {
    float block[240], out[SPK_GRAIN];
    for (int k = 0; k < 240; k++) block[k] = (float)(k + 1);

    // one block is not enough to start: nothing taken, nothing lost
    spk_fifo_push(&a, block, 240);
    memset(out, 0, sizeof out);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == 0 && out[0] == 0 && a.n == 240);
    // three blocks (720 >= 512): it plays, in order
    spk_fifo_push(&a, block, 240), spk_fifo_push(&a, block, 240);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == SPK_GRAIN && a.primed && a.n == 720 - SPK_GRAIN);
    CHECK(out[0] == 1 && out[239] == 240 && out[240] == 1 && out[255] == 16);
    memset(out, 0, sizeof out);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == SPK_GRAIN && out[0] == 17 && a.n == 208);
    // runs dry: what it has, then it waits to prime again
    memset(out, 0, sizeof out);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == 208 && out[207] == 240 && out[208] == 0 && !a.primed && a.n == 0);
    spk_fifo_push(&a, block, 240);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == 0);

    // too much: the oldest go, the newest stay
    spk_fifo_clear(&a);
    for (int i = 0; i < 20; i++) spk_fifo_push(&a, block, 240);   // 4800 > SPK_FIFO
    CHECK(a.n == SPK_FIFO && a.buf[SPK_FIFO - 1] == 240);
    float big[SPK_FIFO + 100];
    for (int k = 0; k < SPK_FIFO + 100; k++) big[k] = (float)k;
    spk_fifo_push(&a, big, SPK_FIFO + 100);
    CHECK(a.n == SPK_FIFO && a.buf[0] == 100 && a.buf[SPK_FIFO - 1] == SPK_FIFO + 99);

    // two routes add up; one not primed adds nothing
    spk_fifo_clear(&a), spk_fifo_clear(&b);
    float half[600], quarter[100];
    for (int k = 0; k < 600; k++) half[k] = 0.5f;
    for (int k = 0; k < 100; k++) quarter[k] = 0.25f;
    spk_fifo_push(&a, half, 600), spk_fifo_push(&b, quarter, 100);
    memset(out, 0, sizeof out);
    CHECK(spk_fifo_take(&a, out, SPK_GRAIN) == SPK_GRAIN && spk_fifo_take(&b, out, SPK_GRAIN) == 0 && out[10] == 0.5f);
    spk_fifo_push(&b, half, 600);
    memset(out, 0, sizeof out);
    spk_fifo_take(&a, out, SPK_GRAIN), spk_fifo_take(&b, out, SPK_GRAIN);
    CHECK(out[0] == 0.75f && out[100] == 1.0f);

    // samples: full scale clipped, NaN silent
    float x[5] = {0.5f, 2.0f, -3.0f, __builtin_nanf(""), -1.0f};
    int16_t s[5];
    spk_to_s16(x, s, 5, 1.0f);
    CHECK(s[0] == 16383 && s[1] == 32767 && s[2] == -32768 && s[3] == 0 && s[4] == -32767);
    spk_to_s16(x, s, 1, 0.5f);
    CHECK(s[0] == 8191);

    // routes: a route's own row, or "all sounds"; the route of every other sound only with "all"; nothing when off
    CHECK(spk_route_on(1, 0, 1) && !spk_route_on(1, 0, 0));
    CHECK(spk_route_on(1, 1, 0) && spk_route_on(1, 1, 1));
    CHECK(!spk_route_on(0, 1, 1) && !spk_route_on(0, 0, 1));

    // all sounds: the limiter leaves the knee and below alone, bends what is past it, never reaches full scale, keeps
    // the sign, is continuous at the knee and silent on NaN
    CHECK(spk_soft(0.5f) == 0.5f && spk_soft(-0.75f) == -0.75f);
    CHECK(spk_soft(1.0f) > 0.75f && spk_soft(1.0f) < 1.0f && spk_soft(100.0f) < 1.0f && spk_soft(-100.0f) > -1.0f);
    CHECK(spk_soft(0.7501f) - 0.75f < 0.001f && spk_soft(2.0f) > spk_soft(1.0f));
    CHECK(spk_soft(__builtin_nanf("")) == 0.0f); CHECK(spk_soft(__builtin_inff()) == 1.0f && spk_soft(-__builtin_inff()) == -1.0f);
    float hot[2] = {4.0f, -0.2f};
    spk_soften(hot, 2, SPK_ALL_GAIN);
    CHECK(hot[0] < 1.0f && hot[0] > 0.75f && hot[1] == -0.1f);
    printf("speaker_mix: %s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
