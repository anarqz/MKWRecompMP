// SPDX-License-Identifier: GPL-3.0-or-later
// The item boxes' and the items' sounds on the DualSense's speaker (speaker_ps5.c); speaker_none.c does nothing
// elsewhere. The sounds are the runtime's "audio" routes (port/runtime/plugin/mkw_audio.h), picked by name.
#pragma once
#include "mkw_plugin.h"

// Asks the runtime for the two routes and starts the speaker's thread. mkw_plugin_init only (the routes must exist
// before the game loads a sound). 1 started; 0 not (logged: a runtime without the extension, or no thread).
int ds5_speaker_start(const MkwPluginApi *api);
// The routes go back to the console's output, the thread ends and the speaker's port closes. on_exit.
void ds5_speaker_stop(void);
