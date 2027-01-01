#!/usr/bin/env python3
"""Build the probe as a native mkw-recomp plugin (src/mkw_plugin.h: mkw-recomp's plugin API version 1) with zig cc.

    python build_plugin.py [--zig PATH] [--version X.Y.Z] [--target linux|windows|all] [--test] [--test-ingame] [--test-ui] [--test-online] [--package]

Produces build/plugin/linux/mkwmp.so (x86_64-linux-gnu) and build/plugin/windows/mkwmp.dll (x86_64-windows-gnu, a
plain DLL, not the winmm.dll proxy): the core sources of build.py (minus the winmm loader and the COFF backend, as
build_linux.py), the plat files of the target (with its HTTP: WinHTTP, or libcurl loaded at run
time; and its TLS client for the game's ghost transfers: Schannel, or OpenSSL loaded at run time), the plugin's seat client (seatapi.c, seatd.c), the GameChat camera (camera.c, camcodec.c, camlib.c; plugin
API 3), the chat room on the relay (roomnet.c), the overlay trigger (overlay.c) and src/backend_plugin.c. No settings tab;
the classic start screen's options page only says where the options are (src/ui/mod_page.c, #46). Both export only
mkw_plugin_init, mkw_ui_init and mkw_mod_page (Linux: a version script, linked with --no-undefined). --test also builds tests/test_plugin.c and runs
it against the Linux .so (on a Linux host): a fake MkwPluginApi, no runtime needed. Runs in CI
(.github/workflows/probe-linux.yml).

The native UI (docs/native-ui/PHASE3-MOD-ONLINE.md): on a mkw-recomp with the "ui" extension (src/mkw_ui.h) and no
MKWMP launcher running, the mod registers its pages, tab and home items with the runtime, which draws them
(src/ui/), over an online core that needs no plugin API (src/online/): the start screen's process loads the library
for mkw_ui_init alone. --test-ui builds tests/test_ui_core.c for the host (Windows or Linux) with those sources and a
fake extension (tests/fake_ui.c) and runs it, then again against the host's plugin library (built first when this run
does not build it anyway): its mkw_ui_init with no MkwPluginApi. --test runs it too, on Linux.
src/mkw_plugin.h and src/mkw_ui.h are the fork's, copied by vendor_headers.py.

The in-game overlay (src/ingame.h, src/ingame/: the launcher's toasts and its overlay page drawn in the game's frames)
is C++: its sources and the vendored Dear ImGui 1.91.8 (third_party/imgui, as Infinity's overlay vendors it) are
compiled to objects with zig c++ (C++20, no exceptions, no RTTI; ours with -Wall -Wextra -Werror, ImGui's without
-Werror) and linked into the same library with zig's own libc++, statically (-lc++), so the mod still needs no runtime
library of its own. Nunito is embedded from third_party/fonts by src/ingame/fonts.c (C23 #embed). --test-ingame builds
tests/test_ingame.cpp for the host (Windows or Linux) and runs it: a fake plugin API 5 and a stub launcher, no game.

--package lays the mod out as mkw-recomp's Mods page imports it (and as `mkw --play --mod mkwmp` loads it from
<game>/mods/), with whatever was built, and zips it:

    build/plugin/mod/mkwmp/mod.json
    build/plugin/mod/mkwmp/i18n/<lang>.json              (the mod's texts, which the runtime reads: i18n/*.json but map.json)
    build/plugin/mod/mkwmp/CHANGELOG.md                  (the repository's, for Options > What's New)
    build/plugin/mod/mkwmp/romfs/manifest.tsv, Layout/   (files the mod adds to the game's RomFS: the vote's Random card)
    build/plugin/mod/mkwmp/LICENSE, NOTICE.md, licenses/ (the repository's, and tools/release/licenses/)
    build/plugin/mod/mkwmp/plugin/mkwmp.dll, mkwmp.so    (only libraries with mkw_plugin_init go in plugin/: the
                                                         runtime loads every one there)
    build/plugin/mod/mkwmp/mkwmp-voice.dll, libmkwmp-voice.so   (when native/voice built them; the probe's home is
                                                         the mod folder, so it loads them from there)
    build/plugin/mod/mkwmp/mkwmp-camera.dll, libmkwmp-camera.so (when native/camera built them: the webcam capture)
    build/plugin/mod/mkwmp/infinity.dll, libinfinity.so  (Infinity's library, ../../infinity-sdk: accounts, friends,
                                                         invitations and the server list; built here with cargo, for
                                                         Linux with cargo-zigbuild)
    build/plugin/mod/mkwmp/mkwmp-updater.exe, mkwmp-updater, mkwmp-updater.sh   (the SDK's updater; the script starts the
                                                         program beside it, for what looks for the script's name)
    build/plugin/mkwmp-mod.zip
"""
import argparse
import os as _os
_os.environ["MKWMP_NO_BROWSER"] = _os.environ["NPLN_NO_BROWSER"] = "1"   # every test this script starts: links never open the player's browser
import pathlib
import platform
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
sys.dont_write_bytecode = True   # importing build.py must not leave __pycache__ in the tree
sys.path[:0] = [str(HERE), str(HERE.parents[1] / "tools" / "release")]
import folders  # noqa: E402
from build import CORE_FLAGS, NAMES, SDK, SOURCES, parts, source  # noqa: E402  (new core files are picked up from the Windows build's list)
from build_linux import WINDOWS_ONLY, POSIX  # noqa: E402

SRC = HERE / "src"
OUT = HERE / "build" / "plugin"
BACKEND = "backend_plugin.c"
# the plugin's own parts: its seat client (no launcher running), the camera, the friend room, the overlay trigger
PLUGIN_ONLY = ["seatapi.c", "seatd.c", "camera.c", "camcodec.c", "camlib.c", "chatroom.c", "roomnet.c", "overlay.c"]
# ghost data: the console's TLS service for the game's HTTP client (nnssl.c) and the log of its transfers (ghost.c)
PLUGIN_ONLY = PLUGIN_ONLY + ["nnssl.c", "ghost.c"]
WIN_PLAT = ["plat_win.c", "plat_net_win.c", "plat_http_win.c", "plat_tls_win.c", "plat_tls_name.c"]
POSIX_HTTP = ["plat_http_posix.c", "plat_tls_posix.c"]
# the exports: the plugin API's entry, the "ui" extension's (mkw_ui.h; the start screen looks for its name in the
# file before it loads the library), and the classic start screen's options page (mkw_plugin.h; src/ui/mod_page.c)
VERSION_SCRIPT = "{ global: mkw_plugin_init; mkw_ui_init; mkw_mod_page; local: *; };\n"
# the native UI: the online core (no plugin API in it) and the registrations through the "ui" extension
NATIVE_UI = ["online/core.c", "ui/ui.c", "ui/pages.c"]
# M1, the account: Infinity through its SDK (online/net.c), a server's own accounts (online/own.c), Options > Account with
# the server's list in its Advanced part (its hero banner: ui/account_hero.c) and the account's lines for the other pages
# (ui/account_text.c)
NATIVE_UI = NATIVE_UI + ["online/net.c", "online/own.c", "online/shared.c", "ui/page_account.c", "ui/account_hero.c", "ui/account_text.c", "ui/discord_link.c"]
# the SDK's parts, beside its library: Infinity's account page, the updates, the bug report (infinity-sdk/parts)
SDK_PARTS = [s for part in ("page", "update", "report") for s in parts.PARTS[part]]
NATIVE_UI = NATIVE_UI + SDK_PARTS
# what those sources call outside themselves, for the host tests that link them alone (the library has all of it):
# the seat client and the target's HTTP
NATIVE_UI_NEEDS = ["seatapi.c"]
SDK_WIN = parts.SYSTEM["windows"]["sources"] + parts.SYSTEM["windows"]["http"]
SDK_POSIX = parts.SYSTEM["linux"]["sources"] + parts.SYSTEM["linux"]["http"]
NATIVE_UI_NEEDS_WIN = ["plat_win.c", "plat_http_win.c"] + SDK_WIN
NATIVE_UI_NEEDS_POSIX = ["plat_posix.c", "plat_http_posix.c"] + SDK_POSIX
NATIVE_UI_LIBS_WIN = ["-lwinhttp"]
NATIVE_UI_LIBS_POSIX = ["-lpthread", "-ldl"]
# The mod's data folder and the one-time removal of what the retired Nextendo provider left there (online/datadir.c, which
# names its files with the SHA-256 of the SDK's updater) and the PNG decoder of the pictures (ui/stbi.c). They call
# sockets and plat.h's secrets and random bytes (plat_secret_*.c: the data protection API on Windows, crypt32).
NATIVE_UI = NATIVE_UI + ["online/datadir.c", "updater/upd_crypto.c", "ui/stbi.c"]
NATIVE_UI_NEEDS_WIN = NATIVE_UI_NEEDS_WIN + ["plat_net_win.c", "plat_secret_win.c"]
NATIVE_UI_NEEDS_POSIX = NATIVE_UI_NEEDS_POSIX + ["plat_net_posix.c", "plat_secret_posix.c"]
NATIVE_UI_LIBS_WIN = NATIVE_UI_LIBS_WIN + ["-lws2_32", "-lcrypt32"]
# M4, friends on MKWMP servers: the presence and the long poll (online/friendsvc.c), the notifications' rules
# (online/friendwatch.c), the page "friends" with its home items and Options > Notifications
# (ui/page_friends.c). M5, the overlay's tab "online": seat and queue, the hacks card, on Account
# (ui/page_online.c).
NATIVE_UI = NATIVE_UI + ["online/friendwatch.c", "online/friendsvc.c", "ui/page_friends.c", "ui/discord_avatar.c", "ui/page_online.c"]
# M6, the lobby and reports: the current lobby in memory (online/lobby.c), Report Abuse (online/report.c), and their
# pages: Online > Current Lobby and "player" (ui/page_lobby.c, which rosterhook.c and achook.c feed in native mode),
# "report" (ui/page_report.c); the start's removal of the race history 2.0.11 and older kept (online/races_cleanup.c)
NATIVE_UI = NATIVE_UI + ["online/lobby.c", "online/report.c", "online/races_cleanup.c", "ui/page_lobby.c",
                         "ui/page_report.c"]
# M7, voice and camera: the voice library's device lists, tests, room and mutes (online/voicedev.c), Options > Voice &
# Camera and Online > Voice (ui/page_voice.c), the camera test page (ui/page_camera_test.c) and the canvases' shared
# rectangles (ui/canvas.c). They call the camera library's loader (camlib.c), the log and the name hash.
NATIVE_UI = NATIVE_UI + ["online/voicedev.c", "ui/canvas.c", "ui/page_voice.c", "ui/page_camera_test.c"]
NATIVE_UI_NEEDS = NATIVE_UI_NEEDS + ["camlib.c", "log.c", "uuid5.c"]
# M11, updates: Options > About with the update card (ui/page_about.c), over the SDK's part
NATIVE_UI = NATIVE_UI + ["ui/page_about.c"]
# Options > Anti-cheat: the switch of the real-time cheat checks (ui/page_anticheat.c; achook.c reads it)
NATIVE_UI = NATIVE_UI + ["ui/page_anticheat.c"]
# Options > What's New: CHANGELOG.md (put in the mod's folder by --package), a card per release (ui/page_whatsnew.c)
NATIVE_UI = NATIVE_UI + ["ui/page_whatsnew.c"]
# the Discord invitation, once per player from the overlay's tab Online, with the banner from assets/ (ui/page_community.c)
NATIVE_UI = NATIVE_UI + ["ui/page_community.c"]
ASSETS = HERE / "assets"
# the mod's own RomFS files (tools/vote/make_random_card.py writes them): --package ships them as romfs/
ROMFS = HERE / "romfs"
# Options > Support: Found a Bug? (the logs as a zip: the SDK's part), Debug Mode, Performance log (mkw.ini lines:
# online/perflog.c); plat_files_*.c: folders
NATIVE_UI = NATIVE_UI + ["ui/page_support.c", "ui/clean.c", "online/perflog.c"]
NATIVE_UI_NEEDS_WIN = NATIVE_UI_NEEDS_WIN + ["plat_files_win.c"]
NATIVE_UI_NEEDS_POSIX = NATIVE_UI_NEEDS_POSIX + ["plat_files_posix.c"]
WIN_PLAT = WIN_PLAT + ["plat_files_win.c"]
# "Your PC can't keep up": the game clock (plugin API 7) watched in online races (pace.c the measure, ui/pacewatch.c
# the thread and the toast)
NATIVE_UI = NATIVE_UI + ["pace.c", "ui/pacewatch.c"]
# "No answer to the network check": one log line per NAT check, a toast when it got no reply (natcheck.c, in the core,
# counts on the game's threads; ui/natwatch.c is the thread that reports)
NATIVE_UI = NATIVE_UI + ["ui/natwatch.c"]
NATIVE_UI_NEEDS = NATIVE_UI_NEEDS + ["natcheck.c"]
POSIX_HTTP = POSIX_HTTP + ["plat_files_posix.c"]
# M9, the texts in the menu language: ui/strings.c asks the runtime, which reads the mod's catalogs (i18n/<lang>.json,
# written by tools/i18n/mod_catalog.py, copied into the mod's folder by --package). No translation is compiled in.
STRINGS = ["ui/strings.c"]
I18N = HERE / "i18n"
NATIVE_UI = NATIVE_UI + STRINGS
# Infinity's library from the SDK's source: Rust's target (Linux: the glibc of older distributions), and the file in the
# mod's folder. Not in plugin/: the runtime loads whatever is in there as a plugin.
LIBRARY = {"windows": ("x86_64-pc-windows-msvc", "infinity.dll"), "linux": ("x86_64-unknown-linux-gnu.2.31", "libinfinity.so")}
CARGO = HERE.parent.parent / "rust" / "target"   # the repository's one build folder, the server's too
WIN_PLAT = WIN_PLAT + ["plat_secret_win.c"] + SDK_WIN
POSIX_HTTP = POSIX_HTTP + ["plat_secret_posix.c"] + SDK_POSIX
# the controller under Wine / Proton (XInput asked at load; a no-op elsewhere, so in both builds)
PLUGIN_ONLY = PLUGIN_ONLY + ["winepad.c"]
# the game's codes (Room ID) on the overlay's keyboard: nn::swkbd::ShowKeyboard (swkbdhook.c)
PLUGIN_ONLY = PLUGIN_ONLY + ["swkbdhook.c"]
PLUGIN_ONLY = PLUGIN_ONLY + NATIVE_UI
# the classic start screen's Options page: where the options are, in the mod's catalogs' words (#46)
PLUGIN_ONLY = PLUGIN_ONLY + ["ui/mod_page.c"]
# the player's Discord status through the Infinity SDK: the texts from the hooks' feed (presence.c, over the core's
# presence_feed.c) and the course names (presence_courses.c, generated by tools/presence/gen_courses.py)
PLUGIN_ONLY = PLUGIN_ONLY + ["presence.c", "presence_courses.c"]
# the in-game overlay (src/ingame.h): its C part (the embedded fonts), its C++ parts, and the mod's own Dear ImGui
INGAME = SRC / "ingame"
IMGUI = HERE / "third_party" / "imgui"
INGAME_C = ["ingame/fonts.c"]
INGAME_CPP = ["core.cpp", "kit.cpp", "page.cpp", "toasts_exact.cpp", "toasts_basic.cpp"]
IMGUI_CPP = ["imgui.cpp", "imgui_draw.cpp", "imgui_tables.cpp", "imgui_widgets.cpp"]
CXX = ["-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti", "-fvisibility=hidden",
       '-DIMGUI_USER_CONFIG="imconfig_mkwmp.h"', f"-I{INGAME}", f"-I{IMGUI}"]
WARN = ["-Wall", "-Wextra", "-Werror"]
EMBED = "-Wno-c23-extensions"   # fonts.c: #embed, in every C mode of zig's clang


def run(cmd, env=None):
    print("+", " ".join(cmd), flush=True)
    r = subprocess.run(cmd, env=env)
    if r.returncode != 0:
        sys.exit(r.returncode)


def test_env(folder, **more):
    """The environment of a test of the mod: no proxy for the loopback, and MKWMP_DATA_DIR in `folder` (a temporary
    one), so nothing a test starts reads or writes the user's own data folder (%LOCALAPPDATA%\\mkwmp,
    ~/.local/share/mkwmp). The player's Infinity account neither: INFINITY_ACCOUNTS_DIR is there too, and the network's
    addresses are ones nobody answers at. *_NO_BROWSER: a link a test opens never reaches the player's browser."""
    folder = pathlib.Path(folder)
    config, nowhere = str(folder / "env-config"), "http://127.0.0.1:9"
    env = {k: v for k, v in _os.environ.items() if not k.startswith(("MKWMP_", "INFINITY_"))}
    return dict(env, NO_PROXY="127.0.0.1", no_proxy="127.0.0.1", MKWMP_NO_BROWSER="1", INFINITY_NO_BROWSER="1",
                MKWMP_DATA_DIR=str(folder / "env-data"), APPDATA=config, XDG_CONFIG_HOME=config, MKWMP_UPDATE_API=nowhere,
                INFINITY_ACCOUNTS_DIR=str(folder / "env-accounts"), INFINITY_IDENTITY=nowhere, INFINITY_BEHOLDER=nowhere,
                INFINITY_RECORDS=nowhere, **more)


def ui_program(zig, windows, target, out_dir, name, more=()):
    """tests/<name>.c for the host with the native UI's sources, the plat files they call and the fake "ui" extension:
    they must need nothing else of the mod (no plugin API, no log), but what `more` names."""
    exe = out_dir / (name + (".exe" if windows else ""))
    run([zig, "cc", "-target", target, "-O1", "-Wall", "-Wextra", "-Werror", *CORE_FLAGS, "-o", str(exe),
         str(HERE / "tests" / (name + ".c")), str(HERE / "tests" / "fake_ui.c")]
        + [source(s) for s in NATIVE_UI + NATIVE_UI_NEEDS + (NATIVE_UI_NEEDS_WIN if windows else NATIVE_UI_NEEDS_POSIX)]
        + [str(HERE / "tests" / s) if s.startswith("stub_") else source(s) for s in more]
        + (NATIVE_UI_LIBS_WIN if windows else NATIVE_UI_LIBS_POSIX))
    return exe


# what takes the seat in the game (seatd.c), beside the native UI's sources
SEAT = ["seatd.c", "seat.c", "config.c", "launcher.c", "notify.c", "presence_feed.c", "stub_rtapi.c", "stub_diag.c"]


def with_server(script, args, test):
    """tests/<script> run with a file for its port, and test(its address) meanwhile."""
    import tempfile
    import time
    with tempfile.TemporaryDirectory() as tmp:
        portfile = pathlib.Path(tmp) / "port"
        server = subprocess.Popen([sys.executable, "-I", str(HERE / "tests" / script), *args, str(portfile)])
        try:
            for _ in range(200):
                if portfile.exists() and portfile.read_text():
                    break
                time.sleep(0.05)
            else:
                sys.exit(f"build_plugin.py: tests/{script} did not start")
            test(f"http://127.0.0.1:{portfile.read_text()}")
        finally:
            server.kill()
            server.wait()


def ingame_objects(zig, target, out_dir):
    """The in-game overlay's C++ as objects for `target`, compiled side by side (zig caches each)."""
    from concurrent.futures import ThreadPoolExecutor
    obj = out_dir / "obj"
    obj.mkdir(parents=True, exist_ok=True)
    pic = ["-fPIC"] if "linux" in target else []
    jobs = []
    for folder, names, warn in ((IMGUI, IMGUI_CPP, []), (INGAME, INGAME_CPP, WARN)):
        for name in names:
            out = obj / (pathlib.Path(name).stem + ".o")
            jobs.append((out, [zig, "c++", "-target", target, "-c"] + CXX + pic + warn + ["-o", str(out), str(folder / name)]))

    def compile_one(job):
        print("+", " ".join(job[1]), flush=True)
        return subprocess.run(job[1]).returncode

    with ThreadPoolExecutor(max_workers=4) as pool:
        codes = list(pool.map(compile_one, jobs))
    if any(codes):
        sys.exit(next(c for c in codes if c))
    return [str(out) for out, _ in jobs]


def core():
    missing = WINDOWS_ONLY - set(SOURCES)
    if missing:
        sys.exit(f"build_plugin.py: WINDOWS_ONLY names files build.py no longer has: {sorted(missing)}")
    return [s for s in SOURCES if s not in WINDOWS_ONLY]


def build_linux(zig, version):
    out_dir = OUT / "linux"
    out_dir.mkdir(parents=True, exist_ok=True)
    script = out_dir / "mkwmp.map"
    script.write_text(VERSION_SCRIPT)
    out = out_dir / "mkwmp.so"
    objects = ingame_objects(zig, "x86_64-linux-gnu", out_dir)
    run([zig, "cc", "-target", "x86_64-linux-gnu", "-shared", "-fPIC", "-fvisibility=hidden", "-O2",
         "-Wall", "-Wextra", "-Werror", EMBED, *CORE_FLAGS, f'-DMKWMP_VERSION="{version}"',
         "-Wl,--no-undefined", "-Wl,--strip-debug", f"-Wl,--version-script={script}", "-o", str(out)]
        + [source(s) for s in core() + POSIX + POSIX_HTTP + PLUGIN_ONLY + INGAME_C + [BACKEND]] + objects
        + ["-lc++", "-lpthread", "-ldl"])
    print("built", out, out.stat().st_size, "bytes", flush=True)
    return out


def build_windows(zig, version):
    out_dir = OUT / "windows"
    out_dir.mkdir(parents=True, exist_ok=True)
    out = out_dir / "mkwmp.dll"
    objects = ingame_objects(zig, "x86_64-windows-gnu", out_dir)
    # only __declspec(dllexport) symbols are exported (mkw_plugin_init, mkw_ui_init, mkw_mod_page), no import library is needed
    run([zig, "cc", "-target", "x86_64-windows-gnu", "-shared", "-O2",
         "-Wall", "-Wextra", "-Werror", EMBED, *CORE_FLAGS, f'-DMKWMP_VERSION="{version}"', "-o", str(out)]
        + [source(s) for s in core() + WIN_PLAT + PLUGIN_ONLY + INGAME_C + [BACKEND]] + objects
        + ["-lc++", "-lws2_32", "-lwinhttp", "-lsecur32", "-lcrypt32"])
    print("built", out, out.stat().st_size, "bytes", flush=True)
    return out


def test_ingame(zig):
    """tests/test_ingame.cpp for the host: the in-game overlay against a fake plugin API 5 and a stub launcher."""
    windows = platform.system() == "Windows"
    if not windows and (platform.system() != "Linux" or platform.machine() not in ("x86_64", "AMD64")):
        sys.exit("build_plugin.py --test-ingame: needs a Windows or an x86_64 Linux host")
    target = "x86_64-windows-gnu" if windows else "x86_64-linux-gnu"
    out_dir = OUT / "test-ingame"
    objects = ingame_objects(zig, target, out_dir)
    test_obj = out_dir / "obj" / "test_ingame.o"
    run([zig, "c++", "-target", target, "-c"] + CXX + WARN + ["-o", str(test_obj), str(HERE / "tests" / "test_ingame.cpp")])
    exe = out_dir / ("test_ingame.exe" if windows else "test_ingame")
    run([zig, "cc", "-target", target, "-O1", EMBED, "-o", str(exe), source(INGAME_C[0]), str(test_obj)] + objects
        + ["-lc++"] + ([] if windows else ["-lpthread"]))
    run([str(exe), str(HERE / "tests" / "data")])


def test_ui(zig, lib):
    """tests/test_ui_core.c for the host: mode choice, online core and registrations against the fake "ui" extension,
    then the plugin library's own mkw_ui_init (lib: the host's mkwmp.dll / mkwmp.so)."""
    import tempfile
    windows = platform.system() == "Windows"
    if not windows and (platform.system() != "Linux" or platform.machine() not in ("x86_64", "AMD64")):
        sys.exit("build_plugin.py --test-ui: needs a Windows or an x86_64 Linux host")
    target = "x86_64-windows-gnu" if windows else "x86_64-linux-gnu"
    out_dir = OUT / "test-ui"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = ui_program(zig, windows, target, out_dir, "test_ui_core")
    with tempfile.TemporaryDirectory() as tmp:
        mod_dir = pathlib.Path(tmp) / "mod"
        mod_dir.mkdir()
        run([str(exe), str(lib), str(mod_dir)], env=test_env(tmp))
    test_friends_online(zig, windows, target, out_dir)
    test_voice_page(zig, windows, target, out_dir)
    test_support(zig, windows, target, out_dir)
    test_strings(zig, windows, target, out_dir)
    test_presence(zig, windows, target, out_dir)


def test_presence(zig, windows, target, out_dir):
    """tests/test_presence.c for the host: the Discord status's feed, course names and texts of every phase (presence.c,
    presence_feed.c, presence_courses.c), in English."""
    exe = ui_program(zig, windows, target, out_dir, "test_presence", ["presence.c", "presence_feed.c", "presence_courses.c"])
    run([str(exe)])


def test_support(zig, windows, target, out_dir):
    """tests/test_support.c for the host: the bug report (ui/page_support.c) of a folder with an older version's logs, whose
    zip is read here: every log is in it, and no player's address, crash dump or PIN."""
    import tempfile
    import zipfile
    exe = ui_program(zig, windows, target, out_dir, "test_support")
    with tempfile.TemporaryDirectory() as tmp:
        report = pathlib.Path(tmp) / "report"
        report.mkdir()
        run([str(exe), str(pathlib.Path(tmp) / "work")], env=test_env(tmp, MKWMP_REPORT_DIR=str(report)))
        with zipfile.ZipFile(next(report.glob("*.zip"))) as z:
            files = {n: z.read(n) for n in z.namelist()}
    want = {"report.txt", "index.txt", "mkwmp.log", "mkw-recomp/mkw.log", "mkw-recomp/mkw.1.log", "crash/mkwmp-crash.log", "perf/run.prof.f12"}
    leaks = [(n, a) for n, data in files.items() for a in (b"203.0.113", b"198.51.100", b"192.0.2", b"play.example", b"333333") if a in data]
    kept = [(b"mkwmp 2.0.21 ===\r\nPia UDP peer <address>:50312 redirected", "mkwmp.log"), (b"beholder.infinitymp.dev: 200", "mkw-recomp/mkw.log"),
            (b" (cut)\nthe end", "mkw-recomp/mkw.1.log"), (b"Account: <address>:7000", "report.txt")]
    if set(files) != want or leaks or any(text not in files[n] for text, n in kept) or not files["mkw-recomp/mkw.1.log"].endswith(b"the end"):
        sys.exit(f"build_plugin.py: the bug report has {sorted(files)}, with {leaks}; report.txt: {files.get('report.txt')!r}")


def test_strings(zig, windows, target, out_dir):
    """tests/test_strings.c for the host (M9): the mod's keys through the runtime's catalogs for mods (the fake "ui"
    extension reads native/probe/i18n as the runtime reads mods/mkwmp/i18n): the chain of languages, formats, texts
    that do not fit, the page table copies, real pages and titles in English, pt-BR and ja, and a runtime from before
    the catalogs (English). Also tools/i18n/mod_catalog.py --check (the catalogs are complete and not stale) and
    tests/test_i18n.py (their rules)."""
    import tempfile
    run([sys.executable, "-I", str(HERE.parent.parent / "tools" / "i18n" / "mod_catalog.py"), "--check"])
    run([sys.executable, "-I", str(HERE / "tests" / "test_i18n.py")])
    exe = ui_program(zig, windows, target, out_dir, "test_strings")
    with tempfile.TemporaryDirectory() as tmp:
        bad = pathlib.Path(tmp) / "catalogs"
        bad.mkdir()
        run([str(exe), str(I18N), str(bad)], env=test_env(tmp))


def test_voice_page(zig, windows, target, out_dir):
    """tests/test_voice_page.c for the host (M7): Options > Voice & Camera, Online > Voice and the camera test page
    (ui/page_voice.c, ui/page_camera_test.c, online/voicedev.c, camlib.c) against the fake "ui" extension and a fake
    voice library and camera library. With the voice library that native/voice built, its first ABI and its device
    tests are checked through the mod's own loader too. Every file is under a temporary folder."""
    import tempfile
    exe = ui_program(zig, windows, target, out_dir, "test_voice_page")
    voice_dir = VOICE if windows else VOICE / "linux"
    voice_lib = voice_dir / ("mkwmp-voice.dll" if windows else "libmkwmp-voice.so")
    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp) / "work"
        mod_dir = pathlib.Path(tmp) / "mod"
        work.mkdir()
        mod_dir.mkdir()
        cmd = [str(exe), str(work), str(mod_dir)] + ([str(voice_dir)] if voice_lib.exists() else [])
        run(cmd, env=test_env(tmp))


def test_friends_online(zig, windows, target, out_dir):
    """tests/test_own.c (M1: online/own.c, the settings of the versions before 2.1.0, Options > Account),
    tests/test_friendsvc.c (M4: online/friendwatch.c, online/friendsvc.c, ui/page_friends.c), tests/test_page_online.c
    (M5: ui/page_online.c) and tests/test_lobby.c for the host, each against the fake "ui" extension and a fake seat
    server of its own on 127.0.0.1 (tests/fake_seat.py, with its long poll): a server with accounts of its own, and no
    Infinity library. tests/test_seatd.c too, the seat in the game, and tests/test_natcheck.c without a server. Every file
    is under a temporary folder."""
    import tempfile
    nat = out_dir / ("test_natcheck" + (".exe" if windows else ""))
    run([zig, "cc", "-target", target, "-O1", "-Wall", "-Wextra", "-Werror", *CORE_FLAGS, "-o", str(nat),
         str(HERE / "tests" / "test_natcheck.c"), source("natcheck.c")] + ([] if windows else ["-lpthread"]))
    run([str(nat)])
    for name in ("test_own", "test_friendsvc", "test_page_online", "test_lobby", "test_seatd"):
        exe = ui_program(zig, windows, target, out_dir, name, SEAT if name == "test_seatd" else ())
        with tempfile.TemporaryDirectory() as tmp:
            work = pathlib.Path(tmp) / "work"
            work.mkdir()
            with_server("fake_seat.py", [], lambda at: run([str(exe), at, str(work)], env=test_env(work)))


def test_online(zig):
    """Players with Infinity's real library on this repository's own server, with a whole Infinity on this computer
    (tests/online.py, tests/test_net.c, infinity-sdk's infinity-dev): the ones who sign in, those of 2.0.21, friends and
    invitations, bans, the ports a server names. It builds the library, infinity-dev and the server with cargo.
    MKWMP_TEST_DEV: another program in infinity-dev's place, whose ports are MKWMP_TEST_PORT and the three after it."""
    windows = platform.system() == "Windows"
    target = "windows" if windows else "linux"
    out_dir = OUT / "test-ui"
    out_dir.mkdir(parents=True, exist_ok=True)
    exe = ui_program(zig, windows, "x86_64-windows-gnu" if windows else "x86_64-linux-gnu", out_dir, "test_net", SEAT)
    library = build_library(zig, target)
    ext = ".exe" if windows else ""
    dev = _os.environ.get("MKWMP_TEST_DEV")
    for cwd, package in ([] if dev else [(SDK, "infinity-dev")]) + [(CARGO.parent, "mkwmp")]:
        cmd = ["cargo", "build", "--release", "--locked", "-p", package, "--target-dir", str(CARGO)]
        print("+", " ".join(cmd), flush=True)
        if subprocess.run(cmd, cwd=cwd).returncode:
            sys.exit(1)
    run([sys.executable, "-I", str(HERE / "tests" / "online.py"), str(exe), str(library), str(CARGO / "release" / f"server{ext}"),
         dev or str(CARGO / "release" / f"infinity-dev{ext}"), _os.environ.get("MKWMP_TEST_PORT", "7461")])


def test(zig, so):
    if platform.system() != "Linux" or platform.machine() not in ("x86_64", "AMD64"):
        sys.exit("build_plugin.py --test: runs the x86_64 Linux .so, so it needs an x86_64 Linux host")
    exe = OUT / "linux" / "test_plugin"
    run([zig, "cc", "-target", "x86_64-linux-gnu", "-O1", "-Wall", "-Wextra", "-Werror", *CORE_FLAGS, "-o", str(exe),
         str(HERE / "tests" / "test_plugin.c"), str(HERE / "tests" / "fake_ui.c"), "-ldl", "-lpthread"])
    # the plugin's own sign-in (the launcher's settings) against a fake seat server (tests/fake_seat.py, plain HTTP)
    import os
    import tempfile
    import time
    with tempfile.TemporaryDirectory() as tmp:
        portfile = pathlib.Path(tmp) / "port"
        server = subprocess.Popen([sys.executable, "-I", str(HERE / "tests" / "fake_seat.py"), str(portfile)])
        try:
            for _ in range(100):
                if portfile.exists() and portfile.read_text():
                    break
                time.sleep(0.05)
            env = test_env(tmp, MKWMP_TEST_SERVER=f"http://127.0.0.1:{portfile.read_text()}")
            print("+", exe, so, flush=True)
            r = subprocess.run([str(exe), str(so), str(SRC / "npln.c")], env=env)
            if r.returncode:
                sys.exit(r.returncode)
            # the GameChat camera's gate: plugin API 3 + game 1.8.0 or 1.9.0 registers it, anything else leaves it off
            cam = OUT / "linux" / "test_plugin_camera"
            run([zig, "cc", "-target", "x86_64-linux-gnu", "-O1", "-Wall", "-Wextra", "-Werror", *CORE_FLAGS, "-o", str(cam),
                 str(HERE / "tests" / "test_plugin_camera.c"), "-ldl"])
            for mode in ("v3", "v2", "game100"):
                mod_dir = pathlib.Path(tmp) / f"camera-{mode}"
                mod_dir.mkdir()
                run([str(cam), str(so), str(mod_dir), mode], env=env)
        finally:
            server.kill()


VOICE = HERE.parent / "voice" / "build"
CAMERA = HERE.parent / "camera" / "build"


def package(version):
    import json
    import zipfile
    root = OUT / "mod"
    mod = root / "mkwmp"
    if mod.exists():
        shutil.rmtree(mod)
    (mod / "plugin").mkdir(parents=True)
    libs = [(OUT / "windows" / "mkwmp.dll", mod / "plugin" / "mkwmp.dll"),
            (OUT / "linux" / "mkwmp.so", mod / "plugin" / "mkwmp.so"),
            (VOICE / "mkwmp-voice.dll", mod / "mkwmp-voice.dll"),
            (VOICE / "linux" / "libmkwmp-voice.so", mod / "libmkwmp-voice.so"),
            (CAMERA / "mkwmp-camera.dll", mod / "mkwmp-camera.dll"),
            (CAMERA / "linux" / "libmkwmp-camera.so", mod / "libmkwmp-camera.so")]
    for src, dst in libs:
        if src.exists():
            shutil.copy2(src, dst)
            print("package:", dst.relative_to(root), flush=True)
    if not any((mod / "plugin").iterdir()):
        sys.exit("build_plugin.py --package: no plugin library was built")
    package_catalogs(root, mod)
    # Options > What's New reads it from the mod's folder (ui/page_whatsnew.c); LF only, as the repository's text
    changelog = HERE.parent.parent / "CHANGELOG.md"
    (mod / "CHANGELOG.md").write_bytes(changelog.read_bytes().replace(b"\r\n", b"\n"))
    print("package:", (mod / "CHANGELOG.md").relative_to(root), flush=True)
    repo = HERE.parent.parent
    for name in ("LICENSE", "NOTICE.md"):
        (mod / name).write_bytes((repo / name).read_bytes().replace(b"\r\n", b"\n"))
    shutil.copytree(repo / "tools" / "release" / "licenses", mod / "licenses")
    print("package: LICENSE, NOTICE.md, licenses/", flush=True)
    package_infinity(root, mod)
    # the pictures the pages read from the mod's folder (ui/page_community.c: assets/community-*.{jpg,png})
    shutil.copytree(ASSETS, mod / "assets")
    print("package:", (mod / "assets").relative_to(root), flush=True)
    # the files the mod adds to the game's RomFS, which the runtime loads at start from the mod's romfs/manifest.tsv:
    # the vote button's Random card with "Classic Track" (tools/vote/make_random_card.py; coursevote.c asks for it)
    shutil.copytree(ROMFS, mod / "romfs")
    print("package:", (mod / "romfs").relative_to(root), flush=True)
    meta = {"title": "MKWRecompMP", "version": version, "has_plugin": True}
    (mod / "mod.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    folders.refuse("package", ((f.relative_to(root).as_posix(), f.read_bytes()) for f in sorted(mod.rglob("*")) if f.is_file()))
    z = OUT / "mkwmp-mod.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as out:
        for f in sorted(mod.rglob("*")):
            if f.is_file():
                # the Unix modes are set here: a zip made on Windows says 0666 for every file, which unzip on Linux
                # keeps (the libraries writable by everyone, seen on a Deck) and leaves the updater's script without x
                info = zipfile.ZipInfo.from_file(f, f.relative_to(root).as_posix())
                info.create_system, info.compress_type = 3, zipfile.ZIP_DEFLATED
                runs = f.suffix in (".sh", ".so") or f.name == "mkwmp-updater"
                info.external_attr = (0o100755 if runs else 0o100644) << 16
                out.writestr(info, f.read_bytes())
    print("packaged", z, z.stat().st_size, "bytes", flush=True)


def package_catalogs(root, mod):
    """The mod's texts, where the runtime reads them: mods/mkwmp/i18n/<lang>.json, one per menu language the mod has
    (i18n/en.json and the launcher's languages under the runtime's codes; map.json and src/ are the generator's)."""
    sys.path.insert(0, str(HERE.parent.parent / "tools" / "i18n"))
    import mod_catalog
    names = sorted(n for n in mod_catalog.generated_names() if n.endswith(".json"))
    missing = [n for n in names if not (I18N / n).exists()]
    if missing:
        sys.exit("build_plugin.py --package: no i18n/" + ", ".join(missing) + " (run tools/i18n/mod_catalog.py)")
    (mod / "i18n").mkdir()
    for n in names:
        shutil.copy2(I18N / n, mod / "i18n" / n)
    print("package:", (mod / "i18n").relative_to(root), len(names), "catalogs", flush=True)


RUNTIME_PIN = HERE / "runtime.pin"


def build_updater(zig, target):
    """The mod's updater as it ships, a program of its own in the mod's folder (infinity-sdk/parts/updater), with the
    release key only: build/plugin/windows/mkwmp-updater.exe (of the window subsystem: no console flashes when the mod
    starts it), build/plugin/linux/mkwmp-updater (static). The Windows one carries updater/mkwmp-updater.manifest
    (asInvoker): without it, UAC's installer detection takes a program named "updater" for an installer and refuses to
    start it unelevated, so "Update and restart" could not start it (#44). Not under assets/, which is packaged whole."""
    triple, ext, link = parts.UPDATER_TARGETS[target]
    out = OUT / target / f"mkwmp-updater{ext}"
    out.parent.mkdir(parents=True, exist_ok=True)
    resources = [HERE / "updater" / "mkwmp-updater.rc"] if target == "windows" else []
    run([str(c) for c in [*parts.updater_command(zig, out, triple, link, NAMES), *resources]])
    if resources and b'requestedExecutionLevel level="asInvoker"' not in out.read_bytes():
        sys.exit(f"build_plugin.py: {out} was built without its manifest (updater/mkwmp-updater.rc)")
    print("built", out, out.stat().st_size, "bytes", flush=True)
    return out


def build_library(zig, target):
    """Infinity's library from the SDK's source, into the repository's one build folder of Rust. Returns the file."""
    triple, name = LIBRARY[target]
    import json
    # --config adds to the SDK's own flags (.cargo/config.toml: infinity.dll needs no Visual C++ runtime); RUSTFLAGS would
    # replace them
    plain = triple.removesuffix(".2.31")
    cmd = ["cargo", "zigbuild" if target == "linux" else "build", "--release", "--locked", "-p", "infinity", "--target", triple,
           "--target-dir", str(CARGO), "--config", f"target.{plain}.rustflags={json.dumps(folders.rust())}"]
    print("+", " ".join(cmd), flush=True)
    r = subprocess.run(cmd, cwd=SDK, env=dict(_os.environ, CARGO_ZIGBUILD_ZIG_PATH=str(zig)))   # in its folder: .cargo/config.toml
    if r.returncode:
        sys.exit(r.returncode)
    return CARGO / plain / "release" / name


def package_infinity(root, mod):
    """What the mod has of the Infinity SDK as files of their own: the library and the updater of each system that was
    built, the updater's script on Linux, and the licenses of all that is in them."""
    for target, (triple, name) in LIBRARY.items():
        if not (OUT / target / ("mkwmp.dll" if target == "windows" else "mkwmp.so")).exists():
            continue
        updater = "mkwmp-updater" + parts.UPDATER_TARGETS[target][1]
        for src, dst in ((CARGO / triple.removesuffix(".2.31") / "release" / name, name), (OUT / target / updater, updater)):
            shutil.copy2(src, mod / dst)
            print("package:", (mod / dst).relative_to(root), flush=True)
    if (mod / "mkwmp-updater").exists():
        script = (SDK / "parts" / "updater" / "updater.sh").read_bytes().replace(b"\r\n", b"\n")
        (mod / "mkwmp-updater.sh").write_bytes(script)
    library_licenses(mod / "licenses" / "infinity-licenses.txt")


def library_licenses(out):
    """What Infinity's library is made of, with everybody's license texts: into one file beside it."""
    import json
    import re
    crates = {}
    for triple in ("x86_64-pc-windows-msvc", "x86_64-unknown-linux-gnu"):
        said = subprocess.run(["cargo", "metadata", "--locked", "--format-version", "1", "--filter-platform", triple],
                              check=True, cwd=SDK, stdout=subprocess.PIPE).stdout
        meta = json.loads(said)
        packages = {p["id"]: p for p in meta["packages"]}
        nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
        todo = [i for i, p in packages.items() if p["name"] == "infinity"]
        while todo:
            i = todo.pop()
            if i in crates:
                continue
            crates[i] = packages[i]
            todo += [d["pkg"] for d in nodes[i]["deps"] if any(k["kind"] is None for k in d["dep_kinds"])]
    lines, texts = [], {}
    for p in sorted(crates.values(), key=lambda p: (p["name"], p["version"])):
        folder = pathlib.Path(p["manifest_path"]).parent
        files = [f for f in sorted(folder.iterdir()) if f.is_file() and re.match(r"(?i)(licen[cs]e|copying|notice|unlicense)", f.name)]
        if not files and p["source"] is None or "git+" in (p["source"] or ""):   # one of a repository's: its license is at the top
            up = next((d for d in folder.parents if (d / "LICENSE").exists()), None)
            files = files or ([up / "LICENSE"] if up else [])
        named = f"{p['name']} {p['version']}"
        lines.append(f"{named}: {p['license'] or 'see its text'}" + (f", {p['repository']}" if p["repository"] else ""))
        for f in files:
            texts.setdefault(f.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").strip(), []).append(named)
    # and what the mod and its updater take of the SDK in C
    theirs = (SDK / "parts" / "src" / "qrcodegen.c").read_text(encoding="utf-8").replace("\r\n", "\n")
    notice = next(c for c in re.findall(r"/\*(.*?)\*/", theirs, re.S) if "Copyright" in c)
    notice = "\n".join(line.strip().removeprefix("*").strip() for line in notice.strip().splitlines())
    for named, text in (("Infinity SDK, parts", (SDK / "parts" / "LICENSE").read_text(encoding="utf-8").replace("\r\n", "\n").strip()),
                        ("QR Code generator library", notice)):
        texts.setdefault(text, []).append(named)
    said = [f"The mod and its updater have parts of the Infinity SDK (MIT, https://github.com/InfinityMP/infinity-sdk) in them, with the "
            "QR Code generator library (MIT, https://www.nayuki.io/page/qr-code-generator-library).", "",
            "Infinity's library (infinity.dll, libinfinity.so) is built from these:", "", *lines]
    for text, of in texts.items():
        said += ["", "=" * 100, ", ".join(dict.fromkeys(of)), "=" * 100, "", text]
    out.write_text("\n".join(said) + "\n", encoding="utf-8", newline="\n")
    print(f"licenses: {len(crates)} crates, {len(texts)} texts", flush=True)

def test_update(zig, windows, target, out_dir):
    """M11. tests/test_update.c for the host (ui/page_about.c over the SDK's part) against the fake "ui" extension and a
    fake release list on 127.0.0.1 (tests/fake_release.py serve). The part and the updater have tests of their own
    (infinity-sdk/parts/parts.py test). Never GitHub, never a real server; every file under a temporary folder."""
    import tempfile
    exe = ui_program(zig, windows, target, out_dir, "test_update")
    with tempfile.TemporaryDirectory() as tmp:
        work = pathlib.Path(tmp) / "work"
        work.mkdir()
        with_server("fake_release.py", ["serve"], lambda at: run([str(exe), at, str(work)], env=dict(test_env(tmp), MKWMP_UPDATE_API=at)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zig", default=None, help="zig executable (default: zig on PATH)")
    ap.add_argument("--version", default="dev", help="version string logged by the probe (release tag)")
    ap.add_argument("--target", choices=["linux", "windows", "all"], default="all")
    ap.add_argument("--test", action="store_true", help="also build and run tests/test_plugin.c (Linux .so)")
    ap.add_argument("--test-ingame", action="store_true",
                    help="build and run tests/test_ingame.cpp on the host (the in-game overlay; with it alone, "
                         "no library is built)")
    ap.add_argument("--test-ui", action="store_true",
                    help="build and run tests/test_ui_core.c on the host (the native UI's wiring, then the host's "
                         "plugin library; with it alone, only that library is built)")
    ap.add_argument("--test-online", action="store_true",
                    help="build and run tests/online.py on the host: the real Infinity library, a whole Infinity and this "
                         "repository's server on this computer (needs cargo; with it alone, no plugin library is built)")
    ap.add_argument("--package", action="store_true", help="lay out build/plugin/mod/mkwmp/ and zip it")
    args = ap.parse_args()
    zig = args.zig or shutil.which("zig")
    if not zig:
        sys.exit("zig not found (Zig 0.15)")
    so = dll = None
    windows_host = platform.system() == "Windows"
    # only host tests asked for: no library is built but the one --test-ui runs against
    only_host = (args.test_ingame or args.test_ui or args.test_online) and not args.test and not args.package and not any(a.startswith("--target") for a in sys.argv)
    ui_test = args.test_ui or (args.test and platform.system() == "Linux")
    if (not only_host and (args.target in ("linux", "all") or args.test)) or (ui_test and not windows_host):
        so = build_linux(zig, args.version)
    if (not only_host and args.target in ("windows", "all")) or (ui_test and windows_host):
        dll = build_windows(zig, args.version)
    for target, built in (("linux", so), ("windows", dll)):
        if built and not only_host:
            build_updater(zig, target)
            if args.package:
                build_library(zig, target)
    if args.test_ingame or (args.test and platform.system() == "Linux"):
        test_ingame(zig)
    if ui_test:
        test_ui(zig, dll if windows_host else so)
        test_update(zig, windows_host, "x86_64-windows-gnu" if windows_host else "x86_64-linux-gnu", OUT / "test-ui")
    if args.test_online:
        test_online(zig)
    if args.test:
        test(zig, so)
    if args.package:
        package(args.version)


if __name__ == "__main__":
    main()
