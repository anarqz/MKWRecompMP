"""The credits set (MKWMP_SHOW_CREDITS) in the tables of 1.8.0 and 1.9.0: off by default, and its one site turns the
compare of the cup played with the Special Cup into one of the cup with itself.

(MKWMP, mkw-recomp 0b5ee7e1's test) the port's tables hold the original word as a sha256: prefix: it is upstream's
`cmp w8, w9`.

Usage: uv run pytest tests/runtime/test_patches_credits.py
"""

from __future__ import annotations

import hashlib
import re
import struct

import pytest

import srccut

RECOMP = srccut.ROOT / "recomp"
CMP_W8_W9 = 0x6B09011F


def word_hash(word: int) -> str:
    return "sha256:" + hashlib.sha256(struct.pack("<I", word)).hexdigest()[:16]   # recomp/patches.py word_hash


@pytest.mark.parametrize("version", ["180", "190"])
def test_any_cup_is_the_special_one(version: str) -> None:
    text = (RECOMP / f"patches-mkw-{version}.txt").read_text(encoding="utf-8")
    assert re.search(r"^set credits MKWMP_SHOW_CREDITS 0$", text, re.M)
    rows = re.findall(r"^site credits main (\w+) (\S+) (\w+)\s", text, re.M)
    assert len(rows) == 1
    _, original, patched = rows[0]
    assert original == word_hash(CMP_W8_W9)
    original, patched = CMP_W8_W9, int(patched, 16)
    assert original >> 21 == patched >> 21 == 0x6B000000 >> 21   # cmp wN, wM (subs wzr)
    register = lambda w: (w >> 5 & 31, w >> 16 & 31)  # noqa: E731
    assert original & 31 == patched & 31 == 31
    assert len(set(register(original))) == 2 and set(register(patched)) == {register(original)[0]}
