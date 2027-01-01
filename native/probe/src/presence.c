// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The player's Discord status: see presence.h.
#include "presence.h"

#include "coursevote.h"
#include "guesthook.h"
#include "log.h"
#include "presence_courses.h"
#include "seatd.h"
#include "ui/strings.h"

#include "online/net.h"
#include "plat.h"
#include "infinity.h"
#ifdef INFINITY_SHOW_DETAILS   // an SDK with infinity_discord (else the status is only logged)
#include "infinity_load.h"
#endif

#include <stdio.h>
#include <string.h>
#include <time.h>

// The game as Discord says it: "Playing Mario Kart World" (the SDK puts the game's cover from Infinity's site beside it)
#define PRESENCE_GAME "Mario Kart World"
#define PRESENCE_APP_URL "https://infinitymp.dev/apps/mkwmp"

enum {
    TICK_MS = 1000,       // the feed is read, and the texts made, once a second; the SDK sends a change every 4 s at most
    LIVE_MS = 3000,       // a vote's or a race's frames this recent: it runs
};

void presence_cut(char *dst, int cap, const char *src) {
    if (cap < 1) return;
    int n = 0;
    while (src && src[n] && n < cap - 1) n++;
    if (src && src[n])   // cut: never inside a character (UTF-8's continuation bytes are 10xxxxxx)
        while (n > 0 && ((unsigned char)src[n] & 0xc0) == 0x80) n--;
    if (n) memcpy(dst, src, (size_t)n);
    dst[n] = 0;
}

static int is_english(const char *language) { return !language || !language[0] || !strncmp(language, "en", 2); }

void presence_place(uint32_t place, const char *language, char *out, int cap) {
    if (is_english(language)) {
        unsigned n = place % 100;
        const char *suffix = n >= 11 && n <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
        snprintf(out, (size_t)cap, "%u%s", (unsigned)place, suffix);
        return;
    }
    snprintf(out, (size_t)cap, TR("presence.place", "#%d"), (int)place);
}

void presence_course_name(uint32_t id, const char *internal, int road, char *out, int cap) {
    const char *name = id ? presence_course_by_id(id) : NULL;
    if (name) {
        presence_cut(out, cap, name);
        return;
    }
    out[0] = 0;
    if (!internal || !internal[0]) return;
    if (road) {
        char from[PFEED_COURSE_MAX], to[PFEED_COURSE_MAX];
        const char *a = NULL, *b = NULL;
        if (pfeed_split_road(internal, from, sizeof from, to, sizeof to)) a = presence_course_by_internal(from), b = presence_course_by_internal(to);
        if (a && b) {
            char both[PRESENCE_TEXT];
            snprintf(both, sizeof both, TR("presence.road", "%s to %s"), a, b);
            presence_cut(out, cap, both);
        } else if (b) {
            presence_cut(out, cap, b);
        }
        return;
    }
    name = presence_course_by_internal(internal);
    if (name) presence_cut(out, cap, name);
}

// The room's kind as the seat server says it -> the mode's name
static const char *mode_name(const char *kind) {
    if (!strcmp(kind, "race")) return TR("presence.online_race", "Online Race");
    if (!strcmp(kind, "survival")) return TR("presence.knockout", "Knockout Tour");
    if (!strcmp(kind, "battle")) return TR("presence.battle", "Battle");
    if (!strcmp(kind, "match")) return TR("presence.private_room", "Private Room");
    return TR("presence.online", "Online");
}

static const char *offline_mode(int mode) {
    switch (mode) {
    case PFEED_MODE_GRAND_PRIX: return TR("presence.grand_prix", "Grand Prix");
    case PFEED_MODE_KNOCKOUT: return TR("presence.knockout", "Knockout Tour");
    case PFEED_MODE_TIME_TRIAL: return TR("presence.time_trial", "Time Trial");
    case PFEED_MODE_BATTLE: return TR("presence.battle", "Battle");
    default: return TR("presence.racing", "Racing");
    }
}

static int recent(uint32_t now, uint32_t at) { return at && now - at < LIVE_MS; }

void presence_compose(const PresenceFeed *f, int online, uint32_t course_id, int64_t now_unix, const char *language,
                      PresenceMemory *m, PresenceText *out) {
    memset(out, 0, sizeof *out);
    const int voting = recent(f->now, f->vote_at) && (f->vote[0] || f->vote[1] || f->vote[2]);
    const int race_live = recent(f->now, f->race_at);
    char course[64];
    presence_course_name(online ? course_id : 0, f->course, f->road, course, sizeof course);
    int phase;
    if (online) {
        if (race_live && f->racers) m->race_seen = 1;
        if (race_live && f->place) {   // the game ranked the local player: the race is over for them
            m->place = f->place;
            snprintf(m->course, sizeof m->course, "%s", course);
        } else if (race_live && !f->place && m->place && m->race_seen) {
            m->place = 0;   // a new race: the last one's place is gone
        }
        if (f->seat == SEATD_SEAT_QUEUED) phase = PRESENCE_SEARCHING;
        else if (voting) phase = PRESENCE_VOTING, m->place = 0;
        else if (m->place) phase = PRESENCE_FINISHED;
        else if (race_live || !strcmp(f->room_state, "racing")) phase = PRESENCE_RACING;
        else phase = PRESENCE_LOBBY;
    } else {
        m->place = 0, m->race_seen = 0;
        phase = f->scene == PFEED_SCENE_RACE ? PRESENCE_OFFLINE_RACE : f->scene == PFEED_SCENE_MENUS ? PRESENCE_MENUS : PRESENCE_START;
    }
    if (phase != m->phase || !m->since) m->phase = phase, m->since = now_unix;
    out->phase = phase;
    out->start = phase == PRESENCE_START ? 0 : m->since;
    const char *mode = mode_name(f->kind);
    const int seated = online && f->seat == SEATD_SEAT_SEATED && f->room_players > 0 && f->capacity >= f->room_players;
    if (seated && phase != PRESENCE_SEARCHING) out->party_size = (uint32_t)f->room_players, out->party_max = (uint32_t)f->capacity;
    char line[256];
    switch (phase) {
    case PRESENCE_START:
        presence_cut(out->details, PRESENCE_TEXT, TR("presence.starting", "Starting the game"));
        break;
    case PRESENCE_MENUS:
        presence_cut(out->details, PRESENCE_TEXT, TR("presence.menus", "In the menus"));
        break;
    case PRESENCE_OFFLINE_RACE:
        presence_cut(out->details, PRESENCE_TEXT, offline_mode(f->mode));
        presence_cut(out->state, PRESENCE_TEXT, course);
        presence_cut(out->image_text, PRESENCE_TEXT, course);
        break;
    case PRESENCE_SEARCHING:
        presence_cut(out->details, PRESENCE_TEXT, TR("presence.searching", "Looking for a lobby"));
        if (f->position > 0 && f->total > 0) {
            snprintf(line, sizeof line, TR("presence.queue", "Position %d of %d"), f->position, f->total);
            presence_cut(out->state, PRESENCE_TEXT, line);
        }
        break;
    case PRESENCE_LOBBY:
        presence_cut(out->details, PRESENCE_TEXT, TR("presence.waiting", "Waiting for the next race"));
        presence_cut(out->state, PRESENCE_TEXT, mode);
        break;
    case PRESENCE_VOTING: {
        presence_cut(out->details, PRESENCE_TEXT, TR("presence.voting", "Voting the next course"));
        line[0] = 0;
        for (int i = 0; i < 3; i++) {   // the fourth option is Random, whatever course it holds
            char name[64];
            presence_course_name(f->vote[i], NULL, 0, name, sizeof name);
            if (!name[0]) continue;
            snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " \xc2\xb7 " : "", name);
        }
        if (f->vote[3]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " \xc2\xb7 " : "", TR("presence.random", "Random"));
        presence_cut(out->state, PRESENCE_TEXT, line);
        presence_cut(out->image_text, PRESENCE_TEXT, mode);
        break;
    }
    case PRESENCE_RACING:
        if (course[0]) snprintf(line, sizeof line, TR("presence.racing_on", "Racing on %s"), course);
        else snprintf(line, sizeof line, "%s", TR("presence.racing", "Racing"));
        presence_cut(out->details, PRESENCE_TEXT, line);
        presence_cut(out->state, PRESENCE_TEXT, mode);
        presence_cut(out->image_text, PRESENCE_TEXT, course);
        break;
    case PRESENCE_FINISHED: {
        char place[32];
        presence_place(m->place, language, place, sizeof place);
        if (m->course[0]) snprintf(line, sizeof line, TR("presence.finished_on", "Finished %s on %s"), place, m->course);
        else snprintf(line, sizeof line, TR("presence.finished", "Finished %s"), place);
        presence_cut(out->details, PRESENCE_TEXT, line);
        presence_cut(out->state, PRESENCE_TEXT, mode);
        presence_cut(out->image_text, PRESENCE_TEXT, m->course);
        break;
    }
    }
}

// ---- the thread
static int (*g_step_aside)(int hold);

#ifdef INFINITY_SHOW_DETAILS   // an SDK with infinity_discord
static int g_loaded;

static int send_text(const PresenceText *t) {
    if (!g_loaded) g_loaded = net_library() && infinity_load(net_library(), plat_dl_sym);
    if (!g_loaded) return 0;
    Infinity *inf = net_hold();
    if (!inf) return 0;
    InfinityDiscord d = {
        .size = sizeof d, .show = INFINITY_SHOW_DETAILS, .name = PRESENCE_GAME, .details = t->details,
        .state = t->state[0] ? t->state : NULL, .image_text = t->image_text[0] ? t->image_text : "MKWRecompMP",
        .button = {TR("presence.get_mod", "Get MKWRecompMP")}, .button_url = {PRESENCE_APP_URL}, .start = t->start,
        .party_size = t->party_size, .party_max = t->party_max,
    };
    int r = infinity_discord(inf, &d);
    net_release();
    if (r != INFINITY_OK) mkwmp_log("presence: the SDK refused the status (%d): %s | %s", r, t->details, t->state);
    return r == INFINITY_OK;
}
#else
static int send_text(const PresenceText *t) {
    (void)t;
    return 0;   // this SDK has no infinity_discord: the status is only logged
}
#endif

static void loop(void *arg) {
    (void)arg;
    PresenceMemory m = {0};
    PresenceText last = {0};
    int sent = 0;
    for (;; plat_sleep_ms(TICK_MS)) {
        PresenceFeed f;
        pfeed_read(&f);
        const int online = probe_online();
        uint32_t course = 0, pushes = 0;
        if (online && !coursevote_raced_now(&course, &pushes)) course = 0;
        PresenceText t;
        presence_compose(&f, online, course, (int64_t)time(NULL), mkwmp_str_language(), &m, &t);
        if (sent && !memcmp(&t, &last, sizeof t)) continue;
        // a new phase's line once; the clock's start alone is no news
        if (!sent || t.phase != last.phase || strcmp(t.details, last.details) || strcmp(t.state, last.state))
            mkwmp_log("presence: %s | %s%s", t.details, t.state, t.party_max ? " (room)" : "");
        sent = 1;
        last = t;
        send_text(&t);
    }
}

int presence_wanted(const char *launcher, const char *discord) {
    if (discord) return 1;                                  // the launcher's switch: the SDK follows it
    return !(launcher && !strcmp(launcher, "1"));           // a launcher older than 0.4.10: no switch, so no status
}

void presence_start(int (*step_aside)(int hold)) {
    static int32_t started;
    if (plat_xchg(&started, 1)) return;
    g_step_aside = step_aside;
    // mkw-recomp's own status steps aside while the mod runs, whatever the launcher's switch says
    int held = step_aside ? step_aside(1) : -1;
    char launcher[8], discord[8];
    const int has_launcher = plat_getenv("INFINITY_LAUNCHER", launcher, sizeof launcher);
    const int has_discord = plat_getenv("INFINITY_DISCORD", discord, sizeof discord);
    if (!presence_wanted(has_launcher ? launcher : NULL, has_discord ? discord : NULL)) {
        mkwmp_log("presence: off: this Infinity Launcher has no switch for it (older than 0.4.10: no INFINITY_DISCORD)");
        return;
    }
    if (!plat_thread_start(loop, NULL)) {
        mkwmp_log("presence: no thread: no Discord status");
        return;
    }
#ifdef INFINITY_SHOW_DETAILS
    const char *sdk = "the Infinity SDK shows it (the launcher's switch, INFINITY_DISCORD)";
#else
    const char *sdk = "this Infinity SDK has no Discord status yet: only logged";
#endif
    mkwmp_log("presence: on: %s; mkw-recomp's own status %s", sdk,
              held >= 0 ? "steps aside while the mod runs" : "stays as MKW_DISCORD says (no \"presence\" extension)");
}
