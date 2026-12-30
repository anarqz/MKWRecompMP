# tests/_lib

Helpers the tests share. `pyproject.toml` puts this folder on pytest's path, so a test imports them by name
(`import srccut`) from any folder.

| File | What it is |
|---|---|
| `srccut.py` | Cuts a function or section of `runtime/` out of its real source and builds it alone with a harness and stubs |
| `sass_insn.py` | `ins("IABS", Rd=1, Rb=2)`: SM86 instructions built by hand with the decoder's fields, for the translator's tests (no SASS assembler in the repo) |
| `nupmake.py` | A `.nup` of several titles made by hand, for the tests of its two readers |
