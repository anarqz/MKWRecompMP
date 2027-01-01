// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The player's Discord status: what they do in the game, in the menu language, through the Infinity SDK
// (infinity_discord: "Playing Mario Kart World", the game's cover from Infinity's site, two lines, a clock, the room's
// size). The SDK talks to the Discord app on this computer; nothing goes through a server. The switch is the Infinity
// launcher's, for every game (INFINITY_DISCORD=0 turns it off; the SDK reads it): the mod has none of its own.
//
// A thread of its own reads the feed the game's hooks write (presence_feed.h) once a second, makes the texts
// (presence_compose) and hands them to the SDK when they changed; the SDK sends Discord at most one change every 4 s.
// While the mod runs, mkw-recomp's own, plainer status steps aside (its "presence" extension, mkw_presence.h), also
// when the launcher's switch is off: the player turned the status off, not just the mod's.
//
// Never another player's name or a room's code in the texts (the SDK's rule): what the player does, the course, the
// place, the room's kind and size.
#ifndef MKWMP_PRESENCE_H
#define MKWMP_PRESENCE_H

#include <stdint.h>

#include "presence_feed.h"

// Starts the thread (once). step_aside: mkw-recomp's "presence" extension's (NULL: an older runtime without one).
void presence_start(int (*step_aside)(int hold));
// Whether the status is shown, from the environment the game got (NULL: not set). INFINITY_DISCORD set ("1" or "0"):
// the player's choice in the Infinity Launcher (0.4.10 and later), which the SDK follows. INFINITY_LAUNCHER "1" with no
// INFINITY_DISCORD: an older launcher, which has no switch for it, so no status (Alex, 2027-01-01). Neither: no launcher,
// on.
int presence_wanted(const char *launcher, const char *discord);

// ---- pure logic (tests/test_presence.c)
enum { PRESENCE_TEXT = 128 };   // Discord's limit, in bytes
enum {
    PRESENCE_START, PRESENCE_MENUS, PRESENCE_OFFLINE_RACE, PRESENCE_SEARCHING, PRESENCE_LOBBY, PRESENCE_VOTING,
    PRESENCE_RACING, PRESENCE_FINISHED
};

typedef struct {
    int phase;                        // PRESENCE_*
    char details[PRESENCE_TEXT];      // the first line
    char state[PRESENCE_TEXT];        // the second
    char image_text[PRESENCE_TEXT];   // when somebody points at the picture
    int64_t start;                    // Unix seconds the clock counts from (0: none)
    uint32_t party_size, party_max;
} PresenceText;

// What compose keeps between calls: when the phase began (the clock), and the last race's place and course (for
// "Finished 3rd on ..." while the lobby waits for the next vote).
typedef struct {
    int phase;
    int64_t since;
    uint32_t place;
    char course[64];
    uint32_t race_seen;
} PresenceMemory;

// online: the game is online (probe_online). course_id: the online course now or last raced (coursevote_raced_now; 0
// unknown). now_unix: the wall clock, for the clock's start. language: the menu language ("en", "pt-BR"...).
void presence_compose(const PresenceFeed *f, int online, uint32_t course_id, int64_t now_unix, const char *language,
                      PresenceMemory *m, PresenceText *out);
// A place as the language writes it: "1st", "2nd", "3rd", "11th", "22nd" in English; the catalog's "%d." style else.
void presence_place(uint32_t place, const char *language, char *out, int cap);
// The name a course has in the status: from its online id, else from the file's internal name ("MooMooFarm", a road
// "ToadFactoryToChocoMountain" -> "Toad's Factory to Choco Mountain"). "" when neither is known.
void presence_course_name(uint32_t id, const char *internal, int road, char *out, int cap);
// dst = src cut to fit cap bytes, never inside a UTF-8 character.
void presence_cut(char *dst, int cap, const char *src);

#endif
