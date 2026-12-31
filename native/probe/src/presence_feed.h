// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// What the game shows, as the presence (presence.h, the player's Discord status) reads it: a few atomics the game's hooks
// write and one thread reads. Writers only compare names and store numbers: no lock, no file, no log, no allocation,
// so they are safe on the game's threads. In every build (the core): the hooks that feed it are there too; only the
// plugin reads it.
//
// Sources:
//   - the files the game opens (npln.c's nn::fs::OpenFile override): menus, a race and its course, a Grand Prix's road,
//     Grand Prix / Knockout Tour / Time Trial / battle. The same file names mkw-recomp's own presence reads
//     (runtime/core/presence/presence.c, MIT): Layout/MenuCupSelect_*, Env/Race_<course>_*, Env/InterStage*_<A>To<B>_*,
//     Movie/*Op.webm, Movie/*_OP.webm, AI/RaceTimeAttack*, *RaceIntro*_TA.bwav, StaffGhost/*.ghost.zs,
//     Env/BalloonBattle_*, Env/CoinBattle_*.
//   - the course vote's frames (coursevote.c): the four options, while the vote runs.
//   - the online race rule's frames (raceend.c): the racers, and the local player's place once the game ranked it.
//   - the seat server's answers (seatd.c): queued or seated, the room's kind, state, players and capacity.
#ifndef MKWMP_PRESENCE_FEED_H
#define MKWMP_PRESENCE_FEED_H

#include <stdint.h>

enum {   // what the files say the player chose (until the menus come back)
    PFEED_MODE_NONE, PFEED_MODE_GRAND_PRIX, PFEED_MODE_KNOCKOUT, PFEED_MODE_TIME_TRIAL, PFEED_MODE_BATTLE
};
enum { PFEED_SCENE_START, PFEED_SCENE_MENUS, PFEED_SCENE_RACE };
enum { PFEED_COURSE_MAX = 40 };   // an internal name ("MooMooFarm", "ToadFactoryToChocoMountain")

// A file the game opens (any thread, the game's included).
void pfeed_file_opened(const char *path);
// The course vote ran a frame with these options (0: none yet). The game's thread.
void pfeed_vote(const uint32_t opt[4]);
// An online race rule ran a frame: racers in it (0: unknown), and the local player's place, 1 the first (0: not ranked).
void pfeed_race(uint32_t racers, uint32_t place);
// The seat server's last answer. state: SEATD_SEAT_*; kind ("race", "battle", "survival", "match") and room_state
// ("waiting", "racing", "choosing") as the seat server says them, NULL or "" when it says none. Any thread.
void pfeed_seat(int state, int position, int total, int room_players, int capacity, const char *kind,
                const char *room_state);

typedef struct {
    uint32_t now;                    // plat_ms() when read (the times below are of the same clock, truncated to 32 bits)
    int scene, mode;                 // PFEED_SCENE_*, PFEED_MODE_*
    char course[PFEED_COURSE_MAX];   // the race's internal name from its files ("" none); a road: "<A>To<B>"
    int road;                        // course is a road between two courses (Env/InterStage*)
    uint32_t vote[4], vote_at;       // the last vote frame's options, and when (0: never)
    uint32_t racers, place, race_at; // the last online race frame's, and when (0: never)
    int seat, position, total, room_players, capacity;
    char kind[16], room_state[16];
    uint32_t changes;                // moves with every change of the above but the times
} PresenceFeed;

void pfeed_read(PresenceFeed *out);

// ---- pure logic (tests/test_presence.c)
// The course a road leads from and to: "ToadFactoryToChocoMountain" -> "ToadFactory", "ChocoMountain". The "To" between
// two courses follows a lowercase letter or a digit and comes before a capital ("ToadFactory" starts with To). 0 when
// there is none.
int pfeed_split_road(const char *road, char *from, int from_cap, char *to, int to_cap);

#endif
