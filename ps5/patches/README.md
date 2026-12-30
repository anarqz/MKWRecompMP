# ps5/patches

Changes to RADV's PS5 layer (`radv_ps5_platform.c`) made while porting the game, kept as a record: the port's comments
point at them. **The build does not apply them**: the driver comes from the toolchain (`ps5/toolchain`). Each one says in its own
comments what failed on the console, with the runs and dates.

| File | What it does |
|---|---|
| `radv-ps5-zero-block-64mib.patch` | A 64 MiB zero block instead of 2 MiB: fewer mappings for the game's large sparse images |
| `radv-ps5-sparse-unbound-reserved.patch` | An unbound sparse range is reserved with nothing mapped, as the console caps mapped memory |
| `radv-ps5-sparse-zerofill-max.patch` | After the one above: small unbound ranges are filled with zeros again, only the large ones are left reserved |
| `radv-ps5-device-memory-pieces.patch` | Device memory made of pieces when no contiguous run is free (`RADV_PS5_UNIT_BACKING=1`) |
