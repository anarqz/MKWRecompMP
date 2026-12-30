"""An override's original (runtime/cpu/hostfn.c hostfn_override_original, what call_original runs), cut from the source: it
is the runtime's own replacement under a plugin's override of a name the runtime replaces too (#1246: the game's
nn::socket under MKWMP's override aborted), and the game's definition otherwise.

Usage: uv run pytest tests/runtime/test_hostfn.py
"""

from __future__ import annotations

from pathlib import Path

import pytest

import srccut

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "runtime/cpu/hostfn.c"

ORIGINAL = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct Cpu Cpu;
typedef void (*GuestFn)(Cpu *);
typedef struct { const char *name; GuestFn fn; } RtHostEntry;
static void own_socket(Cpu *c) { (void)c; }   // the runtime's replacement (a linked HOST_OVERRIDE)
static void mod_socket(Cpu *c) { (void)c; }   // a plugin's override over it
static const RtHostEntry table[] = {{"_ZN2nn6socket6SocketEiii", own_socket}};
static const RtHostEntry *ovr_start = table, *ovr_stop = table + 1;
static uint64_t hostfn_register(const char *name, GuestFn fn) { (void)name; return fn == own_socket ? 0x100 : 0x200; }

#include "original.inc"

int main(int argc, char **argv) {   // NAME own|mod: what that override's original runs, with the game's definition 0x7000
    GuestFn f = argv[2][0] == 'o' ? own_socket : mod_socket;
    printf("%#llx\n", (unsigned long long)hostfn_override_original(argv[1], f, 0x7000));
    (void)argc;
    return 0;
}
"""


@pytest.mark.parametrize(
    ("name", "fn", "says"),
    [
        ("_ZN2nn6socket6SocketEiii", "mod", "0x100"),  # #1246: under a mod's override, the runtime's replacement
        ("_ZN2nn6socket6SocketEiii", "own", "0x7000"),  # the runtime's own override keeps the game's definition
        ("_ZN2nn2os5SleepEv", "mod", "0x7000"),  # a mod's override of a name the runtime leaves to the game
    ],
)
def test_the_original_of_an_override(tmp_path: Path, name: str, fn: str, says: str) -> None:
    cut = srccut.function(SOURCE, "static GuestFn table_find(") + srccut.function(
        SOURCE, "uint64_t hostfn_override_original("
    )
    r = srccut.run(srccut.build(tmp_path, ORIGINAL, {"original.inc": cut}), name, fn)
    assert r.returncode == 0 and r.stdout.strip() == says, r.stdout + r.stderr
