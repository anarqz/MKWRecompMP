// SPDX-License-Identifier: MIT
// mkw-recomp's "presence" extension, version 1 (MkwPluginApi.extension("presence", 1)): a plugin that shows its own
// Discord status asks the runtime's plainer one (Settings > General, MKW_DISCORD) to step aside. Written here to the
// layout of mkw-recomp's runtime/plugin/mkw_presence.h (pull request feat/plugin-presence); vendor_headers.py copies
// the runtime's once it is in the fork. A runtime without the extension returns NULL: nothing to do then.
#ifndef MKW_PRESENCE_H
#define MKW_PRESENCE_H

#include <stdint.h>

#define MKW_PRESENCE_VERSION 1
typedef struct MkwPresenceApi {
    uint32_t size;                 // sizeof at its version; only grows at the end
    // The runtime's own Discord status steps aside while any plugin holds it: within about a second it clears its
    // activity and closes its connection to Discord, and it comes back, as MKW_DISCORD then says, once every plugin let
    // go. The player's MKW_DISCORD setting is never changed. hold 1 holds, 0 lets go (twice is the same as once, per
    // plugin). Returns how many plugins hold it now. Any thread, from mkw_plugin_init on.
    int (*step_aside)(int hold);
} MkwPresenceApi;

#endif
