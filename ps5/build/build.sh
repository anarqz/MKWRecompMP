#!/bin/bash
# Builds MKWRecompMP for the PS5 from your own copy of the game: one package for ShadowMountPlus.
#
#   bash ps5/build/build.sh "/path/to/Mario Kart World.nup"
#
# The installer (ps5/installer) runs this in its own small Linux, which has every tool. By hand: as root in Ubuntu 24.04
# (WSL or a PC), once ps5/build/toolchain.sh is done.
#
# Out: $OUT/PPSA99180.ffpkg and $OUT/package.json (what it was made of). The game version (1.8.0 or 1.9.0) is read from
# the .nup. The tree is copied to $WORK, an ext4 disk (a Windows drive is ~10x slower for the ~50 000 build files), where
# what was made stays between runs: a step runs again only when what it reads has changed.
set -euo pipefail
NUP=${1:-}
[[ -n $NUP && -f $NUP ]] || { echo "usage: build.sh <game .nup>   (your own copy of Mario Kart World 1.8.0 or 1.9.0)" >&2; exit 2; }
ROOT=${ROOT:-$(cd "$(dirname "$0")/../.." && pwd)}   # this repository
WORK=${WORK:-/work}
export TC=${TC:-/tc} OUT=${OUT:-$WORK/out}
for f in npln/mod-core/src/plat.h infinity-sdk/ps5/build.py; do
    [[ -f $ROOT/$f ]] || { echo "no $f in $ROOT: run 'git submodule update --init' there" >&2; exit 2; }
done
READY=; [[ -f $TC/IMAGE ]] && READY=1               # the installer's Linux (ps5/installer/image): nothing to set up
L=${LOGS:-/root/mkwmp-build}; mkdir -p "$L" "$OUT"
# "progress 100 11604" (translate.py) and "[12/340]" (ninja) as "    3 %", for the installer (PROGRESS=1)
share() {
    local line p was=
    while IFS= read -r line; do
        [[ ${PROGRESS:-} && ( $line =~ ^progress\ ([0-9]+)\ ([0-9]+) || $line =~ ^\[([0-9]+)/([0-9]+)\] ) ]] || continue
        p=$((100 * BASH_REMATCH[1] / BASH_REMATCH[2]))
        [[ $p == "$was" ]] || echo "    $p %"
        was=$p
    done
}
step() {
    local n=$1 t=$SECONDS; shift
    echo "==> $n"
    "$@" 2>&1 | tee "$L/$n.log" | share || { tail -n 40 "$L/$n.log"; echo "FAILED: $n (log $L/$n.log)"; exit 1; }
    echo "    done in $((SECONDS-t)) s"
}
export DEBIAN_FRONTEND=noninteractive PATH=/opt/venv/bin:/usr/local/bin:$HOME/.cargo/bin:$PATH
export UV_PYTHON_INSTALL_DIR=/opt/uv/python UV_CACHE_DIR=/opt/uv/cache UV_PROJECT_ENVIRONMENT=/opt/uv/venv UV_LINK_MODE=copy
PY=$UV_PROJECT_ENVIRONMENT/bin/python
VERSION=$(tr -d '\r\n' < "$ROOT/VERSION")
export MKWMP_BUILD_VERSION=$VERSION                   # the version the title reports

# The tree to $WORK (port/, mods/, ps5/ and mkwmp/, the mod); files gone from it go, what was built and the game's files stay
# By content, and a file that changed gets the date of now: the installer's source is all dated 1970 (make.py), and with
# that date kept ninja took a changed file for an old one and left it out of an update.
echo "==> sync"
mkdir -p "$WORK/port" "$WORK/mods" "$WORK/ps5" "$WORK/mkwmp"
SYNC=(rsync -a --checksum --no-times --delete)
"${SYNC[@]}" --exclude '/build/' --exclude '/game/' --exclude '/scratchpad/' "$ROOT/ps5/port/" "$WORK/port/"
"${SYNC[@]}" "$ROOT/ps5/mods/" "$WORK/mods/"
"${SYNC[@]}" --exclude '/port/' --exclude '/mods/' --exclude '/installer/' "$ROOT/ps5/" "$WORK/ps5/"
"${SYNC[@]}" --exclude 'build/' --exclude 'target/' --exclude '.git' --exclude '/ps5/' "$ROOT/" "$WORK/mkwmp/"
find "$WORK/ps5" -type f \( -name '*.sh' -o -name '*.ld' -o -name '*.ini.ps5' \) -exec sed -i 's/\r$//' {} +

if [[ -z $READY ]]; then
    [ -x "$TC/mkw/bin/ps5cc" ] || { echo "no PS5 tools in $TC: run ps5/build/toolchain.sh first" >&2; exit 2; }
    [ -x /usr/local/bin/makefs ] || step makefs bash "$ROOT/ps5/build/makefs.sh"     # the UFS2 superblock at 65536
    command -v glslc >/dev/null && command -v makefs >/dev/null || step apt apt-get install -y -q --no-install-recommends glslc libshaderc-dev
    command -v uv >/dev/null || step uv sh -c 'curl -LsSf https://astral.sh/uv/install.sh | env UV_INSTALL_DIR=/usr/local/bin sh'
    (cd "$WORK/port" && step python uv sync --no-dev --inexact)
fi

cd "$WORK/port"
# The game's exefs: extracted again when the .nup is another one (another version or update)
mkdir -p game build
stamp=$(stat -c '%s %Y' "$NUP")
if [[ ! -f game/exefs/main.npdm || $(cat game/.nup-stamp 2>/dev/null) != "$stamp" ]]; then
    rm -rf game/exefs
    step exefs "$PY" tools/prepare/nup.py extract "$NUP" game --part exefs
    echo "$stamp" > game/.nup-stamp
fi
GAME=$("$PY" recomp/versions.py --number game/exefs)
GEN=$("$PY" recomp/versions.py --gen-dir game/exefs)
echo "==> game version $GAME ($GEN)"
# The game's C: generated again when the recompiler or a patch table changed (an update of this repository) or the exefs
# did. gen.py leaves the files whose text did not change alone, so the build after it compiles only the others.
gen_in=$( { echo "$stamp"; find recomp -type f \( -name '*.py' -o -name '*.txt' \) -print0 | sort -z | xargs -0 sha256sum; } | sha256sum | cut -d' ' -f1)
if [[ ! -f $GEN/layout.json || $(cat "$GEN/.gen-inputs" 2>/dev/null) != "$gen_in" ]]; then
    step gen "$PY" recomp/gen.py --exefs game/exefs --jobs "$(nproc)"
    echo "$gen_in" > "$GEN/.gen-inputs"
fi
# The GPU's instruction set, from NVIDIA's own tool, which this fetches from NVIDIA (84 MB, once)
[ -f build/sm86/instructions.json ] || step spec "$PY" sm86/spec/spec.py --out build/sm86 --cache scratchpad/nvidia
# The shaders come from the RomFS: extracted again for another version
if [[ $(cat build/.shaders-version 2>/dev/null) != "$GAME" ]]; then rm -f build/shaders/index.csv build/pipeline-pairs.bin; fi
[ -f build/shaders/index.csv ] || step extract "$PY" tools/shaders/extract.py --romfs "$NUP" --exefs game/exefs --out build/shaders
[ -f build/pipeline-pairs.bin ] || step pairs "$PY" tools/shaders/pipeline_pairs.py --shaders build/shaders --out build/pipeline-pairs.bin
echo "$GAME" > build/.shaders-version
step translate "$PY" tools/shaders/translate.py --shaders build/shaders --out build/spirv --spec build/sm86/instructions.json --no-validate --progress --jobs "$(nproc)"
step pack "$PY" tools/shaders/pack.py --dir build/spirv

# The mod, built in. Its version is the mod's own: a server can refuse one that is older than its minimum
(cd "$WORK/mkwmp/native/probe" && step mod python3 -I build_builtin.py --version "$VERSION")
# Infinity's library, which the title links: a console loads none. The installer carries it, built (INFINITY_LIB)
if [[ -z ${INFINITY_LIB:-} ]]; then
    export RUSTUP_TOOLCHAIN=1.99.0                    # its standard library is built for the console too: one known version
    command -v rustup >/dev/null || step rustup sh -c 'curl --proto "=https" -LsSf https://sh.rustup.rs | sh -s -- -y --no-modify-path --profile minimal --default-toolchain none'
    [ -f "$(rustc --print sysroot 2>/dev/null)/lib/rustlib/src/rust/library/Cargo.lock" ] || step rust rustup toolchain install "$RUSTUP_TOOLCHAIN" --profile minimal --component rust-src
    step infinity python3 -I "$WORK/mkwmp/infinity-sdk/ps5/build.py" make --sdk "$TC/deps/ps5-payload-sdk" --cc "$TC/mkw/bin/ps5cc" \
        --target-dir "$WORK/port/build/infinity"
    export INFINITY_LIB=$WORK/port/build/infinity/x86_64-sie-ps5/ps5/libinfinity.a
fi
# with DS5Experience, the PS5's own mod (ps5/mods/ds5experience): the DualSense's triggers and speaker
step build "$PY" tools/build/build.py --target ps5 --gen "$GEN" --plugin "$WORK/mkwmp/native/probe" --plugin "$WORK/mods/ds5experience"
step link env OUT="$WORK/port/build/ps5" bash "$WORK/ps5/toolchain/link_title.sh"
step package env WORK="$WORK" OUT="$OUT" GAME="$GAME" VERSION="$VERSION" bash "$WORK/ps5/build/package.sh"
echo "==> BUILT: $OUT/PPSA99180.ffpkg"
cat "$OUT/package.json"