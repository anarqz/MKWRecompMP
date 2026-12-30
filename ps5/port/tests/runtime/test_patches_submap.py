"""The submap set (MKWMP_HIDE_FREE_MAP, #1033) in the 1.8.0 and 1.9.0 patch tables: free roam's second view is asked for
as 0.

- each version's table has one site, over the load of the request's second-view field (`ldr w10, [x10, #8]`), and the
  replacement writes the register that load writes with 0;
- off by default (the Hacks tab's row).

(MKWMP, mkw-recomp 4f3f135f's test, without its check against a game's copy: gen.py checks the word on each build) the
port's tables hold the original word as a sha256: prefix, and leave 1.0.0 out.

Usage: uv run pytest tests/runtime/test_patches_submap.py
"""

from __future__ import annotations

import hashlib
import re
import struct

import pytest

import srccut

LOAD, ZERO = 0xB940094A, 0x2A1F03EA


def word_hash(word: int) -> str:
    return "sha256:" + hashlib.sha256(struct.pack("<I", word)).hexdigest()[:16]   # recomp/patches.py word_hash


@pytest.mark.parametrize("table", ["patches-mkw-180.txt", "patches-mkw-190.txt"])
def test_site_zeroes_the_loaded_register(table: str) -> None:
    text = (srccut.ROOT / "recomp" / table).read_text(encoding="utf-8")
    assert re.search(r"^set submap MKWMP_HIDE_FREE_MAP 0$", text, re.M)
    rows = re.findall(r"^site submap main (\w+) (\S+) (\w+)\s", text, re.M)
    assert len(rows) == 1
    _, original, replacement = rows[0]
    assert original == word_hash(LOAD)
    assert int(replacement, 16) == ZERO  # orr w10, wzr, wzr
    assert LOAD & 31 == ZERO & 31
