"""Makes the installers players get, in ps5/installer/dist: MKWRecompMP-PS5-Setup.exe and MKWRecompMP-PS5-Setup.AppImage.

    python ps5/installer/make.py            both (Windows, with the build machine of ps5/build/toolchain.sh in WSL and podman there)
    python ps5/installer/make.py --windows  the .exe alone; --linux: the .AppImage alone
    python ps5/installer/make.py --source   only source.tar.gz and source.id, to run app.py from this folder

They carry the source of the last commit (only what a build reads), so commit first, and Infinity's library for the PS5, which
ps5/build/build.sh left in /work, so that no player needs Rust. They have nothing of the game: the check at the end says so.
tools.json names the ready Linux they download (image/make_image.sh). The .exe needs `pip install pyinstaller backports.zstd`;
image/make_appimage.sh brings its own.
"""
import hashlib
import json
import posixpath
import re
import shutil
import subprocess
import sys
import tarfile
from io import BytesIO
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
GIT = shutil.which("git") or "git"      # by its full path: on Windows git may be a .cmd
sys.path.insert(0, str(ROOT / "tools/release"))
import folders  # noqa: E402  (refuses a file with a user's folder or a game server's address in it)

SDK, NPLN = ROOT / "infinity-sdk", ROOT / "npln"
LIBRARY = "/work/port/build/infinity/x86_64-sie-ps5/ps5/libinfinity.a"
# what a build reads, per repository (paths of its last commit)
PARTS = [
    (ROOT, "", ["VERSION", "LICENSE", "NOTICE.md",
                "native/probe", "native/voice/src/mkwmp_voice.h", "native/camera/src/mkwmp_camera.h", "tools/release/folders.py",
                "ps5/LICENSE", "ps5/NOTICE", "ps5/build", "ps5/mkwmp.ini.ps5", "ps5/mods", "ps5/port",
                "ps5/sce_sys", "ps5/toolchain"]),
    (NPLN, "npln/", ["LICENSE", "ADDITIONAL-TERMS.md", "mod-core"]),
    (SDK, "infinity-sdk/", ["LICENSE", "include", "parts", "ps5"]),
]
SKIP = ("ps5/port/tests/", "native/probe/tests/", "native/probe/i18n/src/", "infinity-sdk/parts/tests/")
FORBIDDEN = {b"NSO0": "a Switch program", b"NUP\x01": "a game package", b"\x4f\x15\x3d\x1d": "a PS5 program"}


def git(repo, *args) -> bytes:
    return subprocess.run([GIT, "-C", str(repo), *args], check=True, stdout=subprocess.PIPE).stdout


def check_includes(files) -> None:
    """Every #include "../x" of the mod finds its file: one that is missing shows only on a player's PC, as here it is all there."""
    for name, (data, _) in files.items():
        if name.startswith("native/") and name.endswith((".c", ".h", ".cpp")):
            for inc in re.findall(rb'^\s*#\s*include\s+"(\.\./[^"]+)"', data, re.M):
                path = posixpath.normpath(posixpath.join(posixpath.dirname(name), inc.decode()))
                if path not in files and (ROOT / path).is_file():
                    sys.exit(f"{name} includes {path}, which is not in PARTS")


def source() -> str:
    files: dict[str, tuple[bytes, int]] = {}
    for repo, prefix, paths in PARTS:
        if git(repo, "status", "--porcelain", "--untracked-files=no").strip():
            print(f"note: {repo.name} has changes that are not committed: they are not in this")
        with tarfile.open(fileobj=BytesIO(git(repo, "archive", "--format=tar", "HEAD", "--", *paths))) as t:
            for m in t:
                name = prefix + m.name
                if m.isfile() and not name.startswith(SKIP):
                    files[name] = (t.extractfile(m).read(), m.mode)
    lib = subprocess.run(["wsl.exe", "-u", "root", "-e", "cat", LIBRARY], stdout=subprocess.PIPE).stdout
    if not lib.startswith(b"!<arch>"):
        sys.exit(f"no {LIBRARY} in WSL: run ps5/build/build.sh once")
    files["ps5/lib/libinfinity.a"] = (lib, 0o644)
    for name, (data, _) in files.items():
        for magic, what in FORBIDDEN.items():
            if data.startswith(magic):
                sys.exit(f"{name} is {what}: it can't go in the installer")
    check_includes(files)
    folders.refuse("the installer", [(n, d) for n, (d, _) in files.items()])
    raw = BytesIO()
    with tarfile.open(fileobj=raw, mode="w") as t:      # the same files make the same bytes
        for name in sorted(files):
            info = tarfile.TarInfo(name)
            info.size, info.mode = len(files[name][0]), files[name][1]
            t.addfile(info, BytesIO(files[name][0]))
    import gzip
    (HERE / "source.tar.gz").write_bytes(gzip.compress(raw.getvalue(), 9, mtime=0))
    commit = git(ROOT, "rev-parse", "--short=12", "HEAD").decode().strip()
    mark = f"{(ROOT / 'VERSION').read_text().strip()} {commit} {hashlib.sha256(raw.getvalue()).hexdigest()[:12]}"
    (HERE / "source.id").write_text(mark + "\n", encoding="ascii")
    print(f"source: {len(files)} files, {(HERE / 'source.tar.gz').stat().st_size / 1e6:.1f} MB, {mark}")
    return mark


def main() -> None:
    source()
    if "--source" in sys.argv:
        return
    if "--linux" not in sys.argv:
        windows()
    if "--windows" not in sys.argv:
        path = subprocess.run(["wsl.exe", "-u", "root", "-e", "wslpath", "-a", HERE.as_posix()], check=True, stdout=subprocess.PIPE).stdout.decode().strip()
        subprocess.run(["wsl.exe", "-u", "root", "-e", "bash", f"{path}/image/make_appimage.sh"], check=True)
    for f in sorted((HERE / "dist").glob("MKWRecompMP-PS5-Setup.*")):
        print(f"{f}: {f.stat().st_size / 1e6:.1f} MB, sha256 {hashlib.sha256(f.read_bytes()).hexdigest()}")


def windows() -> None:
    t = json.loads((HERE / "tools.json").read_text(encoding="utf-8"))
    print(f"tools: image {t['image']}, {t['url']}")
    launcher, port, work = ROOT / "assets/launcher", ROOT / "ps5/port", HERE / "build"
    data = [(HERE / n, ".") for n in ("source.tar.gz", "source.id", "tools.json")]
    data += [(launcher / "Art" / n, "art") for n in ("logo.png", "step-server.png", "step-game.png", "step-online.png", "step-done.png")]
    data += [(launcher / "mkwmp.ico", "art"), (port / "tools/prepare/nup.py", "port/tools/prepare"), (port / "recomp/versions.py", "port/recomp"),
             (ROOT / "LICENSE", "."), (ROOT / "ps5/NOTICE", ".")]
    subprocess.run([sys.executable, "-m", "PyInstaller", "--noconfirm", "--clean", "--log-level", "WARN", "--onefile", "--windowed",
                    "--name", "MKWRecompMP-PS5-Setup", "--icon", str(launcher / "mkwmp.ico"), "--exclude-module", "PIL", "--exclude-module", "numpy",
                    *(x for f, to in data for x in ("--add-data", f"{f};{to}")),
                    "--distpath", str(HERE / "dist"), "--workpath", str(work), "--specpath", str(work), str(HERE / "app.py")], check=True)


if __name__ == "__main__":
    main()