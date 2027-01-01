# MKWRecompMP on the PS5

Mario Kart World on a PlayStation 5, online on Infinity's servers with the players on a PC: the same accounts, friends and
rooms. It is a native port of the game with the mod built in, not an emulator.

You need a PS5 that runs homebrew, with [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) and an FTP server (for
example ftpsrv), and **your own copy of the game**, version 1.8.0 or 1.9.0, as a decrypted `.nup` file. There is nothing of the
game here, no keys, and nothing that removes a copy protection.

## Install

1. Download the installer from the [latest release](https://github.com/anarqz/MKWRecompMP/releases/latest) and open it on a PC:
   - **Windows** 10 or 11: `MKWRecompMP-PS5-Setup.exe`
   - **Linux** (64-bit Intel or AMD: Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3.5 or newer): `MKWRecompMP-PS5-Setup.AppImage`. If
     it doesn't open, allow it to run first: right-click > Properties, or `chmod +x MKWRecompMP-PS5-Setup.AppImage`.
2. Type your PS5's IP address. It shows what is on the PS5: whether ShadowMountPlus runs, which version is installed, whether
   your game is there.
3. Choose your `.nup`, or have it copied from the PS5 when it is there already.
   **Just updating?** Press Skip: the game on the PS5 stays as it is, and so do your saves and settings. The build still reads the
   game on your PC; when it is not there, it is copied from the PS5 first.
4. Press Install, and leave it. It builds the package from your game, sends both to the PS5 and has ShadowMountPlus add the title.
   If the game is open on the PS5, it asks you to close it.

To play online: open the menu, **Online > Account**, Sign in, and point your phone's camera at the QR code.

A newer version is installed the same way, in minutes: your game, saves and settings stay.

**Why does my PC build it?** The package has the game's own code in it, translated for the PS5. Nobody may hand that out, so each
player's PC makes it from their own copy. Never share the package you built.

**What it puts on your PC.** The build runs in a small Linux of its own: a 400 MB download, about 9 GB once built.

- On Windows that is WSL's `MKWRecompMP-PS5`. If WSL is off, Windows asks for your permission to turn it on, and may need a restart.
  To take all of it away: `wsl --unregister MKWRecompMP-PS5`, and delete `%LOCALAPPDATA%\MKWRecompMP-PS5`.
- On Linux it is the folder `~/.local/share/MKWRecompMP-PS5`: no root, nothing installed. To take all of it away, delete the folder.

**What it puts on your PS5.** `/data/homebrew/PPSA99180.ffpkg` and the folder `/data/homebrew/PPSA99180/mkwmp/` (your game file,
saves and settings). It deletes nothing of yours: another game file that was there is kept beside it as `.old`.

## If the game runs out of memory

A base PS5 (FW 14.00, game 1.9.0) kept running with these settings and `ps5_swap` (below) where it had closed before; they have
not been tried without the swap. They lower the picture's quality. With the game closed, put them in `/data/homebrew/PPSA99180/mkwmp/mkwmp.ini`, replacing the keys that are already there:

    resolution = 720
    tex_max = 1024
    tex_array_max = 512
    shadow_size = 2048
    gpu_mem_limit = 4608
    vk_tex_pool_block_mib = 64
    img_dedicated_kib = 65536
    sys_free_min_mib = 1536
    ps5_unit_top = 1

- `ps5_unit_top` keeps the game's memory apart from the graphics memory, so the free memory stays in larger pieces. Tried in one
  session of 1-player online races only.
- `ps5_swap = 1` (with `ps5_incomp_park = 1`) moves memory the game has not used for a while to the internal SSD. **It can freeze
  the game:** when the SSD was slow, saves of 60 MB went from under 1 second to 50, the game waited behind them for up to 7.7
  seconds, and an online session ended. Use it only when the game closes without it.

## What is here

| | |
|---|---|
| `installer/` | the installer: `app.py` (the window), `console.py` (the PS5: FTP and ShadowMountPlus), `builder.py` (the build on the PC), `machine.py` (what differs between Windows and Linux), `make.py` (makes the `.exe` and the `.AppImage`), `image/` (makes the ready Linux), `tests/` |
| `build/` | `build.sh`: a `.nup` to `PPSA99180.ffpkg`. `toolchain.sh`: the tools it needs, on a Linux of yours |
| `toolchain/` | the PS5 compiler, libraries and Vulkan driver, and how the title is linked |
| `port/` | the game's port: the recompiler (`recomp/`), the shader translator (`sm86/`, `tools/shaders/`) and what the game runs on (`runtime/`). Its tests: [`port/tests/`](port/tests/README.md) |
| `patches/` | changes to the Vulkan driver made while porting, kept as a record; the build does not apply them ([README](patches/README.md)) |
| `mods/ds5experience/` | DS5Experience, a mod of the PS5's own built into the title: the DualSense's adaptive triggers and speaker, with a tab of its own, **DualSense 5** ([README](mods/ds5experience/README.md)) |
| `sce_sys/`, `mkwmp.ini.ps5` | the title's name and art, and the settings of a first start |

The mod itself is `../native/probe`, the same sources as on a PC (`build_builtin.py` lists them), and Infinity's library is
`../infinity-sdk`, linked in: a console loads no libraries.

## Work on it

On Ubuntu 24.04 as root (WSL is fine), once: `bash ps5/build/toolchain.sh` (about an hour). Then, for every build:

    bash ps5/build/build.sh "/path/to/your game.nup"        # -> /work/out/PPSA99180.ffpkg

The `.ffpkg` needs its UFS2 superblock at 65536: the `makefs` of Debian and Ubuntu writes it at 8192, which the PS5 refuses
(`nmount` "Invalid argument", FW 14.00 and 14.22). `toolchain.sh` and the installer's tools image build makefs with that fixed
(`ps5/build/makefs.sh`), so a fresh `.ffpkg` mounts on FW 14.22. If ShadowMountPlus still cannot mount it on your firmware,
make an exFAT image of the same contents after the build, and put it in `/data/homebrew/` in place of the `.ffpkg`:

    apt-get install exfatprogs exfat-fuse
    bash ps5/build/package-exfat.sh                         # -> /work/out/PPSA99180.exfat

`build.sh` copies the tree to `/work` and makes again only what changed. The installer, on Windows (Python 3.10 or newer; with WSL and podman in it for the `.AppImage`):

    pip install pyinstaller backports.zstd
    python -m unittest discover ps5/installer/tests         # against a stand-in PS5, no console needed
    python ps5/installer/make.py --source                   # what app.py needs to run from the folder
    python ps5/installer/app.py
    python ps5/installer/make.py                            # -> ps5/installer/dist/MKWRecompMP-PS5-Setup.exe and .AppImage

`python ps5/installer/app.py --shots <folder>` takes a picture of each page, and `--go <address> <game.nup>` presses the buttons
by itself; `tests/fake_ps5.py` is a PS5 to try it on. A program that starts the installer may name the game file, or its folder, as
the argument. Releases: `tools/release/README.md`.

## Licence

This folder is under the GNU GPL, version 3 or later (`LICENSE`): the port is a modified version of
[PortWorld-PS5](https://github.com/elmonomalvad0/PortWorld-PS5) by elmonomalvad0, itself built on
[mkw-recomp](https://github.com/adriadam10/mkw-recomp) (MIT). `NOTICE` has everyone whose work is in it. A title built from it
also has the mod, under the GNU AGPL, version 3 or later; section 13 of both licences allows the two together.