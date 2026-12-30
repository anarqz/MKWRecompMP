"""The runtime's .nup reader (runtime/sdk/fs/nup.c) against the setup's (tools/prepare/nup.py) on packages of several
titles, as Eglantine's --pack-nup writes the base game and an update: both layer the titles the same way (an update's
RomFS over the base game's, its ExeFS whole, DLC left out, by version). nup.c is built alone with t_nup.c, which stubs
the platform layer on stdio; zstd is stubbed too, so the packages here store files raw (the setup's
reader is checked on a zstd frame at the end of this file).

Usage: uv run pytest tests/runtime/test_nup.py   (CC names the compiler, else clang, cc or gcc on PATH)
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/prepare"))
import nup  # noqa: E402
from nupmake import layered_nup  # noqa: E402  (tests/_lib)

MKW = 0x0400C3F00006E000
ODD = "Recomp C ñ"  # a space and an accent, as the players' folders have
STUB_HOST = "#pragma once\nvoid rt_log(const char *fmt, ...);\n"
# nup.c's decompression path, never reached here (no zstd frames): enough to compile it
STUB_ZSTD = """#pragma once
#include <stddef.h>
typedef struct ZSTD_DCtx_s ZSTD_DCtx;
typedef struct { const void *src; size_t size, pos; } ZSTD_inBuffer;
typedef struct { void *dst; size_t size, pos; } ZSTD_outBuffer;
enum { ZSTD_d_windowLogMax = 100 };
static inline ZSTD_DCtx *ZSTD_createDCtx(void) { return NULL; }
static inline size_t ZSTD_freeDCtx(ZSTD_DCtx *z) { (void)z; return 0; }
static inline size_t ZSTD_DCtx_setParameter(ZSTD_DCtx *z, int p, int v) { (void)z; (void)p; (void)v; return 0; }
static inline unsigned ZSTD_isError(size_t r) { (void)r; return 1; }
static inline size_t ZSTD_decompressStream(ZSTD_DCtx *z, ZSTD_outBuffer *o, ZSTD_inBuffer *i) {
    (void)z; (void)o; (void)i; return (size_t)-1;
}
"""


@pytest.fixture(scope="module")
def t_nup(tmp_path_factory: pytest.TempPathFactory) -> Path:
    # CC may be a command with arguments ("zig cc"); a compiler found on PATH is one path, spaces and all
    # ("C:\Program Files\LLVM\bin\clang.EXE" on the Windows runner)
    found = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")
    cc = os.environ["CC"].split() if os.environ.get("CC") else [found] if found else None
    if not cc:
        pytest.skip("no C compiler")
    out = tmp_path_factory.mktemp("t_nup")
    (out / "host.h").write_text(STUB_HOST)
    (out / "zstd.h").write_text(STUB_ZSTD)
    exe = out / ("t_nup.exe" if os.name == "nt" else "t_nup")
    # clang on Windows targets MSVC by default, whose CRT marks fopen and strdup deprecated; the runtime builds with
    # llvm-mingw, where they are not, so -Werror would fail on the CRT's notice, not on the code
    crt = ["-D_CRT_SECURE_NO_WARNINGS", "-D_CRT_NONSTDC_NO_DEPRECATE"] if os.name == "nt" else []
    subprocess.run([*cc, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", *crt, f"-I{out}",
                    f"-I{ROOT / 'runtime'}", f"-I{ROOT / 'runtime/sdk/fs'}", str(ROOT / "tests/runtime/t_nup.c"),
                    str(ROOT / "runtime/sdk/fs/nup.c"), "-o", str(exe)], check=True)  # fmt: skip
    return exe


def listing(exe: Path, pkg: Path) -> list[str]:
    p = subprocess.run([str(exe), str(pkg)], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr
    return p.stdout.splitlines()


def expected(pkg: Path) -> list[str]:
    n = nup.Nup(pkg)
    return [f"{part}\t{k}\t{n.read(e).decode()}" for part in ("exefs", "romfs") for k, e in n.files(part).items()]


BASE = {"exefs/main": b"NSO0 1.0.0", "exefs/subsdk0": b"old", "romfs/a.bin": b"a100", "romfs/Sub/b": b"b100",
        "romfs/gone": b"only in 1.0.0", "romfs/Sub/Deep/c": b"c100"}  # fmt: skip
UPDATE = {"exefs/main": b"NSO0 1.8.0", "exefs/subsdk0": b"movie", "exefs/subsdk1": b"old", "romfs/a.bin": b"a180",
          "romfs/Sub/new": b"new", "romfs/Sub/Deep/c": b"c180"}  # fmt: skip


@pytest.mark.parametrize(
    "titles",
    [
        [(MKW, 0, BASE), (MKW, 917504, UPDATE)],  # Eglantine's order: base, then update, one title id
        [(MKW | 0x800, 917504, UPDATE), (MKW | 0x1001, 65536, {"romfs/a.bin": b"dlc"}), (MKW, 0, BASE)],
        [(MKW, 0, BASE), (MKW, 917504, {"romfs/a.bin": b"a180"})],  # an update without its own ExeFS
        [(MKW, 0, BASE)],  # one title, as a dump or nup.py pack: read as before
    ],
    ids=["eglantine", "dlc-and-order", "romfs-only-update", "one-title"],
)
def test_runtime_layers_titles_as_the_setup(t_nup: Path, tmp_path: Path, titles: list) -> None:
    pkg = tmp_path / "g.nup"
    layered_nup(pkg, titles)
    got = listing(t_nup, pkg)
    assert got == expected(pkg)
    if len(titles) > 1:
        assert "romfs\ta.bin\ta180" in got and "romfs\tSub/b\tb100" in got and "romfs\tgone\tonly in 1.0.0" in got


# the setup's reader and packer alone (tools/prepare/nup.py)
@pytest.mark.parametrize("cut", [8, 0x80 + 8, 0x80 + 0x30 + 0x40 + 3 * 24 + 16])
def test_nup_cut_table_is_reported(tmp_path: Path, cut: int) -> None:
    src = tmp_path / "source"
    for name in ("exefs/main", "romfs/file"):
        path = src / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"synthetic")
    package = tmp_path / "cut.nup"
    nup.pack(src, package, 0x0400C3F00006E000, 0)
    data = package.read_bytes()
    assert nup.Nup(package).files("romfs")
    package.write_bytes(data[:cut])
    with pytest.raises(ValueError, match="cut short"):
        nup.Nup(package).files("romfs")


def test_nup_pack_reads_back(tmp_path: Path) -> None:
    # a loose dump packed into one .nup (nup.py pack) reads back the same through the module the setup uses
    src = tmp_path / ODD
    files = {"exefs/main": b"NSO0" + bytes(100), "romfs/a.bin": b"x" * 5000, "romfs/Sub Dir/b": b"yz", "romfs/c": b""}
    for name, data in files.items():
        (src / name).parent.mkdir(parents=True, exist_ok=True)
        (src / name).write_bytes(data)
    out = tmp_path / "g.nup"
    nup.pack(src, out, 0x0400C3F00006E000, 0)
    n = nup.Nup(out)
    assert n.title_id == "0400C3F00006E000" and n.version == 0
    got = {f"{part}/{k}": n.read(e) for part in ("exefs", "romfs") for k, e in n.files(part).items()}
    assert got == files


def test_nup_titles_layered(tmp_path: Path) -> None:
    # base game + an update holding only what it changes (Eglantine's --pack-nup): the RomFS read through every title,
    # the newest file kept; the ExeFS the update's whole; a DLC (another title id) and a title's order in the table
    # ignored, by version; one zstd frame read back
    mkw = 0x0400C3F00006E000
    base = {"exefs/main": b"NSO0 1.0.0", "exefs/subsdk0": b"old", "romfs/a.bin": b"a100", "romfs/Sub/b": b"b100",
            "romfs/gone": b"only in 1.0.0"}  # fmt: skip
    update = {"exefs/main": b"NSO0 1.8.0", "exefs/subsdk0": b"movie", "exefs/subsdk1": b"old",
              "romfs/a.bin": b"a180", "romfs/Sub/z:new": b"n" * 4000}  # fmt: skip
    dlc = {"romfs/a.bin": b"dlc", "romfs/dlc": b"d"}
    out = tmp_path / "layered.nup"
    layered_nup(out, [(mkw, 917504, update), (mkw | 0x1001, 65536, dlc), (mkw, 0, base)])
    n = nup.Nup(out)
    assert (n.title_id, n.version) == ("0400C3F00006E000", 917504)
    exefs = {k: n.read(e) for k, e in n.files("exefs").items()}
    romfs = {k: n.read(e) for k, e in n.files("romfs").items()}
    assert exefs == {"main": b"NSO0 1.8.0", "subsdk0": b"movie", "subsdk1": b"old"}
    assert romfs == {"a.bin": b"a180", "Sub/b": b"b100", "Sub/new": b"n" * 4000, "gone": b"only in 1.0.0"}
    assert list(n.files("romfs")) == sorted(romfs)
    # an update without an ExeFS of its own: the base game's
    layered_nup(out, [(mkw, 0, base), (mkw | 0x800, 917504, {"romfs/a.bin": b"a180"})])
    n = nup.Nup(out)
    assert n.version == 917504 and n.read(n.files("exefs")["main"]) == b"NSO0 1.0.0"
    assert n.read(n.files("romfs")["a.bin"]) == b"a180" and set(n.files("romfs")) == {"a.bin", "Sub/b", "gone"}
