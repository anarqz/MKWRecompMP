"""(MKWMP, mkw-recomp e51b0c90) The layouts' names for the hidden HUD (runtime/core/boot/hud_layouts.c, upstream's
patches.c ui_layout_name and hud_layout_sig), built whole over a model pane tree:

- the signature is the root size's hash plus each distinct (depth, name) hash of depths 1 to 3, names cut at 24 bytes, as
  upstream's recomp/hud_layouts.py computes it: a clone of a pane, or a pane below depth 3, changes nothing.
- a tree of none of the table's layouts has no name.

Usage: uv run pytest tests/runtime/test_hud_layouts.py
"""

from __future__ import annotations

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/core/boot/hud_layouts.c"

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hud.inc"

// A pane: its list node at +0x08, the head of its children's list at +0x20, its size at +0x50, its name at +0xb0
typedef struct { uint8_t b[0xd0]; } Pane;
static Pane panes[16];
static int npanes;
static uint64_t at(Pane *p, int off) { return (uint64_t)(uintptr_t)p + (uint64_t)off; }
static Pane *pane(const char *name) {
    Pane *p = &panes[npanes++];
    snprintf((char *)p->b + 0xb0, 0x20, "%s", name);
    *(uint64_t *)(uintptr_t)at(p, 0x20) = at(p, 0x20);   // no children: the head points at itself
    return p;
}
static void child(Pane *parent, Pane *c) {   // appended: the last node points back at the head
    uint64_t node = at(parent, 0x20);
    while (*(uint64_t *)(uintptr_t)node != at(parent, 0x20)) node = *(uint64_t *)(uintptr_t)node;
    *(uint64_t *)(uintptr_t)node = at(c, 8);
    *(uint64_t *)(uintptr_t)at(c, 8) = at(parent, 0x20);
}

int main(int argc, char **argv) {
    Pane *root = pane("RootPane");
    float *size = (float *)(uintptr_t)at(root, 0x50);
    size[0] = 1920, size[1] = 1080;
    Pane *a = pane("N_A"), *a1 = pane("N_A1"), *a11 = pane("N_A11"), *deep = pane("N_TooDeep");
    child(root, a), child(a, a1), child(a1, a11), child(a11, deep);
    child(root, pane("P_B"));
    child(root, pane("L_ItemWarning_00_and_a_very_long_tail"));
    if (argc > 1) child(root, pane("N_A"));   // a clone the game makes at run time
    printf("%016llx %s\n", (unsigned long long)hud_layout_sig(at(root, 0)), ui_layout_name(at(root, 0)) ? "named" : "-");
    return 0;
}
"""

M = 2**64 - 1


def fnv(depth: int, name: str) -> int:   # upstream's recomp/hud_layouts.py fnv
    h = 1469598103934665603
    for b in bytes([depth]) + name.encode()[:24]:
        h = ((h ^ b) * 1099511628211) & M
    return h


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory):
    body = SOURCE.read_text(encoding="utf-8").split('#include "host.h"', 1)[1]
    return srccut.build(tmp_path_factory.mktemp("hud"), HARNESS, {"hud.inc": body}, flags=("-std=gnu11", "-Wall", "-Werror"))


@pytest.mark.parametrize("clone", [False, True])
def test_the_signature(exe, clone: bool) -> None:
    pairs = {(1, "N_A"), (2, "N_A1"), (3, "N_A11"), (1, "P_B"), (1, "L_ItemWarning_00_and_a_very_long_tail")}
    want = (fnv(0, "1920x1080") + sum(fnv(d, n) for d, n in pairs)) & M
    got = srccut.run(exe, *(["clone"] if clone else [])).stdout.split()
    assert got == [f"{want:016x}", "-"]
