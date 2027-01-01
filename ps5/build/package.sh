#!/bin/bash
# The package: one UFS2 image (.ffpkg) that ShadowMountPlus mounts as the title (/app0), with the title, the game code
# built from the player's own copy, the translated shaders, the mods' texts and the first settings. build.sh runs it.
#
# The game itself is not in it: the player's .nup goes beside it, in the data folder the title reads and writes
# (<homebrew>/PPSA99180/mkwmp/, port/runtime/platform/ps5_sys.c ps5_boot: the .nup there, whatever its name).
# Made from the player's own copy of the game: for them only, never shared.
set -euo pipefail
: "${WORK:?}" "${OUT:?}" "${GAME:?}" "${VERSION:?}"
B=$WORK/port/build TREE=$OUT/tree PKG=$OUT/PPSA99180.ffpkg
rm -rf "$TREE" "$PKG" "$OUT/package.json"
mkdir -p "$TREE/spirv" "$TREE/mods/mkwmp/i18n" "$TREE/mods/DS5Experience/i18n"
cp -a "$B/ps5/title/PPSA99180/." "$TREE/"                       # eboot.bin, sce_sys/, sce_module/
cp -a "$WORK/port/game/exefs" "$TREE/exefs"
cp -a "$B/pipeline-pairs.bin" "$TREE/"
cp "$WORK/ps5/mkwmp.ini.ps5" "$TREE/mkwmp.ini"                  # copied to the data folder when there is none
find "$WORK/mkwmp/native/probe/i18n" -maxdepth 1 -name '*.json' -not -name map.json -exec cp {} "$TREE/mods/mkwmp/i18n/" \;
cp "$WORK"/mods/ds5experience/i18n/*.json "$TREE/mods/DS5Experience/i18n/"     # the folder is the mod's name
# The shaders as shaders.pack alone (every program's SPIR-V and reflection: gfx_shader_pack.c), not the 46 000 loose files
# too: the image stays under 2 GiB, past which this makefs (20190105, ps5/build/makefs.sh) fails writing. The pack counts only while
# its folder was not written after it: it is stamped last.
cp "$B"/spirv/*.tsv "$TREE/spirv/" 2>/dev/null || true
cp "$B/spirv/shaders.pack" "$TREE/spirv/"
touch "$TREE/spirv/shaders.pack"
for f in eboot.bin sce_sys/param.json sce_module/libc.prx exefs/main.npdm; do
    [[ -s $TREE/$f ]] || { echo "missing in the package: $f" >&2; exit 1; }
done
# The PS5 starts an eboot.bin only when it is marked executable, and the link leaves it without (processSpawn: errno 13)
chmod -R 777 "$TREE"
# 15 % free room (with none, makefs sized the image too small and failed writing past its end), 32 KiB blocks
makefs -t ffs -o version=2,bsize=32768,fsize=4096,optimization=space,minfree=0 -b 15% -f 10% "$PKG" "$TREE"
rm -rf "$TREE"
python3 -I - "$PKG" "$OUT/package.json" "$GAME" "$VERSION" <<'EOF'
import hashlib, json, os, struct, sys
pkg, out, game, version = sys.argv[1:]
with open(pkg, "rb") as f:
    f.seek(65536 + 1372)    # UFS2's superblock (SBLOCK_UFS2), where makefs.sh's makefs writes it
    if struct.unpack("<I", f.read(4))[0] != 0x19540119:
        sys.exit("the package is not a UFS2 image")
    # and its eboot.bin can be started: the root folder (inode 2), its entries, that file's inode
    f.seek(65536)
    sb = f.read(1376)
    iblk, bsize, fsize = struct.unpack_from("<i", sb, 16)[0], *struct.unpack_from("<2i", sb, 48)
    ipg, fpg = struct.unpack_from("<2i", sb, 184)
    def inode(n):
        f.seek((n // ipg * fpg + iblk) * fsize + n % ipg * 256)
        return f.read(256)
    f.seek(struct.unpack_from("<q", inode(2), 112)[0] * fsize)
    folder, at, found = f.read(bsize), 0, {}
    while at < 512 and (length := struct.unpack_from("<H", folder, at + 4)[0]):
        found[folder[at + 8:at + 8 + folder[at + 7]]] = struct.unpack_from("<I", folder, at)[0]
        at += length
    if b"eboot.bin" not in found or not struct.unpack_from("<H", inode(found[b"eboot.bin"]))[0] & 0o111:
        sys.exit("the eboot.bin in the package is not executable: the PS5 would not start it")
    f.seek(0)
    digest = hashlib.file_digest(f, "sha256").hexdigest()
name = ".".join(game) if len(game) == 3 else game
with open(out, "w") as f:
    json.dump({"version": version, "game": name, "size": os.path.getsize(pkg), "sha256": digest}, f)
    f.write("\n")
EOF