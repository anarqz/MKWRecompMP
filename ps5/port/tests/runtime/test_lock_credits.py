"""(ps5, stricter than upstream) The end credits after any cup (MKWMP_SHOW_CREDITS, set credits) are off while the hacks'
lock is held and back as they were once it is released (runtime/core/hacks/lock.c hacks_lock_poll, whole file, with a
game of a few patch sets):

- on: off at the first present under the lock, on again at the first one after it
- off: stays off, and is not turned on by the release
- a game code without the set: nothing switched
- the PC build has no hacks_lock_poll (upstream's behaviour)

Usage: uv run pytest tests/runtime/test_lock_credits.py
"""

from __future__ import annotations

from pathlib import Path

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/core/hacks/lock.c"

HARNESS = r"""
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MKW_HACK_SEED = 1, MKW_HACK_CODE_MODS = 2 };
typedef struct { const char *name, *env; int on; } RtPatchSet;
typedef struct { const RtPatchSet *patch_sets; int npatch_sets; uint8_t *patch_on; } RtGame;
static RtPatchSet sets[] = {{"lan", "", 0}, {"seed", "", 0}, {"credits", "", 0}, {"racehacks", "", 1}};
static uint8_t on[4];
static RtGame game = {sets, 4, on};
static int switches;
static const RtGame *rt_game(void) { return &game; }
static void rt_patch_switch(int set, int v) { if (set >= 0 && set < game.npatch_sets) on[set] = (uint8_t)(v != 0), switches++; }
static const char *cfg_value(const char *n) { (void)n; return ""; }
static int seed_used(void) { return 0; }
static int rt_game_code_mods(void) { return 0; }
static void rt_log(const char *f, ...) { (void)f; }

#include "lock.inc"

// argv[1]: the credits set's state at start (0/1, or "none" for a game code without it); then "L" lock, "U" unlock,
// "p" a present: each present prints the set's state
int main(int argc, char **argv) {
    if (!strcmp(argv[1], "none")) sets[2].name = "other";
    else on[2] = (uint8_t)atoi(argv[1]);
    for (int i = 2; i < argc; i++) {
        if (*argv[i] == 'L') hacks_lock(1);
        else if (*argv[i] == 'U') hacks_lock(0);
        else hacks_lock_poll(), printf("%d", on[2]);
    }
    printf(" %d\n", switches);
}
"""


def cut() -> dict[str, str]:
    lines = SOURCE.read_text(encoding="utf-8").splitlines()
    return {"lock.inc": "\n".join(line for line in lines if not line.startswith("#include"))}


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    return srccut.build(tmp_path_factory.mktemp("lock_credits"), HARNESS, cut(), flags=("-std=gnu11", "-D__PROSPERO__"))


@pytest.mark.parametrize(
    ("start", "steps", "out"),
    [
        ("1", "p L p p L p U p p", "100011 2"),  # off while locked (a plugin locks every second), back after
        ("0", "p L p U p", "000 2"),  # off stays off: the release gives back what was there
        ("1", "L U p", "1 0"),  # locked and released between two presents: nothing to do
        ("1", "L p U p L p U p", "0101 4"),  # every online session
        ("none", "L p U p", "00 0"),  # a game code without the set
    ],
)
def test_the_credits_are_off_while_locked(exe: Path, start: str, steps: str, out: str) -> None:
    r = srccut.run(exe, start, *steps.split())
    assert r.returncode == 0, r.stderr
    assert r.stdout.strip() == out


def test_the_pc_build_has_none(tmp_path: Path) -> None:
    with pytest.raises(AssertionError, match="hacks_lock_poll"):
        srccut.build(tmp_path, HARNESS, cut(), flags=("-std=gnu11", "-Werror=implicit-function-declaration"))
