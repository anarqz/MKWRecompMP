// SPDX-License-Identifier: GPL-3.0-or-later
// Player 1's DualSense through libScePad, as the runtime opened it (port/runtime/platform/sdl_ps5.c: player 1 is the
// user who started the title, scePadOpen(user, 0, 0)). The mod opens nothing: scePadGetHandle gives the handle this
// process already holds for that user.
//
// The structures are written here from their published layouts, checked against several independent sources that agree
// (WujekFoliarz/duaLib, MIT; punktfunk client-ps5 pf-ps5-sys, Apache-2.0; and, read for the facts only, AnyPS5 and
// longshot-oberon, GPL):
//   - scePadSetTriggerEffect takes 120 bytes: a mask (0x01 L2, 0x02 R2) and 7 bytes of padding, then one 56-byte
//     command per trigger (L2 at 8, R2 at 64): a 32-bit mode, 4 bytes of padding, 48 bytes of the mode's data.
//     FEEDBACK's data is (position 0-9, strength 0-8). The system refuses modes above 3 (VIBRATION) for a title of an
//     SDK below 4.00 (0x80920001, measured by longshot-oberon on a console), so only OFF, FEEDBACK, WEAPON and
//     VIBRATION are used;
//   - scePadGetControllerInformation fills 28 bytes; deviceClass 0 is a standard controller (a DualSense or an Edge:
//     a PS5 title takes no DualShock 4), connected at 12, connectionType at 10 (0 local).
// The libScePad and libSceUserService stubs of the payload SDK export all of these (llvm-nm), so the title imports them
// as plain (strong) imports. Not weak: the console's loader leaves a weak import NULL even when the module exports it
// (first console run, 2026-12-29: scePadGetHandle, strong, answered; scePadGetControllerInformation, weak, was NULL).
#include <stdint.h>
#include <string.h>

#include "pad.h"

typedef struct {
    int32_t mode;
    uint8_t pad[4];
    uint8_t data[48];
} PadTriggerCommand;
typedef struct {
    uint8_t mask;
    uint8_t pad[7];
    PadTriggerCommand command[2];   // 0 L2, 1 R2
} PadTriggerParam;
_Static_assert(sizeof(PadTriggerCommand) == 56, "a trigger's command is 56 bytes");
_Static_assert(sizeof(PadTriggerParam) == 120, "scePadSetTriggerEffect takes 120 bytes");
_Static_assert(__builtin_offsetof(PadTriggerParam, command[1]) == 64, "R2's command at 64");

typedef struct {
    float pixel_density;
    uint16_t touch_w, touch_h;
    uint8_t dead_zone_l, dead_zone_r, connection_type, connected_count, connected, pad[3];
    int32_t device_class;
    uint8_t reserve[8];
} PadControllerInfo;
_Static_assert(sizeof(PadControllerInfo) == 28, "scePadGetControllerInformation fills 28 bytes");
_Static_assert(__builtin_offsetof(PadControllerInfo, device_class) == 16, "deviceClass at 16");

enum { TRIGGER_L2 = 0x01, TRIGGER_R2 = 0x02 };

int sceUserServiceGetInitialUser(int32_t *user);
int scePadGetHandle(int32_t user, int32_t type, int32_t index);
int scePadGetControllerInformation(int32_t handle, PadControllerInfo *info);
int scePadSetTriggerEffect(int32_t handle, const PadTriggerParam *param);

static int32_t handle = -1;

int ds5_pad_poll(Ds5Pad *out, void (*log)(const char *fmt, ...)) {
    Ds5Pad now = {0, 0, -1, -1};
    int32_t user = -1;
    handle = -1;
    if (sceUserServiceGetInitialUser(&user) >= 0) handle = scePadGetHandle(user, 0, 0);
    if (handle >= 0) {
        now.pad = 1;
        PadControllerInfo info;
        memset(&info, 0, sizeof info);
        int r = scePadGetControllerInformation(handle, &info);
        if (r >= 0) {
            now.device_class = info.device_class, now.connection = info.connection_type;
            now.ds5 = info.connected && info.device_class == 0;
        }
        static int logged;
        if (!logged && log) {
            logged = 1;
            char raw[sizeof info * 2 + 1];   // the 28 bytes as they came, to check the layout against the console
            for (unsigned k = 0; k < sizeof info; k++) {
                static const char hex[] = "0123456789abcdef";
                raw[2 * k] = hex[((const uint8_t *)&info)[k] >> 4], raw[2 * k + 1] = hex[((const uint8_t *)&info)[k] & 15];
            }
            raw[sizeof info * 2] = 0;
            log("ds5: player 1's controller (user %d, handle %d): information %#x, class %d, connection %d, "
                "connected %d, touch pad %ux%u; raw %s", (int)user, (int)handle, (unsigned)r, (int)info.device_class,
                (int)info.connection_type, (int)info.connected, (unsigned)info.touch_w, (unsigned)info.touch_h, raw);
        }
    }
    int changed = memcmp(&now, out, sizeof now) != 0;
    if (changed && log)
        log("ds5: controller %s", now.ds5 ? "is a DualSense" : now.pad ? "is not a DualSense (or is not connected)"
                                                                         : "not opened yet");
    *out = now;
    return changed;
}

static int send(uint8_t mask, int mode, int position, int strength) {
    if (handle < 0) return 1;
    PadTriggerParam p;
    memset(&p, 0, sizeof p);
    p.mask = mask;
    for (int k = 0; k < 2; k++)
        if (mask >> k & 1) {
            p.command[k].mode = mode;
            p.command[k].data[0] = (uint8_t)position;
            p.command[k].data[1] = (uint8_t)strength;
        }
    return scePadSetTriggerEffect(handle, &p);
}

int ds5_pad_r2(int mode, int position, int strength) { return send(TRIGGER_R2, mode, position, strength); }

void ds5_pad_release(void) { send(TRIGGER_L2 | TRIGGER_R2, 0, 0, 0); }
