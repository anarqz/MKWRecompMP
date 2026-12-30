"""(MKWMP) The Hacks tab's rows that the hacks' lock greys out (ui/menu/settings_tabs.cpp locked_next): while MKWMP's
built-in plugin holds the lock online, every live hack's row, the PS5's and the PC's, takes no value. Read from the
source: each row of those keys has locked_next() as the statement before it (comments, preprocessor lines and the row's
own tables between them).

Usage: uv run pytest tests/runtime/test_settings_hacks_lock.py
"""

from __future__ import annotations

import re

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/ui/menu/settings_tabs.cpp"
LOCKED = ["TURBO", "TURBO_SPEED", "SEED", "FREEZE_KEYS", "HACK_PAD", "FINISH_KEY", "LAPS", "ITEMS", "HUD_KEY",
          "SHOW_CREDITS"]  # (ps5) the credits set is off under the lock (core/hacks/lock.c hacks_lock_poll)


def rows(fn: str = "static void tab_hacks(") -> list[str]:
    return srccut.function(SOURCE, fn).splitlines()


def skippable(line: str) -> bool:
    s = line.strip()
    return (not s or s.startswith(("//", "#", "{", "}", "static const", "const char *names", "UI_MENU_"))
            or s.endswith(("UI_MENU_ITEMS_RANDOM};",)))


@pytest.mark.parametrize(("key", "fn"), [(k, "static void tab_hacks(") for k in LOCKED]
                         + [("DETAIL_DISTANCE", "static void tab_graphics(")])  # (ps5) the console's distance applies
def test_the_row_is_greyed_out_while_locked(key: str, fn: str) -> None:
    lines = rows(fn)
    found = [i for i, s in enumerate(lines) if re.search(rf'(opt_\w+|row_set_or_not)\("MKWMP_{key}"', s)]
    assert found, key
    for i in found:
        j = i - 1
        while skippable(lines[j]):
            if lines[j].strip().startswith("#else"):   # the other platform's branch: from its #if on
                while not lines[j].strip().startswith("#if"):
                    j -= 1
            j -= 1
        assert lines[j].strip() == "locked_next();", (key, lines[i])
