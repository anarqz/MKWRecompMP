"""recomp/marks.py, the page marks of the lifted stores (plan), over lifted C and over random rows of stores:

- every page a store writes has its mark after that store and before the row's end, whatever the offsets, the
  writebacks and the changes of the base register between them; only stores to the stack go without one.
- a row marks once, its lowest and its highest byte, after its last store; it ends at a label, a control transfer, a
  barrier, an atomic or a store-release, and before it spans more than a page.
- X29 counts as the stack only in a function that keeps it as its frame pointer.

(MKWMP, mkw-recomp 37b3dfda's test) Upstream's cases as they are, and the port's own at the end: the port's lifter
(recomp/lifter.py) on real words, planned, built against runtime/cpu/cpu.h with the PS5's soft write watch on, and run
on host memory: every store lands, the pages of the heap row are marked and the stack's are not. Also a mark inside an
atomic (the port's WW_MARK) ends a row.

Usage: uv run pytest tests/translator/test_marks.py
"""

from __future__ import annotations

import importlib.util
import random
import re
import sys
from pathlib import Path
from types import ModuleType

import pytest

import srccut

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "recomp/marks.py"
ACCESS = re.compile(r"(U?)ST(\d+)\((ea[^,]*), |RT_MARK\((ea[^)]*)\)")


@pytest.fixture(scope="module")
def marks() -> ModuleType:
    spec = importlib.util.spec_from_file_location("marks_under_test", SOURCE)
    assert spec and spec.loader
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def store(reg: str, off: int, bits: int = 64, tail: str = "") -> str:
    return f"{{ uint64_t ea = {reg} {'-' if off < 0 else '+'} {abs(off)}; ST{bits}(ea, c->x[9]);{tail} }}"


X1, X2, SP = "c->x[1]", "c->x[2]", "c->sp"


def test_a_row_marks_its_first_and_last_byte_after_its_last_store(marks: ModuleType) -> None:
    codes = [store(X1, 16), "c->x[3] = (uint64_t)(c->x[4] + 1ull);", store(X1, 0, 32)]
    out = marks.plan(codes, set())
    assert out[0] == "{ uint64_t ea = c->x[1] + 16; UST64(ea, c->x[9]); }"
    assert out[2] == "{ uint64_t ea = c->x[1] + 0; UST32(ea, c->x[9]); RT_MARK(ea); RT_MARK(ea + 23); }"


def test_the_marks_come_before_the_writeback(marks: ModuleType) -> None:
    code = "{ uint64_t ea = c->x[1]; ST64(ea, c->x[2]); ST64(ea + 8, (uint64_t)(c->x[3])); c->x[1] = ea + 32; }"
    out = marks.plan([code], set())[0]
    assert out.endswith("UST64(ea + 8, (uint64_t)(c->x[3])); RT_MARK(ea); RT_MARK(ea + 15); c->x[1] = ea + 32; }")


def test_the_stack_marks_nothing(marks: ModuleType) -> None:
    assert "RT_MARK" not in marks.plan([store(SP, 8)], set())[0]
    fp = "c->x[29] = (uint64_t)(c->sp + 0x10ull);"
    restore = "{ uint64_t ea = c->sp; uint64_t a = LD64(ea), b = LD64(ea + 8); c->x[29] = a; c->x[30] = b; }"
    x29 = store("c->x[29]", -8)
    assert "RT_MARK" not in marks.plan([fp, x29, restore], set())[1]
    assert "RT_MARK" in marks.plan([x29], set())[0]
    assert "RT_MARK" in marks.plan([fp, x29, "c->x[29] = (uint64_t)(0ull | c->x[4]);"], set())[1]


@pytest.mark.parametrize(
    "between",
    [
        None,
        "__atomic_thread_fence(__ATOMIC_SEQ_CST);",
        "stl32(c->x[5], (uint32_t)1);",
        "{ uint64_t e = ldx64(c, c->x[4]); c->x[3] = e; }",
        "rt_svc(c, 0x1u, 0x7000000000ull);",
        "c->x[1] = (uint64_t)(c->x[7]);",
    ],
)
def test_what_ends_a_row(marks: ModuleType, between: str | None) -> None:
    out = marks.plan([store(X1, 0), between, store(X1, 8)], set())
    assert "RT_MARK" in out[0] and "RT_MARK" in out[2]


def test_a_label_or_a_page_ends_a_row(marks: ModuleType) -> None:
    assert "RT_MARK" in marks.plan([store(X1, 0), store(X1, 8)], {1})[0]
    assert "RT_MARK" in marks.plan([store(X1, 0), store(X1, 4096)], set())[0]
    assert "RT_MARK" not in marks.plan([store(X1, 0), store(X1, 4088)], set())[0]


def run(codes: list[str], regs: dict[str, int]) -> tuple[set[int], set[int]]:
    """The pages written and, of those, the ones without a mark after their last store."""
    written, open_ = set(), set()
    for code in codes:
        ea_text, body = re.fullmatch(r"\{ uint64_t ea = ([^;]*); (.*) \}", code).groups()
        env = {"R1": regs[X1], "R2": regs[X2]}
        names = lambda t: t.replace(X1, "R1").replace(X2, "R2").replace("c->x[9]", "0")  # noqa: E731
        env["ea"] = eval(names(ea_text), {}, env)
        for m in ACCESS.finditer(body):
            if m[4]:
                open_.discard(eval(m[4], {}, env) >> 12)
                continue
            a, n = eval(m[3], {}, env), int(m[2]) // 8
            pages = {a >> 12, (a + n - 1) >> 12}
            written |= pages
            open_ |= pages if m[1] else set()
        for reg, value in re.findall(r"(c->x\[\d\]) = ([^;]*);", body):
            regs[reg] = eval(names(value), {}, env)
    return written, open_


def test_every_written_page_is_marked(marks: ModuleType) -> None:
    rng, rows = random.Random(1), 0
    for _ in range(3000):
        codes = []
        for _ in range(rng.randrange(1, 9)):
            reg, off, kind = rng.choice([X1, X2]), rng.randrange(-2100, 2100), rng.randrange(4)
            step = rng.choice([-512, -16, 8, 32, 3000])
            if kind == 0:
                codes.append(store(reg, off, rng.choice([8, 16, 32, 64, 128])))
            elif kind == 1:  # pre-index
                codes.append(store(reg, off, 64, f" {reg} = ea;"))
            elif kind == 2:  # post-index, as ldst_reg writes it
                codes.append(f"{{ uint64_t ea = {reg}; ST64(ea, c->x[9]); {reg} = {reg} {'-' if step < 0 else '+'} {abs(step)}; }}")
            else:  # a pair, post-index, as ldst_pair writes it
                codes.append(f"{{ uint64_t ea = {reg}; ST64(ea, c->x[9]); ST64(ea + 8, c->x[9]); {reg} = ea + {abs(step)}; }}")
        merged = marks.plan(codes, set())
        new = [merged.get(i, c) for i, c in enumerate(codes)]
        start = {X1: 0x10000 + rng.randrange(4096), X2: 0x90000 + rng.randrange(4096)}
        written, unmarked = run(new, dict(start))
        assert written == run(codes, dict(start))[0]
        assert not unmarked, new
        rows += sum("UST" in c and "RT_MARK" not in c for c in new)
    assert rows > 1000  # rows of more than one store did occur


# ---- (MKWMP) the port's lifter and runtime/cpu/cpu.h

WORDS = [  # a function's frame, a row of stores through X1 over a page boundary, a store through its frame pointer
    0xA9BF7BFD,  # stp x29, x30, [sp, #-16]!
    0x910003FD,  # mov x29, sp
    0xF9000820,  # str x0, [x1, #16]
    0x910004A5,  # add x5, x5, #1
    0xF9000C22,  # str x2, [x1, #24]
    0xA8811023,  # stp x3, x4, [x1], #16
    0xF9000020,  # str x0, [x1]
    0xF9000BA6,  # str x6, [x29, #16]
    0xA8C17BFD,  # ldp x29, x30, [sp], #16
]

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
uint8_t *rt_ww_mark;
static void fn(Cpu *c) {
#include "body.inc"
}
static int marked(const uint8_t *p) { return rt_ww_mark[((uint64_t)(uintptr_t)p >> 12) & (WW_PAGES - 1)]; }
int main(void) {
    rt_ww_mark = calloc(WW_PAGES, 1);
    uint8_t *heap = aligned_alloc(4096, 4 * 4096), *stack = aligned_alloc(4096, 2 * 4096);
    if (!rt_ww_mark || !heap || !stack) return 2;
    memset(heap, 0, 4 * 4096), memset(stack, 0, 2 * 4096);
    Cpu c;
    memset(&c, 0, sizeof c);
    c.sp = (uint64_t)(uintptr_t)(stack + 4096 + 64);
    c.x[1] = (uint64_t)(uintptr_t)(heap + 2 * 4096 - 24);   // x1 + 16 ends page 1, x1 + 24 starts page 2
    c.x[0] = 0x1111, c.x[2] = 0x2222, c.x[3] = 0x3333, c.x[4] = 0x4444, c.x[6] = 0x6666, c.x[29] = 0x2929, c.x[30] = 0x3030;
    fn(&c);
    for (int p = 0; p < 4; p++) printf("h%d=%d ", p, marked(heap + p * 4096));
    for (int p = 0; p < 2; p++) printf("s%d=%d ", p, marked(stack + p * 4096));
    uint64_t v[5];
    memcpy(v, heap + 2 * 4096 - 24, sizeof v);   // x3 x4, x0 (written twice), x2, nothing
    printf("%llx %llx %llx %llx %llx ", (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2],
           (unsigned long long)v[3], (unsigned long long)v[4]);
    uint64_t f[3];
    memcpy(f, stack + 4096 + 48, sizeof f);   // x29 x30 x6
    printf("%llx %llx %llx sp=%d x29=%llx\n", (unsigned long long)f[0], (unsigned long long)f[1], (unsigned long long)f[2],
           c.sp == (uint64_t)(uintptr_t)(stack + 4096 + 64), (unsigned long long)c.x[29]);
    return 0;
}
"""


def recomp_on_path() -> None:
    # the lifter imports simd_c when it first lifts a SIMD word, and gen.py puts recomp/ on the path itself
    if str(ROOT / "recomp") not in sys.path:
        sys.path.insert(0, str(ROOT / "recomp"))


def port_lifted() -> list[str]:
    recomp_on_path()
    from lifter import Lifter  # the port's recomp/lifter.py

    lf = Lifter(0x7100000000, "c")   # the portable lifter, as gen.py's
    return [lf.lift(w, 0x7100001000 + 4 * i).code for i, w in enumerate(WORDS)]


def emitted(words: list[int], patched: dict | None = None) -> list[str]:
    """recomp/gen.py's Emitter on one function of these words at 0x7100001000, in a module of nothing else."""
    import numpy as np

    recomp_on_path()
    import gen
    from lifter import Lifter

    class Nso:
        syms: list = []
        relocs: list = []

    text = np.array(words, dtype="<u4")

    class Mod:   # the parts of recomp/module.py's Module the Emitter reads
        base, lo, nso, words = 0x7100000000, 0x7100001000, Nso(), text
        lifter = Lifter(base, "c")

        def lift(self, a: int):
            return self.lifter.lift(int(self.words[(a - self.lo) >> 2]), a)

    entry = Mod.lo
    lines, _ = gen.Emitter(Mod(), {entry}, patched=patched).function(entry, entry + 4 * len(words))
    return lines


def test_the_ports_lifted_stores_planned(marks: ModuleType) -> None:
    codes = port_lifted()
    out = marks.plan(codes, set())
    assert "RT_MARK" not in out[0] and "UST64" in out[0]  # the frame's pair, through SP
    assert "RT_MARK" not in out[7] and "UST64" in out[7]  # through X29, the frame pointer here
    assert out[6].endswith("UST64(ea, c->x[0]); RT_MARK(ea - 16); RT_MARK(ea + 15); }")  # the row's last store
    assert all("RT_MARK" not in out[i] and "UST64" in out[i] for i in (2, 4, 5))


def test_the_ports_lifted_stores_run_with_cpu_h(marks: ModuleType, tmp_path: Path) -> None:
    codes = port_lifted()
    out = marks.plan(codes, set())
    body = "\n".join("    " + out.get(i, c) for i, c in enumerate(codes))
    flags = ("-std=gnu11", "-O1", "-D__PROSPERO__", "-Wno-bitwise-instead-of-logical", "-I", str(ROOT / "runtime/cpu"))
    exe = srccut.build(tmp_path, HARNESS, {"body.inc": body}, flags=flags)
    r = srccut.run(exe)
    assert r.returncode == 0, r.stderr
    assert r.stdout.split() == ["h0=0", "h1=1", "h2=1", "h3=0", "s0=0", "s1=0",
                                "3333", "4444", "1111", "2222", "0", "2929", "3030", "6666", "sp=1", "x29=2929"]


def test_gen_emits_the_plan() -> None:
    text = "\n".join(emitted(WORDS + [0xD65F03C0]))   # ret
    assert "RT_MARK(ea - 16); RT_MARK(ea + 15);" in text
    assert text.count("RT_MARK") == 2 and "ST64(" not in text.replace("UST64(", "")


def test_gen_ends_a_row_at_a_label_and_a_patched_site() -> None:
    row = [0xF9000020, 0xF9000422]   # str x0, [x1]; str x2, [x1, #8]
    looped = row + [0xF1000421, 0x54FFFFC1, 0xD65F03C0]   # subs x1, x1, #1; b.ne the second store; ret
    assert "\n".join(emitted(looped)).count("RT_MARK") == 4   # the label before the second store splits the row
    patched = {0x7100001004: (0, [0xF9000422])}   # the second store a patched site (recomp/patches.py)
    text = "\n".join(emitted(row + [0xD65F03C0], patched))
    # the first store's row closes before the site, whose two alternatives keep their own marked stores
    assert text.count("RT_MARK") == 2 and text.count("ea = x1 + 0x8ull; ST64(ea, x2);") == 2


def test_a_mark_inside_an_atomic_ends_a_row(marks: ModuleType) -> None:
    zva = "{ uint64_t wa = c->x[0] & ~63ull; memset((void*)(uintptr_t)wa, 0, 64); WW_MARK(wa, 64); }"
    bare = "{ uint64_t wa = c->x[0]; WW_MARK(wa, 4); }"
    for between in (zva, bare):
        out = marks.plan([store(X1, 0), between, store(X1, 8)], set())
        assert "RT_MARK" in out[0] and "RT_MARK" in out[2]