// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The course vote of online races (games 1.9.0 and 1.8.0; read in both builds' disassembly 2026-12-15/16, not proven
// live yet).
//
// Online, the mesh host's game draws the four options in one call (the enter 0x1d25850 of the node
// AIGlobalSeqSendVoteElection, through the generator 0x2467280) and sends them to everyone. (The other caller,
// AIGlobalSeqVoteCourse, draws only when the game is not in a session.) It leaves out (0x2468990) what its lists of
// recent races name: the last 24 raced courses (g + 0x1f8), and every neighbour on the map of the last 7 destinations
// (g + 0x1e8). With the roads between the courses (202) that leaves plenty. With Classic VS (on online from 2.0.8 to
// 2.0.14) every race is on one of the 30 courses themselves: after some eight races 0 to 4 are left for 4 options, a slot
// that gets none keeps what it held, and a lobby races the same few over and over. So Classic VS was off online in 2.0.15
// to 2.0.18, on for 2 races in 3 in 2.0.19 and 2.0.20 (hacks.h), and off again from 2.0.21 (below).
//
// What 2.0.13 and 2.0.14 did about it, for who tries again with Classic VS on: during the call, cut the raced list to the
// newest 16 and the destinations to the newest one (where the lobby is now). 2.0.13 did it in VoteCourse (no effect
// online), 2.0.14 only when the newest entries of both lists were equal, which never is: the raced list holds courses
// (Race_AirshipFortress_A_00), the other the areas they are in (AirshipFortress_00, 0xca4e20). Emptying the lists is
// worse (the game prefers courses at a certain distance and goes back and forth between a few), and at least 9 courses
// must be left: the game skips up to 5 per option at random.
// From 2.0.19 to 2.0.20, 2 races in 3 were on the courses themselves (mixed Classic VS, hacks.h) and every draw of the
// host left out only the newest 8 races. From 2.0.21 to 2.1.1 the races were the game's own again (intermissions, the
// user's decision of 2026-12-23) and so was the host's first draw. From 2.1.2 to 2.1.16 mixed Classic VS was on again
// (the user's decision of 2026-12-28: about 1 race in 3 an intermission, and Random always 3 laps), and with it the
// 2.0.19 draws. From 2.2.0 the host writes the vote (below) and its first draw is the game's own again. A draw that left an option empty is done again with the newest COURSEVOTE_KEEP_RACED races
// and destinations, then one (below). Only a list's head and count change, never a
// course in it, and they are put back after it, for the game's other readers.
//
// Random (2.0.21). The fourth option is Random. In 1.0.0 it is a course of its own, drawn without the pull towards the
// other three (0x2469800 with its third argument 1): a course far away, raced for 3 laps. 1.8.0 and 1.9.0 then roll 0..3
// and copy that option's 12 bytes over it (1.9.0 0x2467ecc..0x2467f20, 1.8.0 0x2436b6c..0x2436bc0; 1.0.0 has no such
// step, read in the three builds 2026-12-23): 3 times in 4 Random is one of the three shown, mostly the road to it, an
// intermission. Every option is written the same way (type 0, the race at +4 and +8), so a copy is the one thing that
// tells without a table: Random's 12 bytes equal another option's. The copy is a direct call, out of the plugin API's reach; so the
// host, when its SendVoteElection draw (and send) has a copied Random, draws and sends again (the message is the same as
// for an empty option; SendVoteElection is several steps before the vote opens, and the game keeps the last message),
// up to COURSEVOTE_RANDOM_TRIES times. Not in a new host's draw inside the vote (below): the guests there take the
// first full set. Only the host needs this version; the others take the options it sends. Not proven live yet: that
// the guests keep the last of several full sets.
// Why a Random of the game's own is always 3 laps (1.9.0, read 2026-12-28): an option's +4 is the race itself. Options
// 0..2 come from the current area's routes (0x2469390 -> 0x1dd9ad0: its CourseEx, the InterStage roads to its
// neighbours), so they are intermissions. Random takes a far area from the distance-scored list (0x2469800) and one of
// that area's courses (0x1dd9af0, kept only when 0xca6fd0 says it is a course race), so it is 3 laps until the copy
// step puts a road over it. The arguments' bit 0 (0x24673c4, 0x2467ec8) skips the copy; the plain draw passes 0, a
// room's way (0x2467270) 1 when its course rule is 3 (read 2027-01-01).
// 2.0.21 drew again up to 8 times and left 1 vote in 10 with the copy; players saw RANDOM give an intermission
// (2026-12-28, two videos). 2.1.2 draws up to 24 times. The game seeds the draw's exclusions from the clock
// (0xcf4af0), so a draw cannot be found first and repeated, and its send (0x1d25c50) takes 3 arguments on the stack,
// which the plugin API cannot pass; so the draw is done again, as before.
//
// The vote never stands still without options (the frozen track vote of 2026-12-15: "I cannot choose", "racing in the
// void"). A guest waits in AIGlobalSeqVoteCourse's update until it has all four options (0x246a0b0), without end. The
// host does not: it votes on what is there, then waits in the roulette for votes nobody can cast, gives up after about a
// minute and leaves, and the next host does the same. Options are missing when
//   - a host draws for the first time with fewer than four courses left: a slot that gets none keeps what it held, which
//     is nothing yet (a lobby's host of many votes has the last vote's there). The draw is done again with less left out;
//   - the host is gone before its options arrived (its connection was failing). A host that finds itself in the vote
//     without options, and did not draw for it, runs SendVoteElection's enter again: the game draws, and sends to
//     everyone. That is also the next host after that one, and a game that became the host just before the vote.
// In the room's script (PrivateRoom.module) SendVoteElection comes several steps before the vote, on every game, and
// VoteCourse keeps a message that comes before it runs: in a normal vote the options are there when it opens, and a game
// that becomes the host after its own SendVoteElection never sends any.
// Read in the code and fits the server's log of four frozen votes; not seen in a running game yet.
//
// The vote the host writes (2.2.0; the community's decision of 2027-01-01, Normality: "every race has 2 classic tracks
// and 1 intermission", Random always a course, and the layouts added in 1.8.0/1.9.0 as often as the base ones). Mixed
// Classic VS (2.1.2 to 2.1.16) is gone: MKW_CLASSIC_VS stays off online for everyone, and the kind of each race is in
// its option's race id, which the message carries ((type, id) per option; 0x1d25c50) and every game races (a course id
// is laps, as the game's own Random always was). After the game's own draw and send the host writes:
//   - one road of the three the game drew (the current area's CourseEx roads, as the game shows them), the intermission;
//   - for the other two slots (2.2.1) one course in a destination of the other roads (what Classic VS showed there) and
//     one from anywhere, an area with added layouts twice as likely; no area raced lately (COURSEVOTE_KEEP_RACED) nor
//     shown in the host's last COURSEVOTE_OFFERED_VOTES votes while others are left (a destination like that gives its
//     place to one from anywhere); the layout: the base one half the time, the added ones the other half by the
//     game's weights (2.2.0 had only the community's batch 1 there);
//   - the road: one whose destination no other road shares, and neither raced lately nor shown lately when one can;
//   - Random: the game's own when it is a course of an area not shown (it draws only AdditionalCourseAttachments:
//     0x1dcd200 without its flag, so it is where the added layouts come from today), else an added layout of another
//     area by the game's weights;
// then calls the send again with them (its 3 stack arguments below the guest's sp: guest_scratch). Both receivers
// (0x953df0, 0x782420) overwrite the options, so the guests keep the second set, as 2.1.2's redraws relied on. The
// table of areas, layouts and roads is vote_courses.c (per build; the servers keep 1.8.0 and 1.9.0 apart); a draw it
// does not know leaves the game's vote. Only the plain draw: the enter's other ways (another rule's vote, mode 5/6/7;
// a room whose course rule skips roads) stay the game's. The host's own vote node is set to the same ids (own_vote).
// In an Alpha build the 2.1.x guests' rule: no road while a 2.1.x guest would have Classic VS on (coursevote_no_road),
// since what that guest races for a road id is not known. Not proven live yet: the second send, the guests and the
// host showing a B layout in slots 0..2.
//
// A lobby has it while its host has this version. Only online. Nothing is written to a file or the log on the game's
// thread.
#ifndef MKWMP_COURSEVOTE_H
#define MKWMP_COURSEVOTE_H

#include "gameaddrs.h"
#include "recomp.h"

#include <stdint.h>

enum {
    COURSEVOTE_GRACE_MS = 3000,    // a host without options waits this long for its own draw or a late message
    COURSEVOTE_DREW_MS = 60000,    // a draw this recent is this vote's
    COURSEVOTE_KEEP_RACED = 8,     // the newest races a repeated draw leaves out (at least 9 courses must be left)
    COURSEVOTE_RANDOM_TRIES = 24,  // draws again for a copied Random: (3/4)^24, 1 vote in 1000, keeps the copy (4 on average)
    COURSEVOTE_OFFERED_VOTES = 2,  // the host's last votes whose courses the next one avoids (2.2.1; at most 4)
};

// Hook both nodes (1: at least the draw). Call once the game's code is loaded, while hooks can still go in.
int coursevote_install(const struct game_addrs *a);
// This game's list of raced courses (g + cv_raced): its newest entry (the course of the race now or last raced, the one
// every player of that race loaded) and `pushes`, its head and count, which change with every course the game adds,
// also the same course again. 1 when read; 0 before coursevote_install succeeded, while a draw has the list cut, when
// two reads in a row differ (torn by the game's thread) or the list is unreadable. Any thread (reads only, each
// pointer checked).
int coursevote_raced_now(uint32_t *newest, uint32_t *pushes);

// The vote button's Random card with "Classic Track" on it (2.2.0): the texture the mod adds to the RomFS as
// Layout/<COURSEVOTE_CARD>.Nin_Ounce_NVN2.bntx.zs (romfs/manifest.tsv; tools/vote/make_random_card.py --name). The vote
// page asks for it on its Random button on the plain way; everywhere else the game's C_Random stays.
#define COURSEVOTE_CARD "C_RndCls"

// ---- pure logic (tests/test_coursevote.c) --------------------------------------------------------------------------
// A list of the game: u32 *items +0, s32 capacity +8, s32 head +0xc, s32 count +0x10; entry i (0 the oldest) is at
// (head + i) mod capacity. A full list drops its oldest entry for a new one (0xca4f10).
struct coursevote_cut {
    int on;                      // the list was cut
    int32_t head, count;         // before
    int32_t cut_head, cut_count; // after the cut
};
// The newest entry; 0 when the list is empty or not one this code understands.
uint32_t coursevote_newest(const uint8_t *list);
// head << 8 | count: changes with every entry added (a full list moves its head); 0 for a list that makes no sense.
uint32_t coursevote_pushes(const uint8_t *list);
// Keep the newest `keep` entries. Does nothing (on = 0) with no more than that, or with a list that makes no sense.
void coursevote_cut(uint8_t *list, int keep, struct coursevote_cut *u);
// Undo it, with what the game added meanwhile kept as the newest entries. A list that was cleared meanwhile stays.
void coursevote_uncut(uint8_t *list, const struct coursevote_cut *u);
// The option (0..2) whose 12 bytes Random (opt[3]) copies; -1 when it copies none, has no course (+4 is 0) or an
// option is missing (NULL).
int coursevote_random_copy(const uint8_t *const opt[4]);

// The vote the host writes, from the game's own draw (draw[0..2] the current area's roads, draw[3] its Random) and the
// newest raced ids (recent, newest first), and `offered`, the areas (a mask of area indices) the host's last votes
// showed: opt[] the four race ids, road the slot (0..2) of the intermission (-1 with no_road), random_game 1 when
// Random is the game's own, shown the areas slots 0..2 show (a road: its destination), for the next votes' `offered`.
// build: GAME_180 or GAME_190 (their tables). rng: xorshift32 state. 1 when composed; 0 when the draw is not the
// current area's roads in that build's table (the game's vote stays).
struct coursevote_plan {
    uint32_t opt[4];
    int road, random_game;
    uint32_t shown;
};
int coursevote_compose(int build, const uint32_t draw[4], const uint32_t *recent, int n_recent, uint32_t offered,
                       int no_road, uint32_t *rng, struct coursevote_plan *out);
// The areas of the host's last COURSEVOTE_OFFERED_VOTES votes (their plans' `shown`), for coursevote_compose
struct coursevote_offered {
    uint32_t shown[4];
    int next;
};
uint32_t coursevote_offered_mask(const struct coursevote_offered *o);
void coursevote_offered_add(struct coursevote_offered *o, uint32_t shown);
// The 2.1.x guests' rule: 1 when a vote must have no road, i.e. transition is on and a 2.1.x guest would have Classic VS
// on after last_raced (2.1.2's hash; 0, nothing raced yet, counts as on).
int coursevote_no_road(int transition, uint32_t last_raced);

#endif
