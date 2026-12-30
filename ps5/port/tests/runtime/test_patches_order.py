"""The patch sets of the last release keep their place in the three tables: a new set goes after them.

- a set's position is the number the generated C reads (`rt_patch_on[<n>]`), and an update compiles again only the
  chunks whose C changed: a set added in the middle renumbers the later ones, and their chunks compile for nothing
  (26 of 358 for 1.0.0's uiproj, mkw-recomp 26/12/2026);
- no more sets than the runtime has switches for (RT_MAX_PATCH_SETS, core/boot/gamelib.h).

(MKWMP, mkw-recomp 4f3f135f's test) against this repository's last v* tag, whose tables are under ps5/port/recomp;
skipped without one (a shallow clone), when that tag has no PS5 port, or outside this repository (a build's copy).

Usage: uv run pytest tests/runtime/test_patches_order.py
"""

from __future__ import annotations

import re
import subprocess

import pytest

import srccut

ROOT = srccut.ROOT


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=False).stdout


def sets(text: str) -> list[str]:
    return re.findall(r"^set (\w+) ", text, re.MULTILINE)


@pytest.mark.parametrize("table", ["patches-mkw.txt", "patches-mkw-180.txt", "patches-mkw-190.txt"])
def test_new_sets_go_after_the_released_ones(table: str) -> None:
    now = sets((ROOT / "recomp" / table).read_text(encoding="utf-8"))
    most = int(re.search(r"#define RT_MAX_PATCH_SETS (\d+)", (ROOT / "runtime/core/boot/gamelib.h").read_text())[1])
    assert len(now) <= most
    top = git("rev-parse", "--show-prefix").strip()   # ps5/port/ in this repository; another (a build copy): skip
    tag = git("describe", "--tags", "--abbrev=0", "--match", "v*").strip() if top == "ps5/port/" else ""
    released = sets(git("show", f"{tag}:{top}recomp/{table}")) if tag else []
    if not released:
        pytest.skip("no release tag with this table here")
    assert now[: len(released)] == released, f"recomp/{table}: move the new set to the end ({tag} had {released})"
