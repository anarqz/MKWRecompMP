#!/bin/bash
# The package as an exFAT image (.exfat) in place of package.sh's UFS2 one (.ffpkg), for a console where ShadowMountPlus
# cannot mount the .ffpkg (seen on FW 14.00: nmount "Invalid argument"). The same contents, 64 KiB clusters.
# By hand, as root, after build.sh:   bash ps5/build/package-exfat.sh      -> /work/out/PPSA99180.exfat
# Needs: apt-get install exfatprogs exfat-fuse
# Made from the player's own copy of the game: for them only, never shared.
set -euo pipefail
WORK=${WORK:-/work} OUT=${OUT:-/work/out}
B=$WORK/port/build TREE=$OUT/tree-exfat MNT=$OUT/mnt-exfat IMG=$OUT/PPSA99180.exfat
for t in mkfs.exfat fsck.exfat mount.exfat-fuse losetup; do
    command -v "$t" >/dev/null || { echo "missing: $t (apt-get install exfatprogs exfat-fuse)" >&2; exit 1; }
done
LOOP=
cleanup() {
    mountpoint -q "$MNT" 2>/dev/null && umount "$MNT"
    [[ -z $LOOP ]] || losetup -d "$LOOP"
    rm -rf "$TREE"
    rmdir "$MNT" 2>/dev/null || true
}
trap cleanup EXIT
rm -rf "$TREE" "$IMG"
mkdir -p "$TREE/spirv" "$TREE/mods/mkwmp/i18n" "$TREE/mods/DS5Experience/i18n" "$MNT"
# The tree of package.sh
cp -a "$B/ps5/title/PPSA99180/." "$TREE/"
cp -a "$WORK/port/game/exefs" "$TREE/exefs"
cp -a "$B/pipeline-pairs.bin" "$TREE/"
cp "$WORK/ps5/mkwmp.ini.ps5" "$TREE/mkwmp.ini"
find "$WORK/mkwmp/native/probe/i18n" -maxdepth 1 -name '*.json' -not -name map.json -exec cp {} "$TREE/mods/mkwmp/i18n/" \;
cp "$WORK"/mods/ds5experience/i18n/*.json "$TREE/mods/DS5Experience/i18n/"
cp "$B"/spirv/*.tsv "$TREE/spirv/" 2>/dev/null || true
cp "$B/spirv/shaders.pack" "$TREE/spirv/"
for f in eboot.bin sce_sys/param.json sce_module/libc.prx exefs/main.npdm; do
    [[ -s $TREE/$f ]] || { echo "missing in the package: $f" >&2; exit 1; }
done
truncate -s "$(( $(du -sm --apparent-size "$TREE" | cut -f1) + 128 ))M" "$IMG"
mkfs.exfat -c 65536 "$IMG" >/dev/null
LOOP=$(losetup -f --show "$IMG")
mount.exfat-fuse "$LOOP" "$MNT" >/dev/null
cp -r "$TREE/." "$MNT/"
# The pack counts only while its folder is not newer than it: both dates are set, the folder's a day older.
# Always a date with -d: a plain touch through exfat-fuse writes 1970
touch -d '1 day ago' "$MNT/spirv"
touch -d '1 minute ago' "$MNT/spirv/shaders.pack"
sync
umount "$MNT"
# Read back from the image: the contents, and that date
mount.exfat-fuse -o ro "$LOOP" "$MNT" >/dev/null
diff -r "$TREE" "$MNT"
[[ $MNT/spirv/shaders.pack -nt $MNT/spirv ]] || { echo "shaders.pack is not newer than its folder" >&2; exit 1; }
umount "$MNT"
fsck.exfat -n "$LOOP" >/dev/null
echo "==> $IMG"
sha256sum "$IMG"
