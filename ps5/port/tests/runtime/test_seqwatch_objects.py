"""MKWMP_FN_WATCH names every object (runtime/core/diag/seqwatch.c fn_new_object, mkw-recomp d2faf245), cut from the
source: past the function's line limit, each object's first call still gets its line, and one after a second without
calls; the table holds FN_OBJS objects, and the rest go unnamed rather than overwrite them. Upstream: 4 to 19 of a race's
24 karts were listed, others in each run, so two frame rates were compared on different racers.

Usage: uv run pytest tests/runtime/test_seqwatch_objects.py
"""

from __future__ import annotations

from pathlib import Path

import srccut

SOURCE = srccut.ROOT / "runtime/core/diag/seqwatch.c"

OBJECTS = r"""
#include <stdint.h>
#include <stdio.h>
#define FN_MAX 8
#include "objects.inc"
int main(void) {
    int n = 0;
    for (uint64_t frame = 1; frame <= 50; frame++)
        for (uint64_t obj = 1; obj <= 24; obj++) n += fn_new_object(0, obj << 4, frame);
    printf("%d ", n);
    printf("%d ", fn_new_object(0, 16, 100) + fn_new_object(0, 16, 170) + fn_new_object(1, 16, 170));
    for (uint64_t obj = 100; obj < 300; obj++) n += fn_new_object(0, obj << 4, 171);
    printf("%d\n", n);
    return 0;
}
"""


def test_every_object_of_a_watched_function_is_named(tmp_path: Path) -> None:
    cut = srccut.between(SOURCE, "#define FN_OBJS", "static int nfnw;")
    r = srccut.run(srccut.build(tmp_path, OBJECTS, {"objects.inc": cut}))
    assert r.stdout == "24 2 64\n", r.stdout + r.stderr  # the table's 64, and no line for the rest
