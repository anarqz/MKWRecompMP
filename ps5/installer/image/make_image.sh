#!/bin/bash
# Makes the installer's tools image: a Linux file system with everything a build needs, which the installer imports in WSL
# as "MKWRecompMP-PS5". A player's PC then compiles no toolchain and installs no package.
#
#   bash ps5/installer/image/make_image.sh [OUT.tar.gz]      (root, on the build machine of ps5/build/toolchain.sh, podman)
#
# There is nothing of the game in it, nor NVIDIA's disassembler (ps5/port/sm86/spec/spec.py fetches that from NVIDIA on
# the player's PC), nor this repository's own source, which the installer brings. So it changes only when the tools do:
# then raise IMAGE below, and TOOLS in ../installer/tools.json with what this prints.
set -euo pipefail
IMAGE=1
ROOT=$(cd "$(dirname "$0")/../../.." && pwd) TC=${TC:-/tc} WORK=${WORK:-/work}
OUT=${1:-$WORK/out/mkwrecompmp-ps5-tools-$IMAGE.tar.gz}
C=$(mktemp -d); trap 'rm -rf "$C"' EXIT
R=$C/root V=projects/PS5_Vulkan
mkdir -p "$R$TC/mkw" "$R/work/port" "$R/work/mkwmp/native/probe/build" "$R/etc" "$(dirname "$OUT")"
(cd "$TC" && cp -a --parents mkw/bin mkw/deps deps/ps5-payload-sdk deps/cpm/*/*/include deps/cpm/*/*/LICENSE* \
    $V/{LICENSE,NOTICE.md,tooling,runtime,vendor,tools/radv-link.sh,build/host/ps5-native-tool} \
    $V/.deps/native/radv-release/lib/libvulkan_radeon.ps5.a "$R$TC/")
cp -a "$WORK/mkwmp/native/probe/build/builtin" "$R/work/mkwmp/native/probe/build/"     # mbedTLS and Mozilla's CA roots
cp "$ROOT/ps5/port/pyproject.toml" "$ROOT/ps5/port/uv.lock" "$R/work/port/"
cp "$(command -v uv)" "$R/uv"
echo "$IMAGE" > "$R$TC/IMAGE"
# The Windows drives as in any WSL, and nothing else of Windows: its PATH would put its programs in the build's way
printf '[automount]\nenabled=true\n[interop]\nenabled=false\nappendWindowsPath=false\n[user]\ndefault=root\n' > "$R/etc/wsl.conf"
tr -d '\r' < "$ROOT/ps5/installer/image/Containerfile" > "$C/Containerfile"
cp "$ROOT/ps5/build/makefs.sh" "$C/makefs.sh"
podman build -q -t mkwrecompmp-ps5-tools "$C" > /dev/null
id=$(podman create mkwrecompmp-ps5-tools /bin/true)
podman export "$id" | gzip -9 -n > "$OUT.part"
podman rm "$id" > /dev/null; podman rmi mkwrecompmp-ps5-tools > /dev/null
mv "$OUT.part" "$OUT"
ls -la "$OUT"; sha256sum "$OUT"