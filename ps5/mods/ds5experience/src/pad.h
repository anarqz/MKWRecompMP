// SPDX-License-Identifier: GPL-3.0-or-later
// Player 1's controller on the console (pad_ps5.c, libScePad); pad_none.c answers "no DualSense" elsewhere.
// Called from the mod's worker thread only (plugin.c): no lock of its own.
#pragma once

typedef struct {
    int pad;            // the runtime has opened player 1's controller (a scePad handle exists)
    int ds5;            // it is a DualSense (or a DualSense Edge): the mod's pages and effects are on
    int device_class;   // scePadGetControllerInformation's deviceClass (0 standard), -1 unknown
    int connection;     // its connectionType (0 local), -1 unknown
} Ds5Pad;

// Finds player 1's handle again and reads what controller it is; logs a change once. 1 when *out changed.
int ds5_pad_poll(Ds5Pad *out, void (*log)(const char *fmt, ...));
// The right trigger's effect (triggers.h's mode, position, strength); returns libScePad's result (0 done, < 0 an
// error), 1 when there is no pad to send it to.
int ds5_pad_r2(int mode, int position, int strength);
// Both triggers let go (the game ends, the mod is turned off).
void ds5_pad_release(void);
