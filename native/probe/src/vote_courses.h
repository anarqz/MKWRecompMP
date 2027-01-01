// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Games 1.8.0's and 1.9.0's areas, their race layouts and the roads between them (vote_courses.c, written by
// tools/vote/gen_vote_courses.py): what the course vote the host writes picks from (coursevote.h).
#ifndef MKWMP_VOTE_COURSES_H
#define MKWMP_VOTE_COURSES_H

#include <stdint.h>

enum { VOTE_AREA_COUNT = 30, VOTE_ROAD_COUNT = 202, VOTE_MAX_LAYOUTS = 6 };

struct vote_area {
    uint8_t n;                          // layouts
    uint32_t id[VOTE_MAX_LAYOUTS];      // race ids: [0] the base layout (NormalCourse[0]), then the added ones
    uint8_t weight[VOTE_MAX_LAYOUTS];   // the game's weight of each added layout (100 when the game gives none)
};
struct vote_road {
    uint32_t id;                        // the road's race id (InterStage*)
    uint8_t from, to;                   // the areas it joins (indexes into VOTE_AREAS)
};

// Per build: the same areas in the same order, with that build's layouts (1.9.0 added some). The roads are the same.
extern const struct vote_area VOTE_AREAS_180[VOTE_AREA_COUNT];
extern const struct vote_area VOTE_AREAS_190[VOTE_AREA_COUNT];
extern const struct vote_road VOTE_ROADS[VOTE_ROAD_COUNT];

#endif
