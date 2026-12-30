// SPDX-License-Identifier: GPL-3.0-or-later
// DS5Experience's pages (mkw_ui.h): the in-game overlay's tab "DualSense 5" (as MKWMP's "Online") and Mods >
// DS5Experience > Options, both the same build. Without a DualSense in player 1's hands they only say to connect one.
// The texts are the mod's catalogs, i18n/<lang>.json (the English is also the fallback here).
//
// build runs on the runtime's UI thread, guarded: it reads the settings' cache and stores a changed row, nothing else.
#include "ds5.h"

static const MkwUiApi *volatile g_ui;

void ds5_ui_invalidate(void) {
    const MkwUiApi *ui = __atomic_load_n(&g_ui, __ATOMIC_ACQUIRE);
    if (ui) ui->invalidate(ui->ctx);
}

typedef struct { int which; const char *key, *label, *desc_key, *desc; int ready; } Row;

// ready 0: the effect comes in a later step of the mod (it needs the game's state): shown, greyed out, so the page
// already says what the mod will do.
static const Row kRows[] = {
    {DS5_SET_TRIGGERS, "row.triggers", "Adaptive triggers", "row.triggers.desc",
     "R2 pushes back as you accelerate.", 1},
    {DS5_SET_R2_ACCEL, "row.r2_accel", "Accelerate with R2, brake with L2", "row.r2_accel.desc",
     "Puts the accelerator on the trigger so you can feel it. L1 still uses items and R1 still hops and drifts.", 1},
    {DS5_SET_RUMBLE, "row.rumble", "Rumble on hits and off the track", "row.rumble.desc",
     "The controller shakes harder when you are hit or drive off the track.", 0},
    {DS5_SET_SPEAKER_ALL, "row.speaker_all", "All sounds on the controller speaker", "row.speaker_all.desc",
     "Plays the game's music, voices and effects from the controller instead of the TV, in mono and without the "
     "echoes. Item boxes and items are included.", 1},
    {DS5_SET_SPEAKER_ITEMBOX, "row.speaker_itembox", "Item boxes on the controller speaker", "row.speaker_itembox.desc",
     "Hear every item box being picked up, yours or any racer's, from the controller.", 1},
    {DS5_SET_SPEAKER_ITEMS, "row.speaker_items", "Items on the controller speaker", "row.speaker_items.desc",
     "Items being used, thrown and hitting are played from the controller.", 1},
};

static void build(const MkwUiBuilder *b, void *user) {
    (void)user;
    if (!ds5_detected()) {
        MkwUiIcon icon = {MKW_UI_ICON_NAMED, 0, "gamepad"};
        b->card(b, "need-ds5", b->tr(b, "need.title", "No DualSense controller found"),
                b->tr(b, "need.text", "Connect a DualSense wireless controller to unlock the DualSense Experience."), &icon,
                MKW_UI_TONE_WARN);
        return;
    }
    b->text(b, MKW_UI_TONE_DIM,
            b->tr(b, "intro", "Feel the race in your hands: triggers that push back and the items' sounds right in the "
                              "controller."));
    int on = ds5_setting(DS5_SET_ENABLED);
    if (b->row_toggle(b, "enabled", b->tr(b, "row.enabled", "DualSense Experience"),
                      b->tr(b, "row.enabled.desc", "Lets the game use the DualSense's adaptive triggers and "
                                                   "speaker. Turn the effects below on or off one by one."),
                      &on))
        ds5_setting_store(DS5_SET_ENABLED, on);
    b->section(b, b->tr(b, "section.effects", "Effects"));
    const char *soon = b->tr(b, "soon", "Coming soon.");
    const char *included = b->tr(b, "included", "Included in all sounds.");
    for (unsigned i = 0; i < sizeof kRows / sizeof *kRows; i++) {
        const Row *r = &kRows[i];
        // with "all sounds" on, the item boxes' and the items' rows are part of it: shown on and greyed out, their own
        // values kept for when "all sounds" goes off again (speaker_ps5.c plays them whatever those values say). Read
        // at each row: "all sounds" comes before them in kRows, so a change shows in the same build.
        const int in_all = on && ds5_setting(DS5_SET_SPEAKER_ALL) &&
                           (r->which == DS5_SET_SPEAKER_ITEMBOX || r->which == DS5_SET_SPEAKER_ITEMS);
        int greyed = !on || !r->ready || in_all;
        if (greyed) b->disabled(b, 1);
        int v = in_all ? 1 : ds5_setting(r->which);
        const char *desc = b->tr(b, r->desc_key, r->desc);
        if (!r->ready || in_all) {
            const char *names[] = {"text", "soon"}, *values[] = {desc, !r->ready ? soon : included};
            desc = b->trf(b, "row.soon_desc", "{text} {soon}", names, values, 2);
        }
        if (b->row_toggle(b, ds5_setting_key[r->which], b->tr(b, r->key, r->label), desc, &v) && !in_all)
            ds5_setting_store(r->which, v);
        if (greyed) b->disabled(b, 0);
    }
}

static void on_close(void *user) {
    (void)user;
    __atomic_store_n(&g_ui, NULL, __ATOMIC_RELEASE);
}

int ds5_ui_register(const MkwUiApi *ui) {
    if (!ui || !MKW_UI_HAS(ui, MkwUiApi, text)) return 0;   // the catalogs (tr) came within version 1
    MkwUiPage options = {.size = sizeof options, .layout = MKW_UI_LAYOUT_CONTENT, .id = "options", .title = "DS5Experience",
                         .build = build};
    MkwUiPage tab_page = {.size = sizeof tab_page, .layout = MKW_UI_LAYOUT_CONTENT, .id = "ds5", .title = "DualSense 5",
                          .build = build, .title_key = "tab.title"};
    if (!ui->page(ui->ctx, &options) || !ui->page(ui->ctx, &tab_page)) return 0;
    if (ui->host == MKW_UI_HOST_GAME) {
        MkwUiTab tab = {.size = sizeof tab, .where = MKW_UI_TAB_OVERLAY, .id = "ds5", .title = "DualSense 5",
                        .icon = {MKW_UI_ICON_NAMED, 0, "gamepad"}, .page = "ds5", .title_key = "tab.title"};
        if (!ui->tab(ui->ctx, &tab)) return 0;
    }
    ui->on_close(ui->ctx, on_close, NULL);
    __atomic_store_n(&g_ui, ui, __ATOMIC_RELEASE);
    return 1;
}
