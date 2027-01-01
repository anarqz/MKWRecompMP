#!/bin/bash
# Builds the makefs the .ffpkg is made with: /usr/local/bin/makefs (before the package's /usr/sbin/makefs in PATH).
#
# The makefs of Debian and Ubuntu (20190105, from NetBSD) writes a UFS2 image's superblock at 8192, the UFS1 place, and
# fs_sblkno 8 with it: its ffs/mkfs.c has "#if 0" around sblock.fs_sblockloc = SBLOCK_UFS2. The PS5's UFS2 mount refuses that
# image with "Invalid argument" (nmount, FW 14.00 and 14.22). With the line enabled the superblock is at 65536, where UFS2
# has it (FreeBSD removed the same #if 0 in 2014: freebsd-src 646fc9ccadab), and the image mounts.
#
#   bash ps5/build/makefs.sh        (root, Ubuntu 24.04 or Debian; the tools image runs it too: ps5/installer/image)
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
apt-get install -y -q --no-install-recommends build-essential dpkg-dev bmake debhelper curl ca-certificates
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cd "$D"
curl -fsSL -O https://deb.debian.org/debian/pool/main/m/makefs/makefs_20190105.orig.tar.gz
curl -fsSL -O https://deb.debian.org/debian/pool/main/m/makefs/makefs_20190105-3.debian.tar.xz
tar xzf makefs_20190105.orig.tar.gz
tar xJf makefs_20190105-3.debian.tar.xz
mv debian makefs/debian
sed -i 's|^#if 0 /\* XXX makefs is used for small filesystems\. \*/$|#if 1 /* patched: UFS2 superblock at SBLOCK_UFS2 */|' makefs/src/usr.sbin/makefs/ffs/mkfs.c
grep -q '^#if 1 /\* patched: UFS2 superblock at SBLOCK_UFS2 \*/$' makefs/src/usr.sbin/makefs/ffs/mkfs.c
(cd makefs && dpkg-buildpackage -b -us -uc >/dev/null)
install -m755 makefs/debian/makefs/usr/sbin/makefs /usr/local/bin/makefs
