// (MKWMP, mkw-recomp e51b0c90 as of v0.1.29, MIT) The name of a 2D layout from its root pane, for core/hacks/hide_hud.c:
// upstream's patches.c ui_layout_name and the signature code of its screen-edge HUD (MKW_HUD_POSITION=edges), with only
// the 25 layouts hide_hud.c names. The port has no screen-edge HUD, so no other row of upstream's table
// (recomp/hud-layouts-180.tsv, which build/obj/rt/hud_layouts.h is written from there) is brought.
//
// A layout is known at run time by a signature of its pane tree: the sum (mod 2^64) of FNV-1a 64 over (depth byte, name)
// for the root's size "WxH" at depth 0 and every distinct (depth, pane name) pair (names of at most 24 bytes) at depths 1
// to 3 below the root. Distinct pairs, not every pane: the game clones some panes at run time (RaceInfo_1 holds a second
// L_ItemWarning_00 in a race), which must not change the signature. These 25 are the same in 1.8.0 and 1.9.0 (upstream's
// recomp/hud-layouts-190.tsv lists none of them) and none shares its signature with another layout of either version.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "host.h"

static const struct { const char *name; uint64_t sig; } hud_layouts[] = {
    // hidden by hide_hud.c
    {"RaceInfo_1", 0x20c3827b04d9e124ull},        {"RaceInfo_2", 0xdcf566c01a14ce81ull},
    {"RaceInfo_4", 0xf474276b0f54cdc5ull},        {"MiniMap_01", 0xee2c6644deb31235ull},
    {"SubMonitor", 0xc9bfe927babf80bbull},        {"MapInfo_00", 0x5af1ec7d28937b37ull},
    {"Mission_00", 0x1f9629a7a882c8e9ull},        {"MissionTitle_00", 0x33ab2fb2615856e3ull},
    {"PassedNum_00", 0xbc87a4265cacb8f5ull},      {"TimeLimit_00", 0x91d4bae3024f0c6aull},
    {"TimerBattleMode_00", 0xa653fc2ddd66bad0ull}, {"Watching_00", 0xb547f5d8f285243dull},
    {"RaceText_00", 0x44087f41c910b4f7ull},       {"rc_View_00", 0x3e0ee3b7b56211d7ull},
    {"Chat_1", 0x43b0f9e05338b19bull},            {"Chat_2", 0x10bda1ad4db88f24ull},
    {"MapIcon_00", 0x95a186066c0717ddull},        {"MapIcon_01", 0xd475a64fb509c421ull},
    {"MapIcon_02", 0xcbeb8fb940d22dabull},        {"MapIcon_03", 0xbea477e3317b5ac6ull},
    {"MapMassIcon_00", 0x7d24e78d6a8f48a3ull},    {"KeyAssign_00", 0x87acdf634d17d08bull},
    // what hide_hud.c watches for: the world map and the pause menus
    {"Map_00", 0xea130906f068ad24ull},            {"PauseMenu_00", 0x9419d96e10406b05ull},
    {"OnlinePauseMenu_00", 0xb56c2dff124e6579ull},
};

static const char *pane_name(uint64_t pane) { return (const char *)(uintptr_t)(pane + 0xb0); }

// FNV-1a 64 of a depth byte and a pane name (at most 24 bytes), as upstream's recomp/hud_layouts.py computes it
static uint64_t hud_fnv(int depth, const char *name) {
    uint64_t h = (1469598103934665603ull ^ (uint8_t)depth) * 1099511628211ull;
    for (int i = 0; i < 24 && name[i]; i++) h = (h ^ (uint8_t)name[i]) * 1099511628211ull;
    return h;
}

// The hashes of the run-time children at depths 1..3 (the intrusive list: head at +0x20, nodes at each child's +0x08,
// ending back at the head), at most HUD_SIG_MAX of them (a longer or broken list gives no signature)
#define HUD_SIG_MAX 1024
static void hud_sig_walk(uint64_t pane, int depth, uint64_t *h, int *n) {
    uint64_t head = pane + 0x20, node = *(const uint64_t *)(uintptr_t)head;
    while (node && node != head && *n <= HUD_SIG_MAX) {
        uint64_t child = node - 8;
        if (*n < HUD_SIG_MAX) h[*n] = hud_fnv(depth, pane_name(child));
        ++*n;
        if (depth < 3) hud_sig_walk(child, depth + 1, h, n);
        node = *(const uint64_t *)(uintptr_t)node;
    }
}

static int hud_u64_cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

// The size's hash plus each distinct (depth, name) hash once
static uint64_t hud_layout_sig(uint64_t root) {
    const float *size = (const float *)(uintptr_t)(root + 0x50);
    char wh[32];
    snprintf(wh, sizeof wh, "%dx%d", (int)size[0], (int)size[1]);
    uint64_t h[HUD_SIG_MAX], sum = hud_fnv(0, wh);
    int n = 0;
    hud_sig_walk(root, 1, h, &n);
    if (n > HUD_SIG_MAX) return 0;
    qsort(h, (size_t)n, sizeof *h, hud_u64_cmp);
    for (int i = 0; i < n; i++)
        if (!i || h[i] != h[i - 1]) sum += h[i];
    return sum;
}

// The name of the layout with this root pane, read from its tree now; NULL when it is none of the table (hide_hud.c)
const char *ui_layout_name(uint64_t root) {
    uint64_t sig = hud_layout_sig(root);
    for (size_t i = 0; sig && i < sizeof hud_layouts / sizeof *hud_layouts; i++)
        if (hud_layouts[i].sig == sig) return hud_layouts[i].name;
    return NULL;
}
