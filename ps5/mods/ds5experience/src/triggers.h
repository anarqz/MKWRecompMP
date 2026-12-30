// SPDX-License-Identifier: GPL-3.0-or-later
// What the right trigger (R2) does: pure, no console call, so tests/test_triggers.c checks it on any machine.
//
// The DualSense's FEEDBACK effect resists from a point of the pull (position 0-9, 0 the top) with a strength of 0-8 (0
// lets go). The player asked for a light push while accelerating and half of the travel's force, 4 of 8, on ground
// that slows the kart (grass, sand, off the road). The resistance must be there before the press, or it would start
// halfway through it: with R2 as the accelerator it stays set while racing; with the game's own layout (Cross
// accelerates, R2 drifts) it is set only while the accelerator is held, the way mkw-recomp's drive_triggers.h places the
// throttle on R2 when no trigger is bound to it.
#pragma once

enum { DS5_TRIG_OFF = 0, DS5_TRIG_FEEDBACK = 1 };   // libScePad's modes we use (2 WEAPON, 3 VIBRATION also exist)
enum { DS5_STRENGTH_DRIVE = 2, DS5_STRENGTH_OFFROAD = 4, DS5_POSITION = 1 };

typedef struct {
    int on;          // the mod's switch and its "adaptive triggers" row, on a DualSense
    int r2_accel;    // R2 accelerates (the mod's remap), else the game's layout
    int driving;     // in a race and not paused (1 until the game's state is read: the mod's next step)
    int accel;       // the accelerator held (A, after the remap)
    int offroad;     // on ground that slows the kart (0 until the game's state is read)
} Ds5TrigIn;

typedef struct { int mode, position, strength; } Ds5Trig;

static inline Ds5Trig ds5_r2_effect(const Ds5TrigIn *in) {
    Ds5Trig off = {DS5_TRIG_OFF, 0, 0};
    if (!in->on || !in->driving || (!in->r2_accel && !in->accel)) return off;
    return (Ds5Trig){DS5_TRIG_FEEDBACK, DS5_POSITION, in->offroad ? DS5_STRENGTH_OFFROAD : DS5_STRENGTH_DRIVE};
}

static inline int ds5_trig_same(Ds5Trig a, Ds5Trig b) {
    return a.mode == b.mode && (a.mode == DS5_TRIG_OFF || (a.position == b.position && a.strength == b.strength));
}
