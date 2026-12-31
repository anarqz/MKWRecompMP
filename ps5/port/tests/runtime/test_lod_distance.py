"""MKWMP_DETAIL_DISTANCE multiplies the game's own distances (runtime/core/boot/lod_distance.c, whole, with a game made of a
few words of memory):

- half the setting is the factor, live, on what the game had there: never on what was already multiplied
- a value the game writes itself becomes the new base; a setting out of range is the console's distance
- the game's method runs after it, with its arguments
- "dynamic" gives each place that reads the distance its own factor (1.8.0, 1.9.0), and three or four players' race at
  the console's 30 fps is on time
- the slot is left alone when it holds another function and on a version without the addresses

(MKWMP, mkw-recomp b8fcff96 and 7db312b3's test) a split race's players come from the controller applet here
(ov_hid_players), where upstream counts the views of the replay's frame.

Usage: uv run pytest tests/runtime/test_lod_distance.py
"""

from __future__ import annotations

from pathlib import Path

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/core/boot/lod_distance.c"

HARNESS = r"""
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t x[31]; } Cpu;
typedef struct { int number; const char *display; uint64_t lod_prepare_slot, lod_prepare_fn; } RtVersion;
enum { METHOD = 0x40, PAGE = 0x7000 };
static uint8_t page[0x1000];   // the patch page's words, for the readers' addresses
static uint64_t mem[64];
static RtVersion version = {0, "test", 8, METHOD};   // no readers to patch, but in "dynamic"
static void (*host)(Cpu *);
static double setting;
static int dynamic, racing, late, views = 1;
static uint64_t now;
static float object[64], seen;
static const RtVersion *rt_version(void) { return &version; }
static uint64_t rt_main_addr(uint64_t off) { return off ? (uint64_t)(uintptr_t)mem + off : 0; }
static double cfg_double(const char *n) { return strcmp(n, "MKWMP_DETAIL_DISTANCE") ? -1 : setting; }
static const char *cfg_value(const char *n) { return !strcmp(n, "MKWMP_FPS") ? "auto" : dynamic ? "dynamic" : "2"; }
static int cfg_bool(const char *n) { return !strcmp(n, "MKWMP_LOD_READ"); }
#define RT_KNOB_ON(mode) (mode)
static int rt_knob(const char *n, const char *d) { (void)n; return atoi(d); }
static int race_scene_on(void) { return racing; }
static uint64_t plat_now_ns(void) { return now += views > 2 ? 33333333 : late ? 25000000 : 16666667; }
static int ov_hid_players(void) { return views; }   // the controller applet's last players
// (ps5) the hacks' lock, and the settings detail_reset_once reads and writes
static int locked, saved, from_env, save_fails;
static const char *marker, *detail;
static int hacks_locked(void) { return locked; }
static const char *cfg_get(const char *n) { return !strcmp(n, "MKWMP_LOD_RESET") ? marker : !strcmp(n, "MKWMP_DETAIL_DISTANCE") ? detail : NULL; }
static void cfg_set(const char *n, const char *v) {
    if (!strcmp(n, "MKWMP_DETAIL_DISTANCE")) detail = v;
    if (!strcmp(n, "MKWMP_LOD_RESET")) marker = v;
}
static int cfg_from_env(const char *n) { return from_env && !strcmp(n, "MKWMP_DETAIL_DISTANCE"); }
static int cfg_save(void) { return ++saved, !save_fails; }   // saved counts the attempts
static void rt_log(const char *f, ...) { (void)f; }
static void rt_register_host(uint64_t a, void (*fn)(Cpu *)) { host = a - PAGE < 0x1000 ? fn : NULL; }
static void rt_call(Cpu *c, uint64_t fn, int n, ...) {
    va_list a;
    va_start(a, n);
    int ok = fn == rt_main_addr(METHOD) && n == 8;
    for (int i = 0; i < n; i++) ok &= va_arg(a, uint64_t) == c->x[i];
    va_end(a);
    seen = ok ? object[0x80 / 4] : -1;   // what the game's method copies to the global
}

#include "lod_distance.inc"

// "SETTING" is a frame with it, "=V" the game writing its field
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "dynamic")) {   // each reader's factor, frames late and then on time
        version.number = atoi(argv[2]), dynamic = racing = late = 1, setting = 2;
        if (argc > 3) views = atoi(argv[3]);
        if (argc > 4) locked = !strcmp(argv[4], "locked");
        mem[1] = rt_main_addr(METHOD);
        lod_distance_host(PAGE), lod_distance_init((uint64_t)(uintptr_t)page);
        object[0x80 / 4] = 1;
        Cpu c = {{(uint64_t)(uintptr_t)object, 1, 2, 3, 4, 5, 6, 7}};
        for (int part = 0; part < 2; part++, late = 0) {
            for (int i = 0; i < 1000; i++) host(&c);
            const uint64_t *at = (const uint64_t *)(uintptr_t)(page + READER_PTR);
            printf("%g %g %g ", (double)*(float *)(uintptr_t)at[0], (double)*(float *)(uintptr_t)at[10],
                   (double)*(float *)(uintptr_t)at[11]);
        }
        return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "reset")) {   // (ps5) the one reset: the marker, the stored value ("-": none), [env]
        marker = strcmp(argv[2], "-") ? argv[2] : NULL, detail = strcmp(argv[3], "-") ? argv[3] : NULL;
        from_env = argc > 4;
        for (int run = 0; run < 2; run++) {   // a first start and the one after it
            lod_distance_init(PAGE);
            printf("%s %s %d ", detail ? detail : "-", marker ? marker : "-", saved);
            if (!run) detail = "3";   // the player chooses 1.5x after the reset
        }
        return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "unsaved")) {   // (ps5) mkwmp.ini not written: each start reads what it held before
        save_fails = 1;
        for (int run = 0; run < 2; run++) {
            marker = strcmp(argv[2], "-") ? argv[2] : NULL, detail = strcmp(argv[3], "-") ? argv[3] : NULL;
            lod_distance_init(PAGE);
            printf("%s %s %d ", detail ? detail : "-", marker ? marker : "-", saved);
        }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "other")) version.lod_prepare_fn = METHOD + 8;
    if (argc > 1 && !strcmp(argv[1], "unknown")) version.lod_prepare_slot = 0;
    mem[1] = rt_main_addr(METHOD);
    lod_distance_host(PAGE), lod_distance_init(PAGE);
    if (mem[1] == rt_main_addr(METHOD)) { puts("alone"); return 0; }
    if (mem[1] - PAGE >= 0x1000 || !host) return 4;
    object[0x80 / 4] = 1;
    for (int i = 1; i < argc; i++) {
        if (*argv[i] == '=') { object[0x80 / 4] = (float)atof(argv[i] + 1); continue; }
        if (*argv[i] == 'L' || *argv[i] == 'U') { locked = *argv[i] == 'L'; continue; }   // the hacks' lock on, off
        setting = atof(argv[i]);
        Cpu c = {{(uint64_t)(uintptr_t)object, 1, 2, 3, 4, 5, 6, 7}};
        host(&c);
        printf("%g ", (double)seen);
    }
    return 0;
}
"""


def build_it(tmp: Path, *flags: str) -> Path:
    lines = SOURCE.read_text(encoding="utf-8").splitlines()
    text = "\n".join(line for line in lines if not line.startswith("#include"))
    return srccut.build(tmp, HARNESS, {"lod_distance.inc": text}, flags=("-std=gnu11", *flags))


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    return build_it(tmp_path_factory.mktemp("lod_distance"))


@pytest.fixture(scope="module")
def ps5(tmp_path_factory: pytest.TempPathFactory) -> Path:
    return build_it(tmp_path_factory.mktemp("lod_distance_ps5"), "-D__PROSPERO__")


@pytest.mark.parametrize(
    ("frames", "factors"),
    [
        (["2", "2"], ["1", "1"]),
        (["8", "8", "8"], ["4", "4", "4"]),
        (["1", "1.5", "3", "4", "6", "2"], ["0.5", "0.75", "1.5", "2", "3", "1"]),
        (["4", "=3", "4", "4", "2"], ["2", "6", "6", "3"]),
        (["0", "-3", "nan", "1000"], ["1", "1", "1", "1"]),
    ],
)
def test_the_factor(exe: Path, frames: list[str], factors: list[str]) -> None:
    r = srccut.run(exe, *frames)
    assert r.returncode == 0, r.stderr
    assert r.stdout.split() == factors


@pytest.mark.parametrize("version", ["180", "190"])
def test_dynamic_shortens_two_kinds_of_reader_while_frames_are_late(exe: Path, version: str) -> None:
    # the others, how far a model is drawn (0.5 at least), where it changes to simpler ones; then back at the console's
    assert srccut.run(exe, "dynamic", version).stdout.split() == ["1", "0.5", "0.125", "1", "1", "0.125"]


def test_dynamic_takes_30_fps_as_on_time_with_four_players(exe: Path) -> None:
    assert srccut.run(exe, "dynamic", "190", "4").stdout.split() == ["1", "1", "0.125"] * 2


@pytest.mark.parametrize("why", ["other", "unknown"])
def test_the_slot_is_left_alone(exe: Path, why: str) -> None:
    assert srccut.run(exe, why).stdout.split() == ["alone"]


def test_the_lock_leaves_the_factor_alone_on_pc(exe: Path) -> None:
    assert srccut.run(exe, "3", "L", "3", "U", "3").stdout.split() == ["1.5", "1.5", "1.5"]


@pytest.mark.parametrize(
    ("frames", "factors"),
    [
        (["3", "L", "3", "4", "1", "U", "3"], ["1.5", "1", "1", "1", "1.5"]),  # back to the setting once unlocked
        (["1", "L", "1", "U", "1"], ["0.5", "1", "0.5"]),  # below the console's too
        (["L", "4", "=3", "4", "U", "4"], ["1", "3", "6"]),  # the game's own value still the base
    ],
)
def test_the_lock_gives_every_reader_the_consoles_distance_on_ps5(ps5: Path, frames: list[str], factors: list[str]) -> None:
    # (ps5, stricter than upstream) online a fixed value would scale all 20 readers: the console's while locked
    r = srccut.run(ps5, *frames)
    assert r.returncode == 0, r.stderr
    assert r.stdout.split() == factors


def test_dynamic_stays_under_the_lock_on_ps5(ps5: Path) -> None:
    # the others at the console's, only the two kinds that draw shortened, as unlocked
    assert srccut.run(ps5, "dynamic", "190", "1", "locked").stdout.split() == ["1", "0.5", "0.125", "1", "1", "0.125"]


@pytest.mark.parametrize(
    ("marker", "detail", "env", "out"),
    [
        ("-", "3", False, "2 1 1 3 1 1"),  # a stale high preset's 1.5x: the console's, then the player's own 3 stays
        ("-", "4", False, "2 1 1 3 1 1"),
        ("-", "1", False, "2 1 1 3 1 1"),
        ("-", "dynamic", False, "2 1 1 3 1 1"),
        ("-", "2", False, "2 1 1 3 1 1"),
        ("-", "-", False, "- 1 1 3 1 1"),  # nothing stored: only the marker
        ("0", "3", False, "2 1 1 3 1 1"),
        ("1", "3", False, "3 1 0 3 1 0"),  # done before: never again
        ("-", "4", True, "4 - 0 3 - 0"),  # the environment's value hides the ini's: no reset, no marker, until it goes
    ],
)
def test_the_one_reset_of_the_detail_distance_on_ps5(ps5: Path, marker: str, detail: str, env: bool, out: str) -> None:
    # on 1.9.0 the setting never applied before 2.1.11: nobody loses a choice they could see (coordinator, 30/12/2026)
    args = ["reset", marker, detail] + (["env"] if env else [])
    assert srccut.run(ps5, *args).stdout.split() == out.split()


@pytest.mark.parametrize(("marker", "detail", "out"), [("-", "3", "2 1 1 2 1 2"), ("-", "-", "- 1 1 - 1 2")])
def test_an_unsaved_reset_runs_again_at_the_next_start_on_ps5(ps5: Path, marker: str, detail: str, out: str) -> None:
    # cfg_save fails: this start still plays at the console's distance, and the next one, finding the old mkwmp.ini,
    # resets and tries to save again (its marker was never written)
    assert srccut.run(ps5, "unsaved", marker, detail).stdout.split() == out.split()


def test_no_reset_on_pc(exe: Path) -> None:
    assert srccut.run(exe, "reset", "-", "3").stdout.split() == ["3", "-", "0", "3", "-", "0"]
