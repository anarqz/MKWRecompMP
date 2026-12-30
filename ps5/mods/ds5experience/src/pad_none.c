// SPDX-License-Identifier: GPL-3.0-or-later
// Away from the console (a Linux build of the title, the tests): no DualSense through libScePad, so the mod's pages say
// to connect one and nothing is sent.
#include "pad.h"

int ds5_pad_poll(Ds5Pad *out, void (*log)(const char *fmt, ...)) {
    (void)log;
    Ds5Pad none = {0, 0, -1, -1};
    int changed = out->pad != none.pad || out->ds5 != none.ds5;
    *out = none;
    return changed;
}

int ds5_pad_r2(int mode, int position, int strength) { return (void)mode, (void)position, (void)strength, 1; }

void ds5_pad_release(void) {}
