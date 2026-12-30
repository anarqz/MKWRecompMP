// SPDX-License-Identifier: GPL-3.0-or-later
// DS5Experience's shared state: the player's settings (the mod's settings file, per player: mod-settings/DS5Experience.ini)
// and what the worker thread found out about the controller. Read and written from any thread, as 32-bit atomics.
#pragma once

#include "mkw_ui.h"

enum {   // the settings (the page's rows are ui.c's kRows, in their own order; a new one goes last here)
    DS5_SET_ENABLED,           // "enabled": the mod's main switch, DualSense Experience
    DS5_SET_TRIGGERS,          // "triggers": (a) the adaptive triggers
    DS5_SET_R2_ACCEL,          // "r2_accel": R2 accelerates and L2 brakes (the triggers are felt as you accelerate)
    DS5_SET_RUMBLE,            // "rumble": (b) the controller shakes harder on a hit or off the road
    DS5_SET_SPEAKER_ITEMBOX,   // "speaker_itembox": (c) the item boxes' sound from the controller's speaker
    DS5_SET_SPEAKER_ITEMS,     // "speaker_items": (d) the items' sounds from the controller's speaker
    DS5_SET_SPEAKER_ALL,       // "speaker_all": every sound of the game from the controller's speaker, (c) and (d) too
    DS5_SET_COUNT,
};

extern const char *const ds5_setting_key[DS5_SET_COUNT];

int ds5_setting(int which);                // 0 or 1
void ds5_setting_store(int which, int on); // the cache and the file (MkwUiApi.setting_set)
void ds5_settings_load(int (*get)(const char *key, char *out, size_t cap));

int ds5_detected(void);   // player 1 holds a DualSense (pad.h, refreshed about once a second)

// ui.c: the overlay's "DualSense 5" tab and Mods > DS5Experience > Options; 1 when registered.
int ds5_ui_register(const MkwUiApi *ui);
void ds5_ui_invalidate(void);   // a thread's change (the controller found or lost): the page is built again
