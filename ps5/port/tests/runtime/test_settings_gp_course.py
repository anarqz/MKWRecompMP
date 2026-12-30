"""The Hacks tab's first course of each cup (runtime/ui/menu/settings_tabs.cpp row_gp_course), cut from the source: 30
courses and the cup's own, each file under its English name without the game's texts, which the start screen has not
open yet.

(MKWMP, mkw-recomp 20eca344's test) on its own: the port has no test of the whole tab.

Usage: uv run pytest tests/runtime/test_settings_gp_course.py
"""

from __future__ import annotations

from pathlib import Path

import srccut

SOURCE = srccut.ROOT / "runtime/ui/menu/settings_tabs.cpp"

COURSES = r"""
#include <cstdio>
#include <cstring>
enum UiTextId { UI_MENU_GP_COURSE, UI_MENU_GP_COURSE_DESC, UI_MENU_GP_COURSE_OWN };
static const char *menu_text(UiTextId) { return "own"; }
static void opt_choice_list(const char *key, UiTextId, const char *const *vals, const char *const *names, int n, UiTextId) {
    printf("%s\n", key);
    for (int i = 0; i < n; i++) printf("%s|%s\n", vals[i], names[i]);
}
#include "pieces.inc"
int main() { row_gp_course(); }
"""


def test_the_first_courses_have_names_without_the_game(tmp_path: Path) -> None:
    # the start screen has no RomFS open: the row showed the files' names ("Rainbow", "Coaster")
    row = srccut.function(SOURCE, "static void row_gp_course(")
    exe = srccut.build(tmp_path, COURSES, {"pieces.inc": row}, flags=("-x", "c++", "-std=c++17", "-w"))
    key, *out = srccut.run(exe).stdout.splitlines()
    assert key == "MKWMP_GP_COURSE"
    courses = dict(line.split("|") for line in out)
    assert len(out) == len(courses) == len(set(courses.values())) == 31 and out[0] == "|own"
    assert courses["Race_Rainbow_A_00"] == "Rainbow Road" and courses["Race_Coaster_A_00"] == "Whistlestop Summit"
    assert courses["Race_Central_A_00"] == "Peach Stadium" and courses["Race_Cave_A_00"] == "Dandelion Depths"
