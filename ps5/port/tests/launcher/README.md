# tests/launcher

Where the game is found, and the Mods page's reader. The tests of the PC launcher's own tools (setup, Steam, mod importer)
are in mkw-recomp: those tools are not part of this port.

| File | What it is |
|---|---|
| `test_game_dir.py` | Installation selection and persistence, relative paths, UTF-8 length boundaries, trailing whitespace and quotes, environment overrides, settings saved in the chosen folder, library readiness before memory initialization, recovery from failed or invalid saved selections, and log-folder discovery with launcher fallbacks and active log destinations (`t_game_dir.c`, POSIX harness) |
| `test_game_dir_windows.py` | The actual Windows selector compiled with Clang/MinGW, run natively or under Wine: UTF-16 root limits with room for derived filenames, ASCII/BMP/supplementary characters, prepared DLL discovery, rejection before persistence, relative-prefix counting and recovery from invalid saved paths (`t_game_dir.c`; skipped when the toolchain or runner is absent) |
| `probe_build.py` | Not a test: the build of the Windows MinGW probes for the one above, with a 30 s guard per attempt and up to three attempts (the wait for clang sometimes never returns on the 20261116 runner image; each hang goes to stderr) |
| `t_game_dir.c` | The program both `test_game_dir` tests build and run: settings, installation and log-folder discovery with real files and platform stubs; no game, SDL or GPU |
| `test_mod_import_events.py` | The Mods page's reader of the importer's lines: names with spaces, results without a name, errors with and without text |
