// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The presence's feed: see presence_feed.h.
#include "presence_feed.h"

#include "plat.h"

#include <string.h>

static volatile int32_t g_scene, g_mode, g_road;
static volatile int32_t g_course_busy;            // a writer holds g_course (the others skip: the next file will do)
static volatile uint32_t g_course_seq;            // odd while g_course is being written
static char g_course[PFEED_COURSE_MAX];
static volatile uint32_t g_vote[4], g_vote_at;
static volatile uint32_t g_racers, g_place, g_race_at;
static volatile int32_t g_seat_busy;
static volatile uint32_t g_seat_seq;
static struct { int seat, position, total, room_players, capacity; char kind[16], room_state[16]; } g_seat;
static volatile uint32_t g_changes;

static uint32_t now32(void) {
    uint32_t t = (uint32_t)plat_ms();
    return t ? t : 1;   // 0 means "never"
}

static void changed(void) { __atomic_add_fetch(&g_changes, 1, __ATOMIC_SEQ_CST); }

static void store(volatile int32_t *p, int32_t v) {
    if (plat_xchg(p, v) != v) changed();
}

static int starts_with(const char *s, const char *head) { return !strncmp(s, head, strlen(head)); }

static int ends_with(const char *s, size_t n, const char *tail) {
    size_t t = strlen(tail);
    return n >= t && !memcmp(s + n - t, tail, t);
}

// The part of a file name up to the next '_', '[' or '.': "MooMooFarm_A_00[Game03].dlpl.zs" -> "MooMooFarm". NULL clears.
static void set_course(const char *stem, int road) {
    char raw[PFEED_COURSE_MAX];
    size_t o = 0;
    for (size_t i = 0; stem && stem[i] && stem[i] != '_' && stem[i] != '[' && stem[i] != '.' && o + 1 < sizeof raw; i++)
        raw[o++] = stem[i];
    raw[o] = 0;
    if (plat_xchg(&g_course_busy, 1)) return;
    int differs = strcmp(g_course, raw) != 0 || plat_load(&g_road) != road;
    if (differs) {
        __atomic_add_fetch(&g_course_seq, 1, __ATOMIC_SEQ_CST);   // odd: being written
        memcpy(g_course, raw, o + 1);
        plat_store(&g_road, road);
        __atomic_add_fetch(&g_course_seq, 1, __ATOMIC_SEQ_CST);
    }
    plat_store(&g_course_busy, 0);
    if (differs) changed();
}

void pfeed_file_opened(const char *path) {
    if (!path) return;
    const char *dir = strstr(path, ":/");   // "content:/Env/..." -> "Env/..."
    dir = dir ? dir + 2 : path;
    while (*dir == '/') dir++;
    const char *name = strrchr(dir, '/');
    name = name ? name + 1 : dir;
    size_t n = strlen(name);
    int started = plat_load(&g_scene) != PFEED_SCENE_START;
    if (starts_with(dir, "Layout/MenuCupSelect_")) {
        store(&g_mode, PFEED_MODE_NONE);
        store(&g_scene, PFEED_SCENE_MENUS);
        set_course(NULL, 0);
    } else if (starts_with(dir, "Env/Race_")) {
        set_course(name + 5, 0);
        store(&g_scene, PFEED_SCENE_RACE);
    } else if (starts_with(dir, "Env/InterStage")) {
        const char *s = strchr(name, '_');
        if (s) set_course(s + 1, 1);
        store(&g_scene, PFEED_SCENE_RACE);
    } else if (started && (starts_with(dir, "Env/BalloonBattle_") || starts_with(dir, "Env/CoinBattle_"))) {
        set_course(strchr(name, '_') + 1, 0);
        store(&g_mode, PFEED_MODE_BATTLE);
        store(&g_scene, PFEED_SCENE_RACE);
    } else if (starts_with(dir, "Movie/") && ends_with(name, n, "_OP.webm")) {
        store(&g_mode, PFEED_MODE_KNOCKOUT);
    } else if (starts_with(dir, "Movie/") && ends_with(name, n, "Op.webm")) {
        store(&g_mode, PFEED_MODE_GRAND_PRIX);
    } else if (starts_with(dir, "AI/RaceTimeAttack") ||
               (strstr(dir, "Sound/") && strstr(name, "RaceIntro") && ends_with(name, n, "_TA.bwav"))) {
        store(&g_mode, PFEED_MODE_TIME_TRIAL);
    } else if (starts_with(dir, "StaffGhost/") && ends_with(name, n, ".ghost.zs")) {
        store(&g_mode, PFEED_MODE_TIME_TRIAL);
    }
}

void pfeed_vote(const uint32_t opt[4]) {
    int differs = 0;
    for (int i = 0; i < 4; i++) differs |= plat_xchg(&g_vote[i], opt[i]) != opt[i];
    plat_store(&g_vote_at, now32());
    if (differs) changed();
}

void pfeed_race(uint32_t racers, uint32_t place) {
    int differs = plat_xchg(&g_racers, racers) != racers;
    if (plat_xchg(&g_place, place) != place) differs = 1;
    plat_store(&g_race_at, now32());
    if (differs) changed();
}

static void copy_word(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; i++) dst[i] = src[i];
    dst[i] = 0;
}

void pfeed_seat(int state, int position, int total, int room_players, int capacity, const char *kind,
                const char *room_state) {
    while (plat_xchg(&g_seat_busy, 1)) plat_sleep_ms(0);   // the seat's threads only: never the game's
    char k[16], s[16];
    copy_word(k, sizeof k, kind);
    copy_word(s, sizeof s, room_state);
    int differs = g_seat.seat != state || g_seat.position != position || g_seat.total != total ||
                  g_seat.room_players != room_players || g_seat.capacity != capacity || strcmp(g_seat.kind, k) ||
                  strcmp(g_seat.room_state, s);
    if (differs) {
        __atomic_add_fetch(&g_seat_seq, 1, __ATOMIC_SEQ_CST);
        g_seat.seat = state, g_seat.position = position, g_seat.total = total;
        g_seat.room_players = room_players, g_seat.capacity = capacity;
        memcpy(g_seat.kind, k, sizeof k);
        memcpy(g_seat.room_state, s, sizeof s);
        __atomic_add_fetch(&g_seat_seq, 1, __ATOMIC_SEQ_CST);
    }
    plat_store(&g_seat_busy, 0);
    if (differs) changed();
}

void pfeed_read(PresenceFeed *out) {
    memset(out, 0, sizeof *out);
    out->changes = plat_load(&g_changes);
    out->now = now32();
    out->scene = plat_load(&g_scene);
    out->mode = plat_load(&g_mode);
    for (int tries = 0; tries < 100; tries++) {   // a torn copy is read again
        uint32_t a = plat_load(&g_course_seq);
        if (a & 1) { plat_sleep_ms(0); continue; }
        memcpy(out->course, g_course, sizeof out->course);
        out->road = plat_load(&g_road);
        if (plat_load(&g_course_seq) == a) break;
    }
    out->course[sizeof out->course - 1] = 0;
    for (int i = 0; i < 4; i++) out->vote[i] = plat_load(&g_vote[i]);
    out->vote_at = plat_load(&g_vote_at);
    out->racers = plat_load(&g_racers);
    out->place = plat_load(&g_place);
    out->race_at = plat_load(&g_race_at);
    for (int tries = 0; tries < 100; tries++) {
        uint32_t a = plat_load(&g_seat_seq);
        if (a & 1) { plat_sleep_ms(0); continue; }
        out->seat = g_seat.seat, out->position = g_seat.position, out->total = g_seat.total;
        out->room_players = g_seat.room_players, out->capacity = g_seat.capacity;
        memcpy(out->kind, g_seat.kind, sizeof out->kind);
        memcpy(out->room_state, g_seat.room_state, sizeof out->room_state);
        if (plat_load(&g_seat_seq) == a) break;
    }
    out->kind[sizeof out->kind - 1] = out->room_state[sizeof out->room_state - 1] = 0;
}

int pfeed_split_road(const char *road, char *from, int from_cap, char *to, int to_cap) {
    if (!road || from_cap < 1 || to_cap < 1) return 0;
    for (const char *s = road + 1; *s; s++) {
        if (s[0] == 'T' && s[1] == 'o' && s[2] >= 'A' && s[2] <= 'Z' &&
            ((s[-1] >= 'a' && s[-1] <= 'z') || (s[-1] >= '0' && s[-1] <= '9'))) {
            int n = (int)(s - road);
            if (n >= from_cap || (int)strlen(s + 2) >= to_cap) return 0;
            memcpy(from, road, (size_t)n);
            from[n] = 0;
            strcpy(to, s + 2);
            return 1;
        }
    }
    return 0;
}
