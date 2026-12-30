# tests

Tests that need neither the game nor a GPU. They run by hand, on Linux or in WSL; players' installers do not carry them.

Each folder holds the tests of one part of the repo, with the C sources they build next to them:

| Folder | What it checks |
|---|---|
| [translator/](translator/README.md) | The shader translator, the SPIR-V patcher and the recompiler's code patches |
| [launcher/](launcher/README.md) | Where the game is found, and the Mods page's reader |
| [runtime/](runtime/README.md) | Pieces of `runtime/` built alone: audio, controllers, memory caps, settings, menu texts |
| [widescreen/](widescreen/README.md) | Window aspect, FOV and UI fitting |
| [ui/](ui/README.md) | (MKWMP) The native UI's widget kit against golden images, as in anarqz/mkw-recomp |
| [_lib/](_lib/README.md) | Helpers the tests share, on pytest's path |

Usage, in `ps5/port`: `uv run pytest tests` (one worker per core through pytest-xdist; `-n 0` runs them in series)
