"""The hooks a test run never called (runtime/cpu/dispatch.c rt_host_uncalled, mkw-recomp 31189077), cut from the source
with model host functions: the patch page's host functions the game never looked up are listed by their offset in the
page, the ones it called are not, and one outside the range is never counted. Upstream #1418: a fix sat in a hook on a
function those menus never call, and two runs went by before it was seen.

Usage: uv run pytest tests/runtime/test_dispatch_uncalled.py
"""

from __future__ import annotations

from pathlib import Path

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/cpu/dispatch.c"

HARNESS = r"""
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { uint64_t pc; } Cpu;
typedef void (*GuestFn)(Cpu *);
#define HOST_CAP 8192
static struct { uint64_t addr; GuestFn fn; } g_host[HOST_CAP];
static uint8_t g_seen[HOST_CAP];
static uint64_t g_nhost;
static bool g_ready;
static void rt_fatal(const char *f, ...) { puts(f), exit(1); }
static void host_fn(Cpu *c) { (void)c; }
static uintptr_t plat_exe_base(void) { return (uintptr_t)host_fn; }
#include "dispatch.inc"

int main(int argc, char **argv) {   // three hooks on a page and one past it; the ones at the arguments are called
    char out[256];
    for (uint64_t a = 0x9c20; a <= 0x9c40; a += 16) rt_register_host(a, host_fn);
    rt_register_host(0xa000, host_fn);
    g_ready = true;
    for (int i = 1; i < argc; i++) host_lookup(strtoull(argv[i], NULL, 0));
    int n = rt_host_uncalled(0x9000, 0xa000, out, sizeof out);
    printf("%d%s\n", n, out);
    return 0;
}
"""


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    heads = ("static uint64_t host_hash(", "static GuestFn host_lookup(", "int rt_host_uncalled(", "void rt_register_host(")
    cut = "\n".join(srccut.function(SOURCE, h) for h in heads)
    return srccut.build(tmp_path_factory.mktemp("dispatch"), HARNESS, {"dispatch.inc": cut})


def test_the_hooks_never_called(exe: Path) -> None:
    assert srccut.run(exe, "0x9c30").stdout.strip() == "2 +0xc20 exe+0 +0xc40 exe+0"
    assert srccut.run(exe, "0xa000").stdout.startswith("3 +0xc20")  # past the page: not one of them
    assert srccut.run(exe, "0x9c20", "0x9c30", "0x9c40").stdout.strip() == "0"
    assert srccut.run(exe, "0x9c30", "0x9c30").stdout.strip() == "2 +0xc20 exe+0 +0xc40 exe+0"
