#!/usr/bin/env python3
"""Writes native/probe/src/vote_courses.c: the areas, their race layouts and the roads between them, for the course vote
the host writes (coursevote.h, 2.2.0).

    python tools/vote/gen_vote_courses.py <game .nup> <mkw-recomp checkout>

Needs Python 3.14+ (compression.zstd) and mkw-recomp's tools/prepare/nup.py, which reads the RomFS out of the .nup in
place. Reads System/GymlArchive/general_format.Product_{180,190}.sarc.zs (games 1.8.0 and 1.9.0; the servers keep each
version in its own lobbies, so each build's host picks only its own build's layouts):
  - Gyml/CourseAreaGParam/<area>: NormalCourse[0] (the area's base layout, what Classic VS and the roads lead to),
    AdditionalCourseAttachments (the layouts added in 1.8.0/1.9.0, with the game's Weight, 100 when absent: the only
    list the game's own Random draws from, 0x1dcd200 without its flag) and StageType;
  - Gyml/CourseGParam/InterStage*: each road's FromStageIdValue and DestStageIdValue (the areas it joins).
An area's stage id is MurmurHash3 of its StageType or of its file name (classic.c's rule); a race id is MurmurHash3
(x86_32, seed 0) of the course's file name. Only ids are written (and the internal names as comments): nothing of the
game's files. Why the table exists and how it is used: coursevote.h.
"""
import pathlib
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parents[1] / "native" / "probe" / "src" / "vote_courses.c"
ARCHIVE = "System/GymlArchive/general_format.Product_{}.sarc.zs"
PRODUCTS = ("180", "190")
MAX_LAYOUTS = 6


def mm3(text):
    data = text.encode()
    h, c1, c2, m = 0, 0xCC9E2D51, 0x1B873593, 0xFFFFFFFF
    n4 = len(data) // 4 * 4
    for i in range(0, n4, 4):
        k = int.from_bytes(data[i:i + 4], "little") * c1 & m
        k = ((k << 15) | (k >> 17)) & m
        h ^= k * c2 & m
        h = ((h << 13) | (h >> 19)) & m
        h = (h * 5 + 0xE6546B64) & m
    tail = data[n4:]
    if tail:
        k = int.from_bytes(tail, "little") * c1 & m
        k = ((k << 15) | (k >> 17)) & m
        h ^= k * c2 & m
    h ^= len(data)
    h ^= h >> 16
    h = h * 0x85EBCA6B & m
    h ^= h >> 13
    h = h * 0xC2B2AE35 & m
    return h ^ (h >> 16)


def sarc(s):
    hdr = struct.unpack_from("<H", s, 4)[0]
    data = struct.unpack_from("<I", s, 12)[0]
    count = struct.unpack_from("<H", s, hdr + 6)[0]
    names = hdr + 12 + count * 16 + 8
    out = {}
    for i in range(count):
        attr, lo, hi = struct.unpack_from("<III", s, hdr + 12 + i * 16 + 4)
        at = names + (attr & 0xFFFFFF) * 4   # 24 bits: the name table of this archive is past 256 KiB
        out[s[at:s.index(0, at)].decode()] = s[data + lo:data + hi]
    return out


def byml(d):
    assert d[:2] == b"YB", d[:4]
    _, keys_at, strs_at, root = struct.unpack_from("<HIII", d, 2)
    u24 = lambda o: int.from_bytes(d[o:o + 3], "little")
    u32 = lambda o: struct.unpack_from("<I", d, o)[0]

    def table(off):
        if not off:
            return []
        n = u24(off + 1)
        offs = struct.unpack_from(f"<{n + 1}I", d, off + 4)
        return [d[off + o:d.index(0, off + o)].decode() for o in offs[:n]]

    keys, strs = table(keys_at), table(strs_at)

    def val(t, v):
        if t == 0xA0:
            return strs[v]
        if t in (0xD1, 0xD3):
            return v if t == 0xD3 else struct.unpack("<i", struct.pack("<I", v))[0]
        if t in (0xC0, 0xC1):
            return node(v)
        return None

    def node(off):
        t, n = d[off], u24(off + 1)
        if t == 0xC1:
            return {keys[u24(off + 4 + 8 * k)]: val(d[off + 7 + 8 * k], u32(off + 8 + 8 * k)) for k in range(n)}
        types = d[off + 4:off + 4 + n]
        base = off + 4 + ((n + 3) & ~3)
        return [val(types[k], u32(base + 4 * k)) for k in range(n)]

    return node(root)


def stem(path):
    return path.rsplit("/", 1)[-1].split(".", 1)[0]


def read(nup, files, zstd, product):
    """One build's areas (stage ids, name, [(id, base, weight)]), roads as C rows, and race names."""
    key = next(k for k in files if k.endswith(ARCHIVE.format(product)))
    members = sarc(zstd.decompress(nup.read(files[key]), options={zstd.DecompressionParameter.window_log_max: 31}))
    names = {}   # race id -> file name
    roads = []   # (id, from stage, dest stage, name)
    for path, b in members.items():
        if path.startswith("Gyml/CourseGParam/"):
            s = stem(path)
            names[mm3(s)] = s
            if s.startswith("InterStage"):
                p = byml(b)
                roads.append((mm3(s), p.get("FromStageIdValue") or 0, p.get("DestStageIdValue") or 0, s))
    areas = []   # (stage ids, name, [(id, base, weight)])
    for path, b in sorted(members.items()):
        if not path.startswith("Gyml/CourseAreaGParam/"):
            continue
        p = byml(b)
        normal = p.get("NormalCourse") or []
        if not normal:
            continue
        s = stem(path)
        stages = {mm3(s)} | ({mm3(p["StageType"])} if p.get("StageType") else set())
        layouts = [(normal[0], 1, 100)]
        for att in p.get("AdditionalCourseAttachments") or []:
            layouts.append((att["NormalCourse"], 0, att.get("Weight", 100)))
        assert len(layouts) <= MAX_LAYOUTS, s
        for i, _, _ in layouts:
            assert i in names and names[i].startswith("Race_"), (s, i)
        areas.append((sorted(stages), s, layouts))
    stage_area = {st: k for k, (sts, _, _) in enumerate(areas) for st in sts}
    road_rows = []
    for rid, fr, to, s in sorted(roads):
        assert fr in stage_area and to in stage_area, s
        road_rows.append(f"    {{{rid}u, {stage_area[fr]}, {stage_area[to]}}},   // {s}")
    area_rows = []
    for k, (sts, s, layouts) in enumerate(areas):
        ids = ", ".join(f"{i}u" for i, _, _ in layouts)
        ws = ", ".join(str(w) for _, _, w in layouts)
        comment = ", ".join(names[i] for i, _, _ in layouts)
        area_rows.append(f"    {{{len(layouts)}, {{{ids}}}, {{{ws}}}}},   // {k} {s}: {comment}")
    return [s for _, s, _ in areas], area_rows, road_rows


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.path.insert(0, str(pathlib.Path(sys.argv[2]) / "tools" / "prepare"))
    from compression import zstd
    from nup import Nup

    nup = Nup(pathlib.Path(sys.argv[1]))
    files = nup.files("romfs")
    got = {p: read(nup, files, zstd, p) for p in PRODUCTS}
    first = got[PRODUCTS[0]]
    for p in PRODUCTS[1:]:   # one road table for both builds: the same areas in the same order, the same roads
        assert got[p][0] == first[0] and got[p][2] == first[2], f"areas or roads differ in {p}"
    tables = "\n".join(f"""
const struct vote_area VOTE_AREAS_{p}[VOTE_AREA_COUNT] = {{
{chr(10).join(got[p][1])}
}};""" for p in PRODUCTS)
    OUT.write_text(f"""// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Written by tools/vote/gen_vote_courses.py from games {", ".join(p[0] + "." + p[1:] for p in PRODUCTS)} (race ids
// only): do not edit.
#include "vote_courses.h"

// Per build, per area: its layouts (the base layout first, then AdditionalCourseAttachments) and the game's weight of
// each. The builds differ only in the added layouts.{tables}

// Every road between two areas (InterStage*), the same in both builds: its race id, the area it leaves and the area it
// leads to.
const struct vote_road VOTE_ROADS[VOTE_ROAD_COUNT] = {{
{chr(10).join(first[2])}
}};
""", encoding="utf-8", newline="\n")
    print(f"{OUT}: {len(first[0])} areas, {len(first[2])} roads (VOTE_AREA_COUNT, VOTE_ROAD_COUNT)")


if __name__ == "__main__":
    main()
