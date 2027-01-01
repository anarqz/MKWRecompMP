#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
"""Builds the vote button's Random card with the "Classic Track" lettering (2.2.0): the game's own C_Random (Layout/,
ASTC 4x4 sRGB, 540x305, block linear) with a lettering PNG laid over it, as a new texture the mod adds to the RomFS
(romfs/Layout/<name>.Nin_Ounce_NVN2.bntx.zs plus its manifest.tsv line). The game's C_Random is left as it is: the
roulette grid and every other place keep it; only the vote button asks for the new name (coursevote.c).

The new file is the original with only the pixels and the names changed: same format, size, tiling and layout, so
nothing else in the BNTX moves. The new name must have as many characters as "C_Random".

    python tools/vote/make_random_card.py --nup "<the .nup>" --out native/probe/romfs

The lettering is tools/vote/classic-track.png (Alex's art, "Classic Track" in English for every language), scaled
and centred by --place. build_plugin.py --package ships native/probe/romfs as the mod's romfs/.

Needs Python 3.14+ (compression.zstd), numpy, Pillow, texture2ddecoder and astc-encoder-py; reads the RomFS with
mkw-recomp's tools/prepare/nup.py (--recomp, default ../mkw-recomp next to this repository). --png writes the card as
a PNG too, to look at.
"""
import argparse
import hashlib
import struct
import sys
from compression import zstd
from pathlib import Path

import numpy as np

SRC = "Layout/C_Random.Nin_Ounce_NVN2.bntx.zs"
OLD = b"C_Random"
BLOCK = 4   # ASTC 4x4: 16 bytes a block
# The byte order inside a 512-byte GOB on this console, above the 16 bytes of a block: bit 4 is row bit 0, bit 5 row
# bit 1, bit 6 column bit 4 (in bytes), bit 7 row bit 2, bit 8 column bit 5. Found on C_Random itself (the only
# order of the five that gives a smooth picture); not the Switch 1's.
GOB_BITS = (("y", 0), ("y", 1), ("x", 4), ("y", 2), ("x", 5))


class Texture:
    def __init__(self, bntx: bytes):
        self.b = bytearray(bntx)
        i = self.b.find(b"BRTI")
        if self.b[:4] != b"BNTX" or i < 0 or self.b.find(b"BRTI", i + 4) >= 0:
            raise SystemExit("not a BNTX with one texture")
        self.fmt, _access, self.w, self.h = struct.unpack_from("<IIII", self.b, i + 0x1C)
        self.bh = 1 << struct.unpack_from("<I", self.b, i + 0x34)[0]
        self.size = struct.unpack_from("<I", self.b, i + 0x50)[0]
        self.data = struct.unpack_from("<Q", self.b, struct.unpack_from("<Q", self.b, i + 0x70)[0])[0]
        mips = struct.unpack_from("<H", self.b, i + 0x16)[0]
        if self.fmt != 0x2D06 or mips != 1:
            raise SystemExit(f"C_Random is format {self.fmt:#x} with {mips} mips; this tool knows ASTC 4x4 sRGB, one mip")
        bw, bhh = -(-self.w // BLOCK), -(-self.h // BLOCK)
        wb = bw * 16
        gobs_x = -(-wb // 64)
        y = np.arange(bhh)[:, None]
        x = np.arange(wb)[None, :]
        offs = (y // (8 * self.bh)) * (gobs_x * self.bh * 512) + (x // 64) * (self.bh * 512) + ((y % (8 * self.bh)) // 8) * 512
        offs = offs + x % 16
        for k, (axis, bit) in enumerate(GOB_BITS):
            offs = offs + (((y if axis == "y" else x) >> bit) & 1) * (16 << k)
        if int(offs.max()) >= self.size:
            raise SystemExit("the texture's surface is smaller than its blocks")
        self.offs = offs

    def blocks(self) -> bytes:
        surf = np.frombuffer(bytes(self.b), np.uint8, count=self.size, offset=self.data)
        return surf[self.offs].tobytes()

    def set_blocks(self, linear: bytes) -> None:
        surf = np.frombuffer(bytes(self.b), np.uint8, count=self.size, offset=self.data).copy()
        surf[self.offs] = np.frombuffer(linear, np.uint8).reshape(self.offs.shape)   # the padding keeps its bytes
        self.b[self.data:self.data + self.size] = surf.tobytes()

    def rename(self, new: bytes) -> int:
        n = 0
        at = self.b.find(OLD)
        while at >= 0:   # the texture's name and the file's ("C_Random.Nin_Ounce_NVN2") in the string table
            self.b[at:at + len(OLD)] = new
            n += 1
            at = self.b.find(OLD, at + len(OLD))
        return n


def decode(t: Texture):
    import texture2ddecoder
    from PIL import Image
    bgra = texture2ddecoder.decode_astc(t.blocks(), t.w, t.h, BLOCK, BLOCK)
    return Image.frombuffer("RGBA", (t.w, t.h), bgra, "raw", "BGRA").copy()


def encode(img, t: Texture) -> bytes:
    import astc_encoder as ae
    cfg = ae.ASTCConfig(ae.ASTCProfile.LDR_SRGB, BLOCK, BLOCK, 1, ae.ASTCQualityPreset.THOROUGH)
    ctx = ae.ASTCContext(cfg)
    out = ctx.compress(ae.ASTCImage(ae.ASTCType.U8, t.w, t.h, 1, img.convert("RGBA").tobytes()), ae.ASTCSwizzle.from_str("RGBA"))
    want = -(-t.w // BLOCK) * -(-t.h // BLOCK) * 16
    if len(out) != want:
        raise SystemExit(f"the encoder gave {len(out)} bytes, {want} wanted")
    return out


def read_romfs(nup: Path, recomp: Path) -> bytes:
    sys.path.insert(0, str(recomp / "tools" / "prepare"))
    import nup as nupmod
    n = nupmod.Nup(nup)
    return n.read(n.files("romfs")[SRC])


def main() -> None:
    here = Path(__file__).resolve().parents[2]
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--nup", type=Path, required=True, help="the game's .nup (its RomFS has C_Random)")
    ap.add_argument("--lettering", type=Path, default=Path(__file__).with_name("classic-track.png"),
                    help="a PNG, transparent but for the lettering (any size: scaled to --place)")
    # where the lettering goes on the 540x305 card: its centre and width in pixels. The vote button shows the card's
    # top with the game's caption ("Random") over its lower part, so the lettering is centred in the part left above
    ap.add_argument("--place", default="270,108,440", help="centre x, centre y and width of the lettering on the card")
    ap.add_argument("--name", default="C_RndCls", help="the new texture's name, as many characters as C_Random")
    ap.add_argument("--out", type=Path, required=True, help="the mod's romfs folder (gets Layout/ and manifest.tsv)")
    ap.add_argument("--recomp", type=Path, default=here.parent / "mkw-recomp", help="mkw-recomp, for tools/prepare/nup.py")
    ap.add_argument("--png", type=Path, help="also write the card as a PNG")
    a = ap.parse_args()
    from PIL import Image

    new = a.name.encode()
    if len(new) != len(OLD) or not new.isascii():
        raise SystemExit(f"--name must be {len(OLD)} ASCII characters, as C_Random")
    t = Texture(zstd.decompress(read_romfs(a.nup, a.recomp)))
    card = decode(t)
    letters = Image.open(a.lettering).convert("RGBA")
    letters = letters.crop(letters.getchannel("A").getbbox())   # the lettering itself, without its margins
    cx, cy, width = (int(v) for v in a.place.split(","))
    size = (width, round(letters.height * width / letters.width))
    letters = letters.resize(size, Image.Resampling.LANCZOS)
    x, y = cx - size[0] // 2, cy - size[1] // 2
    if x < 0 or y < 0 or x + size[0] > card.width or y + size[1] > card.height:
        raise SystemExit(f"the lettering ({size[0]}x{size[1]} at {x},{y}) does not fit the card ({card.width}x{card.height})")
    card.alpha_composite(letters, (x, y))
    t.set_blocks(encode(card, t))
    if t.rename(new) < 2:
        raise SystemExit("C_Random's names were not found in the BNTX")
    if a.png:
        decode(t).save(a.png)
    rel = f"Layout/{a.name}.Nin_Ounce_NVN2.bntx.zs"
    blob = zstd.compress(bytes(t.b), 19)
    dst = a.out / rel
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(blob)
    line = f"{rel}\t{len(blob)}\t{hashlib.sha256(blob).hexdigest()}\t-\n"   # "-": a file the RomFS does not have
    manifest = a.out / "manifest.tsv"
    lines = [x for x in (manifest.read_text().splitlines(keepends=True) if manifest.exists() else []) if not x.startswith(rel + "\t")]
    manifest.write_text("".join(lines) + line, newline="\n")
    print(f"wrote {dst} ({len(blob)} bytes) and its line in {manifest}")


if __name__ == "__main__":
    main()
