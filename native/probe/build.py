#!/usr/bin/env python3
"""Build the proxy winmm.dll probe with zig cc.

    python build.py [--zig PATH] [--version X.Y.Z] [--install "<game dir>"] [--debug]

Produces build/winmm.dll. With --install, also copies it into the game folder (next to mkw.exe).
Works on any host with Zig 0.15 (CI: ubuntu): only src/winmm.def (committed) is needed;
build/winmm_host.dll (a copy of System32's winmm, Windows only) is needed just for --install.
"""
import argparse
import os
import pathlib
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
SRC = HERE / "src"
# The seat server's client and the system layer under it (the submodule npln/), and the Infinity SDK's optional parts (the
# submodule infinity-sdk/): the updates, the bug reports, the account page. What is in src/ is MKWMP's own.
SDK = HERE.parents[1] / "infinity-sdk"
MODCORE = HERE.parents[1] / "npln" / "mod-core"
if not (MODCORE / "modcore.py").is_file() or not (SDK / "parts" / "parts.py").is_file():
    sys.exit("npln/ or infinity-sdk/ is empty: git submodule update --init")
sys.dont_write_bytecode = True
sys.path[:0] = [str(MODCORE), str(SDK / "parts")]
import parts  # noqa: E402
from modcore import product_defines  # noqa: E402

# The app on Infinity: public. Its secret is the server's (never in this repository, never in the mod).
APP_ID = "app_mkwmp_07d6474bae26a23ffdd686ee"
# game: what a seat server's friends and presence call this game; id stays for the accounts, the folders and the release
# files
# No game server's address is in the mod: the servers, and which one is official, are Beholder's list alone (online/net.c).
# tools/release/folders.py refuses a file with one.
PRODUCT = dict(id="mkwmp", game="mkwrecompmp")
# the names the SDK's parts and the updater take; the release's key is the one SHA256SUMS is signed with (tools/release)
NAMES = parts.defines(id="mkwmp", name="MKWRecompMP", repo="anarqz/MKWRecompMP", env="MKWMP",
                      release_key="release1:Zuvb-AuF9DcXEzXRSu49EFrb2ilCQnJl1e4ApQJI9Dw")
INCLUDES = [MODCORE / "src", SDK / "include", SDK / "parts" / "include", SDK / "parts" / "updater"]   # after a file's own folder
DEFINES = product_defines(**PRODUCT) + NAMES + [f'-DMKWMP_APP_ID="{APP_ID}"']
CORE_FLAGS = [f"-I{i}" for i in INCLUDES] + DEFINES


def source(name):
    """A source of the mod by its name under src/: MKWMP's own, else the seat client's, else one of the SDK's parts by its
    name there (src/update.c, updater/upd_crypto.c)."""
    return str(next((d / name for d in (SRC, MODCORE / "src") if (d / name).is_file()), SDK / "parts" / name))


BUILD = HERE / "build"
DEFAULT_ZIG = os.path.join(os.path.expanduser("~"), "tools", "zig-x86_64-windows-0.15.2", "zig.exe")
SOURCES = ["dllmain.c", "modmode.c", "coff.c", "probe.c", "log.c", "crash.c", "breadcrumbs.c", "config.c", "notify.c", "launcher.c", "seat.c", "uuid5.c", "friends.c", "lobby_ca.c", "voice.c", "guesthook.c", "hacks.c", "gameaddrs.c", "kartrace.c", "roster.c", "rosterhook.c", "diag.c", "netsnap.c", "anticheat.c", "achook.c", "raceend.c", "vrsync.c", "coursevote.c", "vote_courses.c", "presence_feed.c", "grpctrace.c", "grpchook.c", "natcheck.c",
           "npln.c", "plat_win.c", "plat_net_win.c"]
DEF = SRC / "winmm.def"
HOST_DLL = BUILD / "winmm_host.dll"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zig", default=None, help="zig executable (default: zig on PATH, else the dev path)")
    ap.add_argument("--version", default="dev", help="version string logged by the probe (release tag)")
    ap.add_argument("--install", metavar="GAMEDIR", default=None)
    ap.add_argument("--debug", action="store_true")
    args = ap.parse_args()
    zig = args.zig or shutil.which("zig") or DEFAULT_ZIG

    BUILD.mkdir(exist_ok=True)
    if not DEF.exists() or (args.install and not HOST_DLL.exists()):
        print("generating forwarder .def + winmm_host.dll ...")
        subprocess.run([sys.executable, str(HERE / "gen_def.py")], check=True)
    out = BUILD / "winmm.dll"
    cmd = [
        zig, "cc",
        "-target", "x86_64-windows-gnu",
        "-shared",
        "-O0" if args.debug else "-O2",
        "-g" if args.debug else "-O2",
        "-Wall", "-Wextra",
        f'-DMKWMP_VERSION="{args.version}"',
        "-o", str(out),
    ] + CORE_FLAGS + [source(s) for s in SOURCES] + [str(DEF), "-lws2_32"]

    print("+", " ".join(cmd))
    r = subprocess.run(cmd)
    if r.returncode != 0:
        sys.exit(r.returncode)
    print("built", out, out.stat().st_size, "bytes")

    if args.install:
        gamedir = pathlib.Path(args.install)
        shutil.copy2(out, gamedir / "winmm.dll")
        shutil.copy2(HOST_DLL, gamedir / "winmm_host.dll")
        print("installed", gamedir / "winmm.dll", "+ winmm_host.dll")


if __name__ == "__main__":
    main()
