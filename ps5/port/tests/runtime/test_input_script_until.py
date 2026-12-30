"""A press script's "until <node>" and "<every>" (runtime/input/input_script.c, MKWMP_INPUT_SCRIPT and MKWMP_QUICK_RACE),
cut from the real source (mkw-recomp 9abf9323's test, with 14fe63bb's pulse read back):

- the hold ends when that phase starts, one that has not begun never does (also one still waiting for its node's first
  start), a line waiting for a later start of its node is left for it, and other lines keep theirs
- "<hold> <every>" keeps the pulse on untimed lines only, and not one of PULSE_TICKS or less
- every line of the quick race's tables parses (ddec3500 gave them "until")

Usage: uv run pytest tests/runtime/test_input_script_until.py
"""

from __future__ import annotations

import re
from pathlib import Path

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/input/input_script.c"

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INPUT_MAX_PLAYERS 8
enum { B_A, B_B, B_X, B_Y, B_STICK_L, B_STICK_R, B_L, B_R, B_ZL, B_ZR, B_PLUS, B_MINUS, B_LEFT, B_UP, B_RIGHT, B_DOWN };
#define rt_log(...) (printf(__VA_ARGS__), putchar('\n'))
#define rt_fatal(...) abort()
typedef int PlatMutex;
#define PLAT_MUTEX_INIT 0
static void plat_mutex_lock(PlatMutex *m) { (void)m; }
static void plat_mutex_unlock(PlatMutex *m) { (void)m; }
static uint64_t tick;
static uint64_t frame_step_ticks(void) { return tick; }
#include "script.inc"
static void script_load(void) {}
#include "add.inc"

// arguments: script lines, and "=<tick>:<node>" for a phase that starts then (in order); without any, IntoRace2 at 99 and
// GrandprixEndMovie at 1099 after the lines
int main(int argc, char **argv) {
    script_state = 1;
    int phases = 0;
    for (int i = 1; i < argc; i++) {
        char line[128];
        ScriptEv e;
        if (argv[i][0] == '=') {
            char *colon = strchr(argv[i], ':');
            tick = strtoull(argv[i] + 1, NULL, 10), input_script_phase(colon + 1), phases++;
            continue;
        }
        snprintf(line, sizeof line, "%s", argv[i]);
        if (script_parse(line, i, &e) > 0) script_add(&e);
    }
    if (!phases) tick = 99, input_script_phase("IntoRace2"), tick = 1099, input_script_phase("GrandprixEndMovie");
    for (int i = 0; i < script_n; i++)
        printf("%d+%d/%d ", (int)script_ev[i].at, (int)script_ev[i].hold, (int)script_ev[i].every);
}
"""


def build(tmp_path: Path) -> Path:
    text = SOURCE.read_text(encoding="utf-8")
    cuts = {
        "script.inc": text[text.index("#define PULSE_TICKS") : text.index("static void script_add(")],
        "add.inc": srccut.function(SOURCE, "static void script_add("),
    }
    cuts["script.inc"] = "static void script_load(void);\n" + cuts["script.inc"]
    return srccut.build(tmp_path, HARNESS, cuts, flags=("-std=gnu11", "-w"))


def test_a_hold_ends_at_its_phase(tmp_path: Path) -> None:
    exe = build(tmp_path)
    lines = ["IntoRace2+800 A 4320000 90 until GrandprixEndMovie", "IntoRace2+120 A 6", "IntoRace2+800 A 4320000 90",
             "2000 B 6 until GrandprixEndMovie", "GrandprixEndMovie+10 A 6"]  # fmt: skip
    assert srccut.run(exe, *lines).stdout.split() == ["900+200/90", "220+6/0", "900+4320000/90", "2000+0/0", "1110+6/0"]
    assert "until needs a phase" in srccut.run(exe, "10 A 6 until ").stdout


def test_a_later_occurrence_is_not_cut_by_an_earlier_until(tmp_path: Path) -> None:
    # The second cup's press waits for GrandprixListup's second start: the first cup's IntoRace2 comes before it and
    # must not cancel it; the second cup's IntoRace2 ends its hold (Fable's review of batch 1, 30/12/2026)
    exe = build(tmp_path)
    phases = ["=99:GrandprixListup", "=499:IntoRace2", "=2999:GrandprixListup", "=3999:IntoRace2"]
    out = srccut.run(exe, "GrandprixListup*2+240 A 4320000 90 until IntoRace2", *phases).stdout.split()
    assert out == ["3240+760/90"]  # began at 3000 + 240, cut when IntoRace2 started again at 4000
    first = srccut.run(exe, "GrandprixListup+240 A 4320000 90 until IntoRace2", *phases).stdout.split()
    assert first == ["340+160/90"]  # the first cup's own line still ends at the first IntoRace2


@pytest.mark.parametrize("node", ["PartsSelectEx", "PartsSelectEx*1"])
def test_an_until_that_comes_first_cancels_a_first_start_line(tmp_path: Path, node: str) -> None:
    # MKWMP_QUICK_RACE's kind of line: VSStageSelect before PartsSelectEx must cancel it, not leave A pulsing for hours
    # (as upstream; Fable's review of d073a366, 30/12/2026). Only a later start ("*2" and up) is kept for after.
    exe = build(tmp_path)
    out = srccut.run(exe, f"{node}+180 A 4320000 90 until VSStageSelect", "=99:VSStageSelect", "=499:PartsSelectEx")
    assert out.stdout.split() == ["680+0/90"]

def test_the_pulse_only_on_untimed_lines(tmp_path: Path) -> None:
    exe = build(tmp_path)
    out = srccut.run(exe, "5000 A 600 90", "5000 A 600 6", "@5000 A 600 90").stdout.split()
    assert out == ["5000+600/90", "5000+600/0", "5000000+600000/0"]


def test_every_quick_race_line_parses(tmp_path: Path) -> None:
    exe = build(tmp_path)
    text = SOURCE.read_text(encoding="utf-8")
    lines = []
    for name in ("quick_tt", "quick_gp", "quick_free"):
        body = re.search(rf"static const char \*const {name}\[\] = \{{(.*?)\}};", text, re.S)
        assert body, name
        lines += re.findall(r'"([^"]+)"', body[1])
    r = srccut.run(exe, *lines)
    assert "script line" not in r.stdout, r.stdout
    assert len(r.stdout.split()) == len(lines)
