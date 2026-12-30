"""(MKWMP) The plugins' sound routes (runtime/audio/audio_route.c, the "audio" extension of plugin/mkw_audio.h), cut out
of the source with stubbed locks and log:

- a route's patterns: a whole name, a prefix ending in '*', and '!' patterns that leave names out wherever they stand
  in the list; the first route that takes a name has it; case counts;
- route_add refuses empty, too long or too many patterns, and anything once the game started looking names up;
- a route starts OFF: the renderer's blocks are not kept and a read gives nothing; COPY or MOVE keeps them, read back
  in order; a reader too far behind keeps only the newest; OFF drops what was kept; the rate is the last block's;
- the table is what extension("audio", 1) gives, and a newer version is refused.

Usage: uv run pytest tests/runtime/test_audio_route.py
"""

from __future__ import annotations

from pathlib import Path

import srccut

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "runtime/audio/audio_route.c"
HEADER = ROOT / "runtime/audio/audio_route.h"
API = ROOT / "runtime/plugin/mkw_audio.h"

HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include "audio_route.h"
#include "mkw_audio.h"

typedef struct { void *p; } PlatMutex;
#define PLAT_MUTEX_INIT {0}
static void plat_mutex_lock(PlatMutex *m) { (void)m; }
static void plat_mutex_unlock(PlatMutex *m) { (void)m; }
static int logs;
static void rt_log(const char *fmt, ...) { (void)fmt; logs++; }

#include "route.inc"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define NAME(s) s, strlen(s)

int main(void) {
    const MkwAudioApi *a = audio_route_api(1);
    CHECK(a && a->size == sizeof(MkwAudioApi) && a->version == 1 && audio_route_api(2) == NULL);
    CHECK(a->rate() == 0);

    static const char *const box[] = {"SE_Obj_ItemBox_Break_Human00", "SE_Obj_ItemBox_Break_Other00", "SE_UI_Roulette_*",
                                      "!SE_UI_Roulette_Vote*"};
    static const char *const items[] = {"!SE_Item_Star_BGM_*", "SE_Item_*", "SE_Hit_Item_*"};
    static const char *const empty[] = {""}, *const bang[] = {"!"};
    static char longp[80];
    memset(longp, 'x', sizeof longp - 1);
    const char *const toolong[] = {longp};
    CHECK(a->route_add(empty, 1) == 0 && a->route_add(bang, 1) == 0 && a->route_add(toolong, 1) == 0);
    CHECK(a->route_add(box, 0) == 0 && a->route_add(NULL, 1) == 0 && a->route_add(box, 33) == 0);
    CHECK(a->route_add(box, 4) == 1 && a->route_add(items, 3) == 2);

    CHECK(audio_route_of_name(NAME("SE_Obj_ItemBox_Break_Human00")) == 1);
    CHECK(audio_route_of_name(NAME("SE_Obj_ItemBox_Break_Human0")) == 0);    // a whole name is not a prefix
    CHECK(audio_route_of_name(NAME("SE_Obj_ItemBox_Break_Human001")) == 0);
    CHECK(audio_route_of_name(NAME("SE_UI_Roulette_SFC_Decide")) == 1);
    CHECK(audio_route_of_name(NAME("SE_UI_Roulette_Vote01")) == 0);          // left out by '!' after it
    CHECK(audio_route_of_name(NAME("SE_Item_Banana_Throw_00")) == 2);
    CHECK(audio_route_of_name(NAME("SE_Item_Star_BGM_Stereo_00")) == 0);     // left out by '!' before it
    CHECK(audio_route_of_name(NAME("SE_Hit_Item_Killer_00")) == 2);
    CHECK(audio_route_of_name(NAME("se_item_banana")) == 0 && audio_route_of_name(NAME("BGM_Stage")) == 0);
    CHECK(audio_route_of_name("SE_Item_", 7) == 0);                          // n bytes, not the terminator
    // the names are being looked up: no route can come now
    CHECK(a->route_add(items, 3) == 0);

    // OFF: nothing kept
    float block[240], out[8192];
    for (int k = 0; k < 240; k++) block[k] = (float)k / 240;
    CHECK(audio_route_mode(2) == MKW_AUDIO_ROUTE_OFF && audio_route_mode(0) == 0 && audio_route_mode(3) == 0);
    audio_route_push(2, block, 240, 48000);
    CHECK(a->route_read(2, out, 8192) == 0 && a->rate() == 0);
    CHECK(a->route_set(9, MKW_AUDIO_ROUTE_COPY) == 0 && a->route_set(2, 3) == 0 && a->route_set(0, 1) == 0);
    // MOVE: blocks kept in order, read in pieces
    CHECK(a->route_set(2, MKW_AUDIO_ROUTE_MOVE) == 1 && audio_route_mode(2) == MKW_AUDIO_ROUTE_MOVE);
    audio_route_push(2, block, 240, 48000);
    audio_route_push(2, block, 240, 48000);
    CHECK(a->rate() == 48000);
    CHECK(a->route_read(2, out, 100) == 100 && out[0] == 0 && out[99] == block[99]);
    CHECK(a->route_read(2, out, 8192) == 380 && out[0] == block[100] && out[140] == block[0] && out[379] == block[239]);
    CHECK(a->route_read(2, out, 8192) == 0 && a->route_read(1, out, 8192) == 0);
    // a reader that fell behind keeps the newest 1024 frames
    for (int i = 0; i < 40; i++) audio_route_push(2, block, 240, 48000);   // 9600 frames, more than 4096
    CHECK(a->route_read(2, out, 8192) == 1024 && out[1023] == block[239]);
    // a ring left unread past its size drops the new blocks, keeps what it had
    for (int i = 0; i < 80; i++) audio_route_push(2, block, 240, 48000);   // 19200 > 16384
    CHECK(a->route_read(2, out, 8192) == 1024);
    // OFF drops what was kept
    audio_route_push(2, block, 240, 48000);
    CHECK(a->route_set(2, MKW_AUDIO_ROUTE_OFF) == 1 && a->route_read(2, out, 8192) == 0);
    CHECK(a->route_set(2, MKW_AUDIO_ROUTE_COPY) == 1 && a->route_read(2, out, 8192) == 0);
    printf("%d failures\n", fails);
    return fails != 0;
}
"""


def test_audio_route(tmp_path: Path) -> None:
    text = SOURCE.read_text(encoding="utf-8")
    body = text[text.index("enum { PATTERNS") :]
    cuts = {"audio_route.h": HEADER.read_text(encoding="utf-8"), "mkw_audio.h": API.read_text(encoding="utf-8"),
            "route.inc": body}
    exe = srccut.build(tmp_path, HARNESS, cuts)
    r = srccut.run(exe)
    assert r.returncode == 0, r.stdout + r.stderr
