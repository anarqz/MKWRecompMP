"""Whether somebody is driving, from the game's sequence nodes (runtime/core/boot/race_scene.c, whole, with the node table's
macro of version.c and vtables of a few words). From mkw-recomp 6acaaa6d's test, without upstream's free-roam and
race counters (the port has neither), with the time trial (ab16be09):

- free roam from the title menu starts only IntoRace2, and is driving: until 29/12/2026 nothing that asks for a race
  knew it (upstream #1399)
- free roam by ReadyFreeRun and ChatUIReady still is
- a Grand Prix starts IntoRace2 too, after its menus: it is a race only from its countdown, and the standings after its
  finish keep the course on screen
- back in the title menu nobody drives, and free roam can start again
- time trial: from its menu until the title menu, VS or the return to the title, races in between included

Usage: uv run pytest tests/runtime/test_race_scene.py
"""

from __future__ import annotations

import re
from pathlib import Path

import pytest

import srccut

BOOT = Path(__file__).resolve().parents[2] / "runtime/core/boot"

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint64_t x[31]; } Cpu;
#include "events.inc"
typedef struct { const char *display; RtRaceEvent race_events[RT_RACE_EVENTS]; } RtVersion;
#include "table.inc"
enum { PAGE = 0x7000 };
#define S(k) (0x100 * (k) + 0x100)
static const RtVersion version = {"1.9.0", RACE_EVENTS(S(0), S(1), S(2), S(3), S(4), S(5), S(6), S(7), S(8), S(9), S(10),
                                                       S(11), S(12), S(13), S(14))};
static uint64_t mem[0x1400 / 8], called;
static void (*hosts_at[RT_RACE_EVENTS])(Cpu *);

static const RtVersion *rt_version(void) { return &version; }
static uint64_t rt_main_addr(uint64_t off) { return (uint64_t)(uintptr_t)mem + off; }
#define rt_log(...) ((void)0)
#define rt_call(c, fn, ...) ((void)(c), called = (fn))
static void rt_register_host(uint64_t a, void (*fn)(Cpu *)) { hosts_at[(a - PAGE - RT_RACE_HOST) / 0x10] = fn; }

#include "race_scene.inc"

// each argument is a node that starts; after each: d driving, c the course is on screen, t time trial, - none of them.
// With -k first: k when the between-races cleanup came due (taken at once, as one frame would), else .
int main(int argc, char **argv) {
    for (int k = 0; k < RT_RACE_EVENTS && version.race_events[k].name; k++) mem[(S(k) + 80) / 8] = 0x5000u + (unsigned)k;
    race_scene_host(PAGE), race_scene_init(PAGE);
    int clean = argc > 1 && !strcmp(argv[1], "-k");
    for (int i = 1 + clean; i < argc; i++) {
        int k = 0;
        while (k < RT_RACE_EVENTS && version.race_events[k].name && strcmp(version.race_events[k].name, argv[i])) k++;
        if (k == RT_RACE_EVENTS || !version.race_events[k].name) return 3;
        Cpu c = {{0}};
        hosts_at[(mem[(S(k) + 80) / 8] - PAGE - RT_RACE_HOST) / 0x10](&c);
        if (called != 0x5000u + (unsigned)k) return 4;   // the class's own method runs in any case
        if (clean) {
            printf("%s ", race_scene_clean_take() ? "k" : ".");
            continue;
        }
        int any = race_scene_on() || race_scene_course() || race_scene_time_trial();
        printf("%s%s%s%s ", race_scene_on() ? "d" : "", race_scene_course() ? "c" : "", race_scene_time_trial() ? "t" : "",
               any ? "" : "-");
    }
    printf("\n");
    return 0;
}
"""


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    version = (BOOT / "version.h").read_text(encoding="utf-8")
    events = [*re.findall(r"^enum \{ RT_RACE_.*$", version, re.M), *re.findall(r"^#define RT_RACE_\w+ \w+", version, re.M),
              *re.findall(r"^typedef .*\} RtRaceEvent;$", version, re.M)]  # fmt: skip
    table = re.search(r"^#define RACE_EVENTS\((?:.*\\\n)+.*$", (BOOT / "version.c").read_text(encoding="utf-8"), re.M)
    assert table
    lines = (BOOT / "race_scene.c").read_text(encoding="utf-8").splitlines()
    scene = "\n".join(line for line in lines if not line.startswith("#include"))
    cut = {"events.inc": "\n".join(events) + "\n", "table.inc": table[0] + "\n", "race_scene.inc": scene}
    return srccut.build(tmp_path_factory.mktemp("race_scene"), HARNESS, cut)


def after(exe: Path, *nodes: str) -> list[str]:
    """What the runtime thinks after each node starts."""
    r = srccut.run(exe, *nodes)
    assert r.returncode == 0, r.stderr
    return r.stdout.split()


def test_free_roam_from_the_title_menu_is_driving(exe: Path) -> None:
    assert after(exe, "TitleMenuMain", "IntoRace2") == ["-", "dc"]


def test_free_roam_ends_in_the_title_menu_and_starts_again(exe: Path) -> None:
    nodes = ["TitleMenuMain", "IntoRace2", "ReturnToTitleMenu", "TitleMenuMain", "IntoRace2"]
    assert after(exe, *nodes) == ["-", "dc", "-", "-", "dc"]


def test_free_roam_by_its_own_node(exe: Path) -> None:
    assert after(exe, "PartsSelectEx", "ReadyFreeRun", "IntoRace2", "ChatUIReady") == ["-", "-", "-", "dc"]


def test_a_grand_prix_is_a_race_from_its_countdown(exe: Path) -> None:
    nodes = ["TitleMenuMain", "PartsSelectEx", "GrandprixListup", "IntoRace2", "WaitIntroMovie", "IsSequenceFlag",
             "ChatUIReady", "ReadyRace"]  # fmt: skip
    assert after(exe, *nodes) == ["-", "-", "-", "-", "-", "dc", "c", "-"]


def test_the_between_races_cleanup_comes_due_at_a_finish_and_a_load(exe: Path) -> None:
    # a Grand Prix: due as its intro arms (the previous course goes), not at the countdown, at its finish (out of the
    # race), and at the next race's ReadyRace; taken once each
    nodes = ["TitleMenuMain", "PartsSelectEx", "GrandprixListup", "IntoRace2", "WaitIntroMovie", "IsSequenceFlag",
             "ChatUIReady", "ReadyRace"]  # fmt: skip
    assert after(exe, "-k", *nodes) == [".", ".", ".", ".", "k", ".", "k", "k"]
    # free roam's own load and its end
    nodes = ["PartsSelectEx", "ReadyFreeRun", "IntoRace2", "ChatUIReady", "ReturnToTitleMenu"]
    assert after(exe, "-k", *nodes) == [".", "k", ".", ".", "k"]
    # free roam from the title menu: no load node of its own, due when it ends
    assert after(exe, "-k", "TitleMenuMain", "IntoRace2", "ReturnToTitleMenu") == [".", ".", "k"]
    # menus alone never ask for it
    assert after(exe, "-k", "TitleMenuMain", "MenuTimeAttackMain", "TitleMenuMain") == [".", ".", "."]


def test_the_time_trial_from_its_menu_to_the_title(exe: Path) -> None:
    nodes = ["TitleMenuMain", "MenuTimeAttackMain", "ReadyRace", "IsSequenceFlag", "RaceFinishFaderOpenCheck",
             "PartsSelectEx", "ReturnToTitleMenu"]  # fmt: skip
    assert after(exe, *nodes) == ["-", "t", "t", "dct", "t", "t", "-"]
