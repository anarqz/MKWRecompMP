// SPDX-License-Identifier: GPL-3.0-or-later
// Checks what triggers.h makes R2 do, on any machine (no console, no game):
//   cc -std=c11 -Wall -Wextra -I mods/ds5experience/src mods/ds5experience/tests/test_triggers.c -o /tmp/t && /tmp/t
#include <assert.h>
#include <stdio.h>

#include "triggers.h"

static Ds5Trig r2(int on, int r2_accel, int driving, int accel, int offroad) {
    Ds5TrigIn in = {on, r2_accel, driving, accel, offroad};
    return ds5_r2_effect(&in);
}

int main(void) {
    // off: the switch, out of a race
    assert(r2(0, 1, 1, 1, 1).mode == DS5_TRIG_OFF);
    assert(r2(1, 1, 0, 1, 1).mode == DS5_TRIG_OFF);
    // R2 accelerates: set before the press (not accelerating yet), light on the road, 4 of 8 off it
    Ds5Trig t = r2(1, 1, 1, 0, 0);
    assert(t.mode == DS5_TRIG_FEEDBACK && t.strength == DS5_STRENGTH_DRIVE && t.position == DS5_POSITION);
    assert(r2(1, 1, 1, 1, 1).strength == DS5_STRENGTH_OFFROAD && DS5_STRENGTH_OFFROAD == 4);
    // the game's layout (Cross accelerates): only while the accelerator is held
    assert(r2(1, 0, 1, 0, 0).mode == DS5_TRIG_OFF);
    assert(r2(1, 0, 1, 1, 0).mode == DS5_TRIG_FEEDBACK);
    // two offs are the same effect whatever their other fields; a strength change is not
    assert(ds5_trig_same((Ds5Trig){DS5_TRIG_OFF, 3, 5}, (Ds5Trig){DS5_TRIG_OFF, 0, 0}));
    assert(!ds5_trig_same(r2(1, 1, 1, 0, 0), r2(1, 1, 1, 0, 1)));
    puts("triggers: ok");
    return 0;
}
