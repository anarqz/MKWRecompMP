// SPDX-License-Identifier: GPL-3.0-or-later
// No controller speaker off the console: the routes are never asked for, the game's sounds stay where they are.
#include "speaker.h"

int ds5_speaker_start(const MkwPluginApi *api) {
    (void)api;
    return 0;
}

void ds5_speaker_stop(void) {}
