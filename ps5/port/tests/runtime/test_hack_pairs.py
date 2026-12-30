"""(MKWMP, mkw-recomp ab8ba75f, e51b0c90) The hacks' pairs on the controller: input/input_map.c input_hack_gate and
input/input.c hack_listening / hack_gate, cut out over stub settings:

- with no hack listening the game gets every button; a pair whose hack listens is the hack's key and the game sees
  neither button, the modifier alone passes, a pair latched stays the hack's until both are up, R repeats under the
  modifier; lstick, off.
- the PS5 build (__PROSPERO__): Minus (its touch pad, the menu's) is never a modifier, L3 is; L3 + R3 is no pair (the
  performance overlay's chord).
- the hacks' lock (held by MKWMP's built-in plugin while online): nothing listens, every pair is the game's buttons, for
  each of the five keys; the menu open, the same; the finish pair only in a race.

Usage: uv run pytest tests/runtime/test_hack_pairs.py
"""

from __future__ import annotations

import pytest

import srccut

ROOT = srccut.ROOT

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { B_A = 0, B_B, B_X, B_Y, B_STICK_L, B_STICK_R, B_L, B_R, B_ZL, B_ZR, B_PLUS, B_MINUS };
enum { HACK_KEY_TURBO, HACK_KEY_FREEZE, HACK_KEY_STEP, HACK_KEY_FINISH, HACK_KEY_HUD, HACK_PAIRS };
static const char *pad_mod = "lstick", *turbo = "hold";
static int freeze = 1, finish = 1, hud = 1, locked, race = 1, menu;
static const char *cfg_value(const char *k) { return !strcmp(k, "MKWMP_HACK_PAD") ? pad_mod : turbo; }
static int cfg_bool(const char *k) {
    return !strcmp(k, "MKWMP_FREEZE_KEYS") ? freeze : !strcmp(k, "MKWMP_FINISH_KEY") ? finish : hud;
}
static int hacks_locked(void) { return locked; }
static int race_scene_on(void) { return race; }
static int menu_is_open(void) { return menu; }
static void plat_xchg32(volatile int32_t *p, int32_t v) { *p = v; }
static uint64_t plat_now_ns(void) { return 0; }

#include "gate.inc"
#include "listen.inc"

static uint64_t bits(const char *s) {   // "L3+ZR": the pad's buttons
    static const struct { const char *n; int b; } names[] = {{"A", B_A}, {"X", B_X}, {"L3", B_STICK_L}, {"R3", B_STICK_R},
        {"L", B_L}, {"R", B_R}, {"ZL", B_ZL}, {"ZR", B_ZR}, {"MINUS", B_MINUS}};
    uint64_t b = 0;
    char buf[64];
    snprintf(buf, sizeof buf, "%s", s);
    for (char *t = strtok(buf, "+"); t; t = strtok(NULL, "+"))
        for (size_t i = 0; i < sizeof names / sizeof *names; i++)
            if (!strcmp(t, names[i].n)) b |= 1ull << names[i].b;
    return b;
}

// Arguments: settings (mod=, turbo=, locked, menu, menu-free race=0, quiet: no hack on), then the pad's buttons poll by
// poll ("-" none): each prints "<keys>/<buttons the game gets>" in hex
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strncmp(a, "mod=", 4)) pad_mod = a + 4;
        else if (!strncmp(a, "turbo=", 6)) turbo = a + 6;
        else if (!strcmp(a, "locked")) locked = 1;
        else if (!strcmp(a, "menu")) menu = 1;
        else if (!strcmp(a, "norace")) race = 0;
        else if (!strcmp(a, "quiet")) turbo = "off", freeze = finish = hud = 0;
        else {
            uint64_t b = strcmp(a, "-") ? bits(a) : 0;
            hack_gate(&b);
            printf("%x/%llx ", (unsigned)hack_keys, (unsigned long long)b);
        }
    }
    printf("\n");
    return 0;
}
"""


def build(tmp, ps5: bool):
    cuts = {
        "gate.inc": srccut.function(ROOT / "runtime/input/input_map.c", "uint32_t input_hack_gate("),
        "listen.inc": srccut.between(ROOT / "runtime/input/input.c", "static int hack_latch[HACK_PAIRS];",
                                     "// A frozen game (core/hacks/freeze.c)"),
    }
    flags = ("-std=gnu11", "-Wall", "-Werror", *(["-D__PROSPERO__"] if ps5 else []))
    return srccut.build(tmp, HARNESS, cuts, flags=flags)


@pytest.fixture(scope="module")
def pc(tmp_path_factory: pytest.TempPathFactory):
    return build(tmp_path_factory.mktemp("pairs_pc"), False)


@pytest.fixture(scope="module")
def ps5(tmp_path_factory: pytest.TempPathFactory):
    return build(tmp_path_factory.mktemp("pairs_ps5"), True)


def polls(exe, *args: str) -> list[str]:
    r = srccut.run(exe, *args)
    assert r.returncode == 0, r.stderr
    return r.stdout.split()


L3, ZR, ZL, R, X, L, MINUS, A = 1 << 4, 1 << 9, 1 << 8, 1 << 7, 1 << 2, 1 << 6, 1 << 11, 1


def test_the_pairs(ps5) -> None:
    # L3 alone passes; L3 + ZR is turbo and the game sees neither, ZR held on is still turbo; R repeats under L3; X, L
    got = polls(ps5, "L3", "L3+ZR+A", "ZR", "-", "L3+R", "L3", "L3+R", "L3+X", "-", "L3+L")
    assert got == [f"0/{L3:x}", f"1/{A:x}", "1/0", "0/0", "4/0", "0/0", "4/0", "8/0", "0/0", "10/0"]


@pytest.mark.parametrize("pair", ["L3+ZR", "L3+ZL", "L3+R", "L3+X", "L3+L"])
def test_the_lock_gives_every_pair_to_the_game(ps5, pair: str) -> None:
    # online (the built-in plugin's lock): no key, the game gets both buttons
    want = {"L3+ZR": L3 | ZR, "L3+ZL": L3 | ZL, "L3+R": L3 | R, "L3+X": L3 | X, "L3+L": L3 | L}[pair]
    assert polls(ps5, "locked", pair) == [f"0/{want:x}"]


@pytest.mark.parametrize("how", ["quiet", "menu"])
def test_nothing_listens(ps5, how: str) -> None:
    assert polls(ps5, how, "L3+ZR", "L3+X") == [f"0/{L3 | ZR:x}", f"0/{L3 | X:x}"]


def test_the_finish_pair_only_in_a_race(ps5) -> None:
    assert polls(ps5, "norace", "L3+X", "-", "L3+L") == [f"0/{L3 | X:x}", "0/0", "10/0"]


def test_the_ps5_has_no_minus_modifier(ps5) -> None:
    # the touch pad opens the menu (input_menu_gate): Minus + ZR stays the game's even when asked for
    assert polls(ps5, "mod=minus", "MINUS+ZR", "L3+ZR") == [f"0/{MINUS | ZR:x}", f"0/{L3 | ZR:x}"]


def test_l3_r3_is_no_pair(ps5) -> None:
    assert polls(ps5, "L3+R3") == [f"0/{L3 | 1 << 5:x}"]


def test_the_pc_modifiers(pc) -> None:
    assert polls(pc, "mod=minus", "MINUS+ZR", "-", "L3+ZR") == ["1/0", "0/0", f"0/{L3 | ZR:x}"]
    assert polls(pc, "mod=off", "MINUS+ZR", "L3+ZR") == [f"0/{MINUS | ZR:x}", f"0/{L3 | ZR:x}"]
