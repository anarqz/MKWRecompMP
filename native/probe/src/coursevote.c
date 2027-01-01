// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
#include "coursevote.h"

#include "diag.h"
#include "guesthook.h"
#include "log.h"
#include "plat.h"
#include "presence_feed.h"
#include "vote_courses.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifndef MKWMP_VERSION
#define MKWMP_VERSION "dev"
#endif

enum { L_ITEMS = 0, L_CAP = 8, L_HEAD = 0xc, L_COUNT = 0x10, MAX_CAP = 64, OPTIONS = 4 };

static const struct game_addrs *g_a;
static uint64_t g_orig_draw, g_orig_vote;

static int32_t rds32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static void wr32(uint8_t *p, int32_t v) { memcpy(p, &v, 4); }
static uint8_t *at(uint64_t addr) { return (uint8_t *)(uintptr_t)addr; }

static int sane(const uint8_t *list) {
    if (!list || !rd64(list + L_ITEMS)) return 0;
    int32_t cap = rds32(list + L_CAP), head = rds32(list + L_HEAD), count = rds32(list + L_COUNT);
    return cap > 0 && cap <= MAX_CAP && head >= 0 && head < cap && count >= 0 && count <= cap;
}

uint32_t coursevote_newest(const uint8_t *list) {
    if (!sane(list) || !rds32(list + L_COUNT)) return 0;
    int32_t i = (rds32(list + L_HEAD) + rds32(list + L_COUNT) - 1) % rds32(list + L_CAP);
    return rd32(at(rd64(list + L_ITEMS)) + 4 * (size_t)i);
}

uint32_t coursevote_pushes(const uint8_t *list) {
    if (!sane(list)) return 0;
    return (uint32_t)rds32(list + L_HEAD) << 8 | (uint32_t)rds32(list + L_COUNT);
}

void coursevote_cut(uint8_t *list, int keep, struct coursevote_cut *u) {
    memset(u, 0, sizeof *u);
    if (keep < 1 || !sane(list)) return;
    u->head = rds32(list + L_HEAD), u->count = rds32(list + L_COUNT);
    if (u->count <= keep) return;
    u->cut_head = (u->head + u->count - keep) % rds32(list + L_CAP), u->cut_count = keep;
    wr32(list + L_HEAD, u->cut_head), wr32(list + L_COUNT, u->cut_count);
    u->on = 1;
}

void coursevote_uncut(uint8_t *list, const struct coursevote_cut *u) {
    if (!u->on || !sane(list)) return;
    int32_t cap = rds32(list + L_CAP), added = rds32(list + L_COUNT) - u->cut_count;
    if (rds32(list + L_HEAD) != u->cut_head || added < 0) return;   // cleared or rewritten by the game: its own now
    int32_t head = u->head, count = u->count + added;
    if (count > cap) head = (head + count - cap) % cap, count = cap;   // the added ones took the oldest ones' places
    wr32(list + L_HEAD, head), wr32(list + L_COUNT, count);
}

int coursevote_random_copy(const uint8_t *const opt[4]) {
    enum { SIZE = 12 };   // type +0, course +4 and +8 (0x2467eb8, 0x2467ecc..0x2467f20)
    if (!opt || !opt[3] || !rd32(opt[3] + 4)) return -1;
    for (int i = 0; i < 3; i++)
        if (opt[i] && !memcmp(opt[i], opt[3], SIZE)) return i;
    return -1;
}

// ---- the vote the host writes (coursevote.h): pure, on the tables of vote_courses.c
static uint32_t next_rng(uint32_t *s) {   // xorshift32
    uint32_t x = *s ? *s : 0x9e3779b9u;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return *s = x;
}

static const struct vote_area *areas_for(int build) {
    return build == GAME_190 ? VOTE_AREAS_190 : build == GAME_180 ? VOTE_AREAS_180 : NULL;
}

static int road_of(uint32_t id) {
    for (int i = 0; id && i < VOTE_ROAD_COUNT; i++)
        if (VOTE_ROADS[i].id == id) return i;
    return -1;
}

static int area_of(const struct vote_area *ar, uint32_t id) {   // the area of a course (a race layout), -1 for none
    for (int a = 0; id && a < VOTE_AREA_COUNT; a++)
        for (int k = 0; k < ar[a].n; k++)
            if (ar[a].id[k] == id) return a;
    return -1;
}

// One layout of area a: shown = the two courses (2.2.1: the base layout half the time, the added layouts the other half
// by the game's weights), else Random's (the added layouts by the game's weight, as 0x1dcd200 draws them; the base
// layout when the area has none)
static uint32_t pick_layout(const struct vote_area *ar, int a, int shown, uint32_t *rng) {
    uint32_t w[VOTE_MAX_LAYOUTS], total = 0, added = 0;
    for (int k = 1; k < ar[a].n; k++) added += ar[a].weight[k];
    for (int k = 0; k < ar[a].n; k++) {
        w[k] = shown ? (k ? ar[a].weight[k] : added ? added : 100u) : (k ? ar[a].weight[k] : ar[a].n == 1 ? 100u : 0u);
        total += w[k];
    }
    if (!total) return ar[a].id[0];
    uint32_t r = next_rng(rng) % total;
    for (int k = 0; k < ar[a].n; k++) {
        if (r < w[k]) return ar[a].id[k];
        r -= w[k];
    }
    return ar[a].id[0];
}

// An area of `among` (a mask) not in `used`, in tiers: first one neither raced lately (`recent`) nor offered in the
// host's last votes (`offered`), then one not raced lately, then any. with_added: 1 (Random's kind) takes an area
// with added layouts first of all; 2 (the course from anywhere) makes such an area twice as likely; 0 picks evenly.
// -1 when every area of `among` is used.
static int pick_area(const struct vote_area *ar, uint32_t among, uint32_t used, uint32_t recent, uint32_t offered,
                     int with_added, uint32_t *rng) {
    for (int pass = 0; pass < 4; pass++) {
        int cand[VOTE_AREA_COUNT];
        uint32_t w[VOTE_AREA_COUNT], total = 0;
        int n = 0;
        for (int a = 0; a < VOTE_AREA_COUNT; a++) {
            if (!(among >> a & 1) || used >> a & 1) continue;
            if (pass < 1 && offered >> a & 1) continue;
            if (pass < 3 && recent >> a & 1) continue;
            if (pass < 2 && with_added == 1 && ar[a].n < 2) continue;
            cand[n] = a, w[n] = with_added == 2 && ar[a].n > 1 ? 2u : 1u, total += w[n], n++;
        }
        if (!n) continue;
        uint32_t r = next_rng(rng) % total;
        for (int i = 0; i < n; i++) {
            if (r < w[i]) return cand[i];
            r -= w[i];
        }
    }
    return -1;
}

// The area a race leaves you in: a course's own, a road's destination; -1 for an id the table does not know
static int area_after(const struct vote_area *ar, uint32_t id) {
    int a = area_of(ar, id), rd = a < 0 ? road_of(id) : -1;
    return a >= 0 ? a : rd >= 0 ? VOTE_ROADS[rd].to : -1;
}

int coursevote_compose(int build, const uint32_t draw[4], const uint32_t *recent, int n_recent, uint32_t offered,
                       int no_road, uint32_t *rng, struct coursevote_plan *out) {
    memset(out, 0, sizeof *out);
    out->road = -1;
    const struct vote_area *ar = areas_for(build);
    if (!ar || !draw) return 0;
    int known = 0;   // a draw with no race the table knows is another kind of vote (battle arenas, say): the game's own
    for (int i = 0; i < OPTIONS; i++) known |= area_after(ar, draw[i]) >= 0;
    if (!known) return 0;
    uint32_t lately = 0;
    for (int i = 0; recent && i < n_recent; i++) {   // the areas of the races lately: courses, and where roads led
        int a = area_after(ar, recent[i]);
        if (a >= 0) lately |= 1u << a;
    }
    // Where the lobby is: the start of the game's own roads. The game's draw is not always three roads of one area
    // (2.2.2's reports: hosts whose draw this table refused, so the game's own vote went out, with 2 or 3 intermissions):
    // then the area is where the last race ended, if a drawn road leaves it, else the first drawn road's start, else
    // where the last race ended; none (Rainbow Road has no road, or nothing known): no intermission, three courses.
    int r[3], n_drawn = 0, here = recent && n_recent > 0 ? area_after(ar, recent[0]) : -1, from = -1;
    for (int i = 0; i < 3; i++) {
        r[i] = road_of(draw[i]);
        if (r[i] < 0) continue;
        n_drawn++;
        if (from < 0 || VOTE_ROADS[r[i]].from == here) from = VOTE_ROADS[r[i]].from;
    }
    if (from < 0) from = here;
    const int whole = n_drawn == 3 && VOTE_ROADS[r[1]].from == VOTE_ROADS[r[0]].from &&
                      VOTE_ROADS[r[2]].from == VOTE_ROADS[r[0]].from;   // as 2.2.1 knew it
    uint32_t road_to = 0;   // every destination of the area's roads (the table's)
    for (int i = 0; from >= 0 && i < VOTE_ROAD_COUNT; i++)
        if (VOTE_ROADS[i].from == from) road_to |= 1u << VOTE_ROADS[i].to;
    if (!road_to) no_road = 1;
    uint32_t used = from >= 0 ? 1u << from : 0, beside = 0;
    if (whole) {
        int to[3] = {VOTE_ROADS[r[0]].to, VOTE_ROADS[r[1]].to, VOTE_ROADS[r[2]].to};
        if (!no_road) {   // the intermission: one of the three roads, one whose destination the other two do not share
                          // and, better still, neither raced lately nor offered in the host's last votes (2.2.1)
            int k = (int)(next_rng(rng) % 3u), found = 0;
            for (int pass = 0; pass < 2 && !found; pass++)
                for (int t = 0; t < 3; t++) {
                    int j = (k + t) % 3, o1 = (j + 1) % 3, o2 = (j + 2) % 3;
                    if (to[j] == to[o1] || to[j] == to[o2]) continue;
                    if (!pass && (lately | offered) >> to[j] & 1) continue;
                    k = j, found = 1;
                    break;
                }
            out->road = k, out->opt[k] = draw[k];
            used |= 1u << to[k];
        }
        for (int i = 0; i < 3; i++)
            if (i != out->road) beside |= 1u << to[i];
    } else if (!no_road) {   // 2.2.3: a drawn road of the area when there is one, else one of the table's, in a slot at
                             // random; better one to a place neither raced lately nor offered in the host's last votes
        int cand[VOTE_ROAD_COUNT], slot[VOTE_ROAD_COUNT], n = 0;
        for (int pass = 0; pass < 4 && !n; pass++)
            for (int i = 0; i < (pass < 2 ? 3 : VOTE_ROAD_COUNT); i++) {
                const int rd = pass < 2 ? r[i] : i;
                if (rd < 0 || VOTE_ROADS[rd].from != from) continue;
                if (!(pass & 1) && (lately | offered) >> VOTE_ROADS[rd].to & 1) continue;
                cand[n] = rd, slot[n] = pass < 2 ? i : -1, n++;
            }
        const int pick = (int)(next_rng(rng) % (uint32_t)n);   // n > 0: road_to is not empty
        const int k = slot[pick] >= 0 ? slot[pick] : (int)(next_rng(rng) % 3u);
        out->road = k, out->opt[k] = VOTE_ROADS[cand[pick]].id;
        used |= 1u << VOTE_ROADS[cand[pick]].to;
        beside = road_to & ~(1u << VOTE_ROADS[cand[pick]].to);
    } else {
        beside = road_to;
    }
    // the courses (2.2.1): one in a destination of the other roads (what Classic VS showed there), one from anywhere;
    // which slot gets which, at random; with no_road the third one a destination again. A destination raced lately or
    // offered in the host's last votes gives its place to one from anywhere.
    const uint32_t all = (1u << VOTE_AREA_COUNT) - 1u;
    beside &= ~(lately | offered);
    int slots[3], n = 0;
    for (int i = 0; i < 3; i++)
        if (i != out->road) slots[n++] = i;
    if (n >= 2 && next_rng(rng) & 1) { int s = slots[0]; slots[0] = slots[1], slots[1] = s; }
    for (int j = 0; j < n; j++) {
        int a = j == 1 ? -1 : pick_area(ar, beside, used, lately, offered, 0, rng);
        if (a < 0) a = pick_area(ar, all, used, lately, offered, 2, rng);
        if (a < 0) return 0;
        out->opt[slots[j]] = pick_layout(ar, a, 1, rng);
        used |= 1u << a;
    }
    int ga = area_of(ar, draw[3]);   // Random: the game's own when it is a course of an area not shown (not a copy)
    if (ga >= 0 && !(used >> ga & 1)) {
        out->opt[3] = draw[3], out->random_game = 1;
    } else {
        int a = pick_area(ar, all, used, lately, 0, 1, rng);
        if (a < 0) return 0;
        out->opt[3] = pick_layout(ar, a, 0, rng);
    }
    out->shown = used & ~(from >= 0 ? 1u << from : 0u);   // the areas the three slots show (the road: its destination)
    return 1;
}

uint32_t coursevote_offered_mask(const struct coursevote_offered *o) {
    uint32_t m = 0;
    for (int i = 0; i < COURSEVOTE_OFFERED_VOTES; i++) m |= o->shown[i];
    return m;
}

void coursevote_offered_add(struct coursevote_offered *o, uint32_t shown) {
    int i = o->next < 0 || o->next >= COURSEVOTE_OFFERED_VOTES ? 0 : o->next;
    o->shown[i] = shown, o->next = (i + 1) % COURSEVOTE_OFFERED_VOTES;
}

int coursevote_no_road(int transition, uint32_t last_raced) {
    if (!transition) return 0;
    uint32_t h = last_raced;   // hacks_road_after (2.1.2 to 2.1.16): MurmurHash3's finaliser, % 3 == 0 an intermission
    h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u, h ^= h >> 16;
    return !(last_raced && h % 3 == 0);
}

// ---- what the game's thread saw, for the logging thread (no file and no log on the game's thread): lines, each slot
// taken by an atomic ticket and handed over by its `ready` flag; a full ring drops the line and counts it
enum { RING = 16 };
typedef struct {
    volatile int32_t ready;
    int32_t seq;
    char text[220];
} Line;
static Line g_ring[RING];
static volatile int32_t g_ticket, g_lost;

__attribute__((format(printf, 1, 2))) static void say(const char *fmt, ...) {
    int32_t seq = plat_inc(&g_ticket);
    Line *e = &g_ring[(uint32_t)seq % RING];
    if (plat_load(&e->ready)) { plat_inc(&g_lost); return; }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(e->text, sizeof e->text, fmt, ap);
    va_end(ap);
    e->seq = seq;
    plat_store(&e->ready, 1);
}

static void logger(void *arg) {
    (void)arg;
    int32_t lost_said = 0;
    for (;;) {
        plat_sleep_ms(500);
        for (;;) {
            Line *next = NULL;
            for (int i = 0; i < RING; i++)
                if (plat_load(&g_ring[i].ready) && (!next || g_ring[i].seq < next->seq)) next = &g_ring[i];
            if (!next) break;
            if (!strncmp(next->text, "outcome: ", 9)) {   // the host's vote outcome: a breadcrumb, then a report (diag.h)
                mkwmp_event("course vote: %s", next->text);
                diag_vote();
            } else {
                mkwmp_log("course vote: %s", next->text);
            }
            plat_store(&next->ready, 0);
        }
        int32_t lost = plat_load(&g_lost);
        if (lost != lost_said) mkwmp_log("course vote: %d line(s) not logged", lost - lost_said), lost_said = lost;
    }
}

// The node's own class (plugin API: an override sees every indirect caller of the function), while online
static int ours(uint64_t node, uint64_t vtable) { return g_a && node && probe_online() && rd64(at(node)) == vtable; }

static int online_host(Cpu *c, const struct game_addrs *a) {   // guest calls
    return (guest_call(c, a->cv_connected, 0, 0, 0, 0, 0) & 1) && (guest_call(c, a->cv_is_host, 0, 0, 0, 0, 0) & 1);
}

// Four option pointers at `at_` (8 bytes each): the courses (0: none). 1 when all four are there (the game's own test)
static int options(uint64_t at_, uint32_t out[OPTIONS]) {
    int all = 1;
    for (int i = 0; i < OPTIONS; i++) {
        uint64_t o = rd64(at(at_ + 8 * (unsigned)i));
        out[i] = o ? rd32(at(o + 4)) : 0;
        if (!out[i]) all = 0;
    }
    return all;
}

// ---- the draw. The node of this game's last SendVoteElection, when it was entered, and whether this game drew there
static struct { uint64_t node, ms; int drew; } g_send;
// The vote node in which this game has no options, since when, and its last such frame
static struct { uint64_t node, since, last; } g_wait;
static int g_again;   // inside a draw of ours: the hook only passes it on
static volatile int32_t g_drawing;   // the host's lists are cut (draw): not this game's history for other threads
static int g_send_ok;      // coursevote_install: the vote the host writes is on for this build (its guards hold)
static int g_transition;   // the 2.1.x guests' rule (coursevote_no_road): Alpha builds, MKWMP_VOTE_TRANSITION
static uint32_t g_rng;
static struct coursevote_offered g_offered;   // the areas of the votes this game wrote last (coursevote_compose)
static uint64_t g_page_ms;   // when the vote page last laid its buttons out (hook_card)
static int g_card_on;        // the page's hook is in (coursevote_install)
// The vote this game wrote and sent: its SendVoteElection node, when, and the four race ids (its own vote node checked
// against them in hook_vote)
static struct { uint64_t node, ms; uint32_t opt[OPTIONS]; int fixed; } g_auth;

// Run the node's enter with the host's raced list cut to `keep` races and its destinations to `keep_dests` (0: as they
// are). first: it is the game's own call (the original, with the registers as they came); else a call of ours.
static void draw(Cpu *c, const struct game_addrs *a, uint64_t node, int keep, int keep_dests, int first) {
    uint64_t g = rd64(at(a->re_global));
    uint8_t *raced = g ? at(rd64(at(g + a->cv_raced))) : NULL, *dests = g ? at(rd64(at(g + a->cv_dests))) : NULL;
    struct coursevote_cut r = {0}, d = {0};
    plat_store(&g_drawing, 1);   // coursevote_raced_now reads nothing while a list is cut
    if (keep && raced) coursevote_cut(raced, keep, &r);
    if (keep_dests && dests) coursevote_cut(dests, keep_dests, &d);
    if (first) guesthook_original(c, g_orig_draw);
    else {
        g_again = 1;
        guest_call(c, a->cv_enter, 1, node, 0, 0, 0);
        g_again = 0;
    }
    if (d.on) coursevote_uncut(dests, &d);
    if (r.on) coursevote_uncut(raced, &r);
    plat_store(&g_drawing, 0);
}

// Draw (and send) again until all four options have a course; the options after it
// (keep[i] races and keep_dests[i] destinations at try i)
static int draw_full(Cpu *c, const struct game_addrs *a, uint64_t node, const int *keep, const int *keep_dests, int n,
                     uint32_t opt[OPTIONS]) {
    uint64_t gen = rd64(at(node + a->cv_gen));
    for (int i = 0; gen && i < n; i++) {
        draw(c, a, node, keep[i], keep_dests[i], 0);
        if (options(gen + a->cv_options, opt)) return 1;
    }
    return 0;
}

// The option the host's Random copies (coursevote.h), -1 for none or an option that cannot be read
static int random_copy(const struct game_addrs *a, uint64_t node) {
    uint64_t gen = rd64(at(node + a->cv_gen));
    const uint8_t *opt[OPTIONS];
    for (int i = 0; i < OPTIONS; i++) {
        uint64_t o = gen ? rd64(at(gen + a->cv_options + 8 * (unsigned)i)) : 0;
        if (!o || plat_mem_readable(at(o)) < 12) return -1;
        opt[i] = at(o);
    }
    return coursevote_random_copy(opt);
}

// Draw (and send) again while Random is a copy of another option, up to COURSEVOTE_RANDOM_TRIES times. Only from the
// host's SendVoteElection, several steps before the vote opens (coursevote.h). Each draw clears the slots' courses
// first, as the first draw does, so a slot that gets none shows (and is drawn again with the lists cut) instead of
// keeping the last draw's. opt: the options after it. 1 when the last draw (the one sent last) has all four.
static int real_random(Cpu *c, const struct game_addrs *a, uint64_t node, uint32_t opt[OPTIONS]) {
    const int keep[] = {0, COURSEVOTE_KEEP_RACED, 1}, keep_dests[] = {0, 1, 1};
    int copy = random_copy(a, node), was = copy, tries = 0, full = 1;
    if (copy < 0) return 1;
    uint32_t course = opt[3];
    while (full && copy >= 0 && tries < COURSEVOTE_RANDOM_TRIES) {
        tries++;
        uint64_t gen = rd64(at(node + a->cv_gen));
        for (int i = 0; gen && i < OPTIONS; i++) {
            uint64_t o = rd64(at(gen + a->cv_options + 8 * (unsigned)i));
            if (o && plat_mem_readable(at(o)) >= 8) wr32(at(o + 4), 0);
        }
        full = draw_full(c, a, node, keep, keep_dests, 3, opt);
        copy = random_copy(a, node);
    }
    say("Random was option %d's course %08x: drawn again %d time(s), %s %08x %08x %08x %08x", was + 1, course, tries,
        !full ? "not all four:" : copy < 0 ? "Random of its own:" : "Random still a copy:", opt[0], opt[1], opt[2],
        opt[3]);
    return full;
}

// ---- the vote the host writes (coursevote.h)
static void wr64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }

// The way the enter went (gameaddrs.h cv_mode): 1 for the plain draw, or a room's draw that is as plain (its course rule
// not 3); 0 for another rule's vote or a room whose draw skips roads and Random's copy. *mode, *flags: for the log.
static int plain_way(Cpu *c, const struct game_addrs *a, uint32_t *mode, uint32_t *flags) {
    *mode = *flags = 0xffffffffu;
    uint64_t g = rd64(at(a->re_global));
    if (!g || plat_mem_readable(at(g + a->cv_flags)) < 4 || plat_mem_readable(at(g + a->cv_mode)) < 8) return 0;
    uint64_t pm = rd64(at(g + a->cv_mode));
    if (!pm || plat_mem_readable(at(pm)) < 4) return 0;
    *mode = rd32(at(pm)), *flags = rd32(at(g + a->cv_flags));
    if (*mode == 5 || *mode == 6 || *mode == 7) return 0;
    if (!(*flags >> 13 & 1)) return 1;
    uint64_t room = guest_call(c, a->cv_room_b, 1, guest_call(c, a->cv_room_a, 0, 0, 0, 0, 0), 0, 0, 0);
    return !room || plat_mem_readable(at(room + a->cv_room_rule)) < 4 || rd32(at(room + a->cv_room_rule)) != 3;
}

// The game's send of the options, as the enter calls it (gameaddrs.h cv_send): its three stack arguments and the two
// values they point to on the guest's stack, below its sp (guest_scratch), for the length of the call
static void send_options(Cpu *c, const struct game_addrs *a, uint64_t node) {
    uint64_t gen = rd64(at(node + a->cv_gen)), o[OPTIONS];
    for (int i = 0; i < OPTIONS; i++) o[i] = rd64(at(gen + a->cv_options + 8 * (unsigned)i));
    uint64_t ctx = guest_call(c, a->cv_ctx, 1, node, 0, 0, 0);
    uint64_t clock = rd64(at(rd64(at(a->cv_time_obj))));
    uint64_t t = guest_call(c, a->cv_time_a, 2, clock, ctx, 0, 0);
    int32_t off = (int32_t)guest_call(c, a->cv_time_b, 0, 0, 0, 0, 0);
    uint64_t saved;
    uint8_t *s = guest_scratch(c, 48, &saved);
    wr64(s, o[3]), wr64(s + 8, o[3] + 4), wr64(s + 16, (uint64_t)(uintptr_t)(s + 32));
    wr32(s + 24, (int32_t)0x92a5f285u), wr32(s + 28, 0), wr64(s + 32, (t + (uint64_t)(int64_t)off) / 1000u);
    g_rt.call(c, a->cv_send, 8, ctx, (uint64_t)(uintptr_t)(s + 24), o[0], o[0] + 4, o[1], o[1] + 4, o[2], o[2] + 4);
    guest_scratch_end(c, saved);
}

// The host's newest raced ids, newest first (at most COURSEVOTE_KEEP_RACED), and the newest one in *last (0: none)
static int read_recent(const struct game_addrs *a, uint32_t recent[COURSEVOTE_KEEP_RACED], uint32_t *last) {
    uint64_t g = rd64(at(a->re_global));
    const uint8_t *raced = g ? at(rd64(at(g + a->cv_raced))) : NULL;
    int n = 0;
    *last = 0;
    if (raced && sane(raced) && plat_mem_readable(at(rd64(raced + L_ITEMS))) >= 4 * (size_t)rds32(raced + L_CAP)) {
        int32_t cap = rds32(raced + L_CAP), head = rds32(raced + L_HEAD), count = rds32(raced + L_COUNT);
        const uint8_t *items = at(rd64(raced + L_ITEMS));
        for (int32_t i = count - 1; i >= 0 && n < COURSEVOTE_KEEP_RACED; i--)
            recent[n++] = rd32(items + 4 * (size_t)((head + i) % cap));
        *last = n ? recent[0] : 0;
    }
    return n;
}

// ---- the vote sent once (gameaddrs.h vl_*, 2.2.1). The game's vote send looks its message up by hash (vl_fn) before
// it reads any option; inside a draw of the host's vote that lookup writes the host's vote into the options, so the
// game's one message carries it and no guest ever sees the game's own draw. What the write needs that takes guest calls
// (the host, the way, the raced list) is got before the draw: the lookup itself calls nothing of the game's.
static uint64_t g_orig_lookup;
static int g_lookup_ok;   // coursevote_install: the lookup's hook is in
static struct {
    int on, wrote, refused, odd;   // on: this draw's full send gets the host's vote; what came of it
    uint64_t node;
    uint32_t recent[COURSEVOTE_KEEP_RACED], drew[OPTIONS], mode, flags;
    int n, no_road;
    struct coursevote_plan p;
    // what the outcome line says (2.2.2): why the send was not armed, and what the lookup saw while it was
    const char *off, *why;   // prepare's reason (NULL: armed); pend_write's last reason for not writing (NULL: none)
    int lookups, sends;      // lookups while armed; those from the vote send (x30 vl_ret)
    uint32_t hash;           // the hash the vote send's lookup had (the first one)
    uint64_t ret[3];         // the first other callers' x30 (main offsets) while armed
    int n_ret;
} g_pend;

// Before a draw (guest calls: the caller keeps its registers): whether its send gets the host's vote
static void prepare(Cpu *c, const struct game_addrs *a, uint64_t node) {
    memset(&g_pend, 0, sizeof g_pend);
    g_pend.off = !g_lookup_ok ? "no lookup hook for this build" : !g_send_ok ? "no guards for the send"
               : !online_host(c, a) ? "not the host before the game's draw"
               : !plain_way(c, a, &g_pend.mode, &g_pend.flags) ? "not the plain way before the game's draw" : NULL;
    if (g_pend.off) return;
    uint32_t last;
    g_pend.n = read_recent(a, g_pend.recent, &last);
    g_pend.no_road = coursevote_no_road(g_transition, last);
    if (!g_rng) g_rng = (uint32_t)plat_ms() * 2654435761u | 1u;
    g_pend.node = node, g_pend.on = 1;
}

// Inside the lookup, from the vote send (x30 vl_ret): its option pointers (x25, x22, x23, [x29+0x60]) are the node's;
// when all four hold a course, compose from them and write the host's vote through them. Guest memory only.
static void pend_write(Cpu *c, const struct game_addrs *a) {
    static const char *const kSlot[OPTIONS][2] = {{"option 1 is not the node's", "option 1 has no course"},
                                                  {"option 2 is not the node's", "option 2 has no course"},
                                                  {"option 3 is not the node's", "option 3 has no course"},
                                                  {"option 4 is not the node's", "option 4 has no course"}};
    const uint32_t hash = plat_mem_readable(at(c->x[1])) >= 4 ? rd32(at(c->x[1])) : 0;
    if (!g_pend.hash) g_pend.hash = hash;
    if (hash != 0x92a5f285u) { g_pend.why = "another message's lookup from the vote send"; return; }
    if (plat_mem_readable(at(c->x[29] + 0x60)) < 8) { g_pend.why = "the send's frame (x29) is not readable"; return; }
    const uint64_t gen = rd64(at(g_pend.node + a->cv_gen));
    const uint64_t reg[OPTIONS] = {c->x[25], c->x[22], c->x[23], rd64(at(c->x[29] + 0x60))};
    uint32_t opt[OPTIONS];
    for (int i = 0; i < OPTIONS; i++) {
        if (!gen || !reg[i] || plat_mem_readable(at(reg[i])) < 12 || rd64(at(gen + a->cv_options + 8 * (unsigned)i)) != reg[i]) {
            g_pend.odd = 1;   // not this node's options: left as they are
            g_pend.why = kSlot[i][0];
            return;
        }
        opt[i] = rd32(at(reg[i]) + 4);
        if (!opt[i]) { g_pend.why = kSlot[i][1]; return; }   // a slot without a course: the draw goes again, and its send
    }
    memcpy(g_pend.drew, opt, sizeof opt);
    if (!coursevote_compose(a->build, opt, g_pend.recent, g_pend.n, coursevote_offered_mask(&g_offered), g_pend.no_road,
                            &g_rng, &g_pend.p)) {
        g_pend.refused = 1;
        g_pend.why = "the draw is not one the table knows";
        return;
    }
    g_pend.why = NULL;
    for (int i = 0; i < OPTIONS; i++) {   // as the game writes every option: type 0, the race at +4 and +8
        uint8_t *o = at(reg[i]);
        wr32(o, 0), wr32(o + 4, (int32_t)g_pend.p.opt[i]), wr32(o + 8, (int32_t)g_pend.p.opt[i]);
    }
    g_pend.wrote = 1;
}

static void hook_lookup(Cpu *c) {
    const struct game_addrs *a = g_a;
    if (a && g_pend.on && !g_pend.wrote) {
        g_pend.lookups++;
        if (c->x[30] == a->vl_ret) g_pend.sends++, pend_write(c, a);
        else if (g_pend.n_ret < 3) g_pend.ret[g_pend.n_ret++] = c->x[30];
    }
    c->x[0] = guesthook_original(c, g_orig_lookup);
}

// The host's vote outcome, once per vote it hosts (2.2.2): a breadcrumb and a "vote" report (diag.h) come of it.
// how: what went out ("one message", "two messages", "the game's vote"). Short: a breadcrumb keeps CRUMB_TEXT - 1 bytes
// with "course vote: " before it. lookups a/b: lookups while armed / those from the vote send; x30: the first other
// callers' return addresses (main offsets).
static void outcome(const char *how) {
    if (g_pend.wrote) {
        say("outcome: %s: rode the game's send; lookups %d/%d", how, g_pend.lookups, g_pend.sends);
    } else if (g_pend.off) {
        say("outcome: %s: not armed: %s", how, g_pend.off);
    } else {
        char r[3][12];   // main offsets; "ext" outside main (a long number the reports would cut as an id), "-" none
        for (int i = 0; i < 3; i++) {
            const uint64_t x = g_pend.ret[i];
            if (i >= g_pend.n_ret) snprintf(r[i], sizeof r[i], "-");
            else if (x >= GUEST_MAIN(0) && x < GUEST_MAIN(0x10000000)) snprintf(r[i], sizeof r[i], "%llx",
                                                                                (unsigned long long)(x - GUEST_MAIN(0)));
            else snprintf(r[i], sizeof r[i], "ext");
        }
        say("outcome: %s: not written: %s; lookups %d/%d hash %08x x30 %s %s %s", how,
            g_pend.why ? g_pend.why : g_pend.sends ? "no reason kept" : "the send's lookup never came", g_pend.lookups,
            g_pend.sends, g_pend.hash, r[0], r[1], r[2]);
    }
}

// After a draw whose send carried the host's vote: the same bookkeeping as author's
static void pend_done(uint64_t node, uint32_t opt[OPTIONS]) {
    const struct coursevote_plan *p = &g_pend.p;
    memcpy(opt, p->opt, sizeof p->opt);
    g_auth.node = node, g_auth.ms = plat_ms(), g_auth.fixed = 0;
    memcpy(g_auth.opt, p->opt, sizeof g_auth.opt);
    coursevote_offered_add(&g_offered, p->shown);
    say("wrote the vote into the game's own send: %08x %08x %08x %08x (%s; Random %s; mode %u, flags %08x; the game "
        "drew %08x %08x %08x %08x)", p->opt[0], p->opt[1], p->opt[2], p->opt[3],
        p->road < 0 ? "no road: 2.1.x guests' Classic VS" : p->road == 0 ? "road in slot 1" :
        p->road == 1 ? "road in slot 2" : "road in slot 3", p->random_game ? "the game's" : "picked", g_pend.mode,
        g_pend.flags, g_pend.drew[0], g_pend.drew[1], g_pend.drew[2], g_pend.drew[3]);
}

// After the game's own draw and send (all four options there): write the vote (2 courses, 1 road, Random a course) into
// the node's options and send it again. 1 when written and sent; 0 leaves the game's (the caller then goes on as
// before 2.2.0). opt: the options after it.
static int author(Cpu *c, const struct game_addrs *a, uint64_t node, uint32_t opt[OPTIONS]) {
    if (!g_send_ok) return 0;
    uint32_t mode, flags;
    if (!plain_way(c, a, &mode, &flags)) {
        say("the vote is the game's: mode %u, flags %08x (another rule's, or a room's own way)", mode, flags);
        return 0;
    }
    uint64_t gen = rd64(at(node + a->cv_gen));
    uint32_t recent[COURSEVOTE_KEEP_RACED], last = 0;
    int n = read_recent(a, recent, &last);
    struct coursevote_plan p;
    int no_road = coursevote_no_road(g_transition, last);
    if (!g_rng) g_rng = (uint32_t)plat_ms() * 2654435761u | 1u;
    if (!coursevote_compose(a->build, opt, recent, n, coursevote_offered_mask(&g_offered), no_road, &g_rng, &p)) {
        say("the vote is the game's: its draw %08x %08x %08x %08x is not the current area's roads", opt[0], opt[1],
            opt[2], opt[3]);
        return 0;
    }
    for (int i = 0; i < OPTIONS; i++) {
        uint64_t o = rd64(at(gen + a->cv_options + 8 * (unsigned)i));
        if (!o || plat_mem_readable(at(o)) < 12) return 0;
    }
    for (int i = 0; i < OPTIONS; i++) {   // as the game writes every option: type 0, the race at +4 and +8
        uint8_t *o = at(rd64(at(gen + a->cv_options + 8 * (unsigned)i)));
        wr32(o, 0), wr32(o + 4, (int32_t)p.opt[i]), wr32(o + 8, (int32_t)p.opt[i]);
        opt[i] = p.opt[i];
    }
    send_options(c, a, node);
    g_auth.node = node, g_auth.ms = plat_ms(), g_auth.fixed = 0;
    memcpy(g_auth.opt, p.opt, sizeof g_auth.opt);
    coursevote_offered_add(&g_offered, p.shown);
    say("wrote and sent the vote: %08x %08x %08x %08x (%s; Random %s; mode %u, flags %08x)", p.opt[0], p.opt[1],
        p.opt[2], p.opt[3], p.road < 0 ? "no road: 2.1.x guests' Classic VS" : p.road == 0 ? "road in slot 1" :
        p.road == 1 ? "road in slot 2" : "road in slot 3", p.random_game ? "the game's" : "picked", mode, flags);
    return 1;
}

// SendVoteElection's enter: the host draws the options in this one call; on everyone else it does nothing
static void hook_draw(Cpu *c) {
    const struct game_addrs *a = g_a;
    uint64_t node = c->x[0], g = !g_again && a && ours(node, a->cv_vtable) ? rd64(at(a->re_global)) : 0;
    if (!g) { guesthook_original(c, g_orig_draw); return; }
    g_send.node = node, g_send.ms = plat_ms(), g_send.drew = 0;
    g_wait.node = 0, g_auth.node = 0;   // a new vote
    const uint8_t *raced = at(rd64(at(g + a->cv_raced)));
    uint32_t last = coursevote_newest(raced);
    int32_t n_raced = last ? rds32(raced + L_COUNT) : 0;
    if (g_lookup_ok) {   // whether the draw's send gets the host's vote (guest calls: the registers as they came after)
        Cpu was = *c;
        prepare(c, a, node);
        memcpy(c->x, was.x, sizeof c->x), c->sp = was.sp, c->pc = was.pc;
    } else {
        memset(&g_pend, 0, sizeof g_pend);
        g_pend.off = "no lookup hook for this build";
    }
    // the game's own call first (the plugin API needs c->pc as it came), with the game's own lists.
    // A slot the draw gives no course keeps what it held: last vote's course on a game that was the host before, which
    // looks like a full draw. Its course is cleared first, so the empty slot shows and is drawn again; put back on a
    // game that is not the host (whose enter draws nothing).
    uint64_t gen0 = rd64(at(node + a->cv_gen)), slot[OPTIONS] = {0};
    uint32_t held[OPTIONS] = {0};
    for (int i = 0; gen0 && i < OPTIONS; i++) {
        slot[i] = rd64(at(gen0 + a->cv_options + 8 * (unsigned)i));
        if (slot[i] && plat_mem_readable(at(slot[i])) >= 8) held[i] = rd32(at(slot[i] + 4)), wr32(at(slot[i] + 4), 0);
        else slot[i] = 0;
    }
    draw(c, a, node, 0, 0, 1);
    uint64_t ret = c->x[0], gen = rd64(at(node + a->cv_gen));
    int host = gen && online_host(c, a);
    for (int i = 0; !host && i < OPTIONS; i++)
        if (slot[i] && !rd32(at(slot[i] + 4))) wr32(at(slot[i] + 4), (int32_t)held[i]);
    if (host) {
        g_send.drew = 1;
        static const int fewer[] = {COURSEVOTE_KEEP_RACED, 1}, fewer_dests[] = {1, 1};
        uint32_t opt[OPTIONS], was[OPTIONS];
        int full = options(gen + a->cv_options, opt);
        if (!full) {
            memcpy(was, opt, sizeof was);
            full = draw_full(c, a, node, fewer, fewer_dests, 2, opt);
            say("the draw left an option empty (%08x %08x %08x %08x): drawn again, %s", was[0], was[1], was[2], was[3],
                full ? "all four are there" : "still not all four");
        }
        const uint32_t *drew = g_pend.wrote ? g_pend.drew : opt;
        say("this game is the host: the game drew %08x %08x %08x %08x after %08x (%d races listed)", drew[0], drew[1],
            drew[2], drew[3], last, n_raced);
        // the vote the host writes: in the game's own send (2.2.1), else sent after it (2.2.0: no lookup for the build,
        // or options the lookup did not know); else (another rule's vote, a draw the table does not know, no addresses
        // for the build) the game's own options with Random drawn again while it is a copy, as 2.1.2 to 2.1.16
        if (g_pend.wrote) {
            pend_done(node, opt);
            outcome("one message");
        } else {
            if (g_pend.odd) say("the game's send had other option pointers than the node's: the vote goes second");
            g_pend.on = 0;
            const int sent = full && author(c, a, node, opt);
            outcome(sent ? "two messages" : full ? "the game's vote" : "the game's vote, not all four");
            if (full && !sent) real_random(c, a, node, opt);
        }
    }
    g_pend.on = 0;
    c->x[0] = ret;
}

// ---- the vote. A guest waits in VoteCourse's update until it has all four options; a game that is the host goes on
// without them. So when the host is gone before its options arrived, nobody sends any: the next host votes on four empty
// options, the others cannot vote, and the lobby stands still.
enum { PASS, HOLD };

// Before the game's own update. HOLD: leave the update out this frame (a moment, for options that may still come).
static int before_vote(Cpu *c, const struct game_addrs *a, uint64_t node, uint64_t now) {
    uint32_t opt[OPTIONS];
    if (at(node)[a->vc_made] || options(node + a->vc_options, opt)) { g_wait.node = 0; return PASS; }
    if (g_wait.node != node || now - g_wait.last > 1000) g_wait.node = node, g_wait.since = now;
    g_wait.last = now;
    if (!online_host(c, a)) return PASS;   // a guest: the game waits by itself
    if (g_send.drew && now - g_send.ms < COURSEVOTE_DREW_MS) return PASS;   // this vote's host all along: as the game does
    if (now - g_wait.since < COURSEVOTE_GRACE_MS) return HOLD;
    unsigned waited = (unsigned)((now - g_wait.since) / 1000);
    uint64_t send = g_send.node;
    g_wait.node = 0;
    if (!send || plat_mem_readable(at(send)) < 0x60 || !ours(send, a->cv_vtable)) {
        say("this game is the host of a vote without options for %u s, and has no node to draw with", waited);
        return PASS;
    }
    // No second draw for a copied Random here: the guests are in the vote already and take the first full set
    const int keep[] = {0, COURSEVOTE_KEEP_RACED, 1}, keep_dests[] = {0, 1, 1};
    prepare(c, a, send);   // hook_vote keeps the registers
    int full = draw_full(c, a, send, keep, keep_dests, 3, opt);
    g_send.drew = 1, g_send.ms = now;
    if (g_pend.wrote) pend_done(send, opt), outcome("one message, as a new host");   // in the game's own send (2.2.1)
    else if (full) g_pend.on = 0, outcome(author(c, a, send, opt) ? "two messages, as a new host"   // sent after it: the
                                                                  : "the game's vote, as a new host");   // guests take the last full set (0x953df0)
    else outcome("the game's vote, not all four, as a new host");
    g_pend.on = 0;
    uint64_t gen = rd64(at(send + a->cv_gen));
    for (int i = 0; full && i < OPTIONS; i++) {   // what the message does on every other game (type and course)
        uint64_t from = rd64(at(gen + a->cv_options + 8 * (unsigned)i)), to = rd64(at(node + a->vc_options + 8 * (unsigned)i));
        if (to) memcpy(at(to), at(from), 8);
    }
    say("this game became the host of a vote without options for %u s: %s %08x %08x %08x %08x", waited,
        full ? "drew and sent" : "could not draw all four:", opt[0], opt[1], opt[2], opt[3]);
    return PASS;
}

// The host's own vote node: the vote this game wrote and sent, whether it came back as a message or not (unknown), so
// the host votes on (and names in its own vote message) the same race ids as everyone else
static void own_vote(Cpu *c, const struct game_addrs *a, uint64_t node, uint64_t now) {
    if (!g_auth.node || g_auth.node != g_send.node || now - g_auth.ms >= COURSEVOTE_DREW_MS || !online_host(c, a)) return;
    uint8_t *o[OPTIONS];
    for (int i = 0; i < OPTIONS; i++) {
        uint64_t p = rd64(at(node + a->vc_options + 8 * (unsigned)i));
        if (!p || plat_mem_readable(at(p)) < 8) return;
        o[i] = at(p);
    }
    int fixed = 0;
    for (int i = 0; i < OPTIONS; i++)
        if (rd32(o[i]) || rd32(o[i] + 4) != g_auth.opt[i]) wr32(o[i], 0), wr32(o[i] + 4, (int32_t)g_auth.opt[i]), fixed = 1;
    if (fixed && !g_auth.fixed) {
        g_auth.fixed = 1;
        say("this game's own vote had other options than the ones it sent: set to them");
    }
}

// ---- the Random card on the vote's buttons (gameaddrs.h vp_*): the game's card with "Classic Track" on it
// (COURSEVOTE_CARD, an added RomFS file: tools/vote/make_random_card.py). The page lays its buttons out and asks C_Random
// for the Random one; right after, on the plain way (Random a course there), the same holder is asked for ours, which
// drops the game's request. Only this page's buttons: the roulette's grid keeps C_Random.
static uint64_t g_orig_card;

static void card(Cpu *c, const struct game_addrs *a, uint64_t page) {
    uint32_t mode, flags;
    if (!plain_way(c, a, &mode, &flags)) return;
    if (plat_mem_readable(at(page + a->vp_btns)) < 8 || plat_mem_readable(at(page + a->vp_btn_count)) < 4) return;
    const int32_t n = rds32(at(page + a->vp_btn_count));
    const uint64_t btns = rd64(at(page + a->vp_btns));
    if (n <= 0 || n > 8 || !btns || plat_mem_readable(at(btns)) < 8 * (size_t)n) return;
    int asked = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint64_t b = rd64(at(btns + 8 * (uint64_t)i));
        if (!b || plat_mem_readable(at(b + a->vp_btn_random)) < 1 || *at(b + a->vp_btn_random) != 1) continue;
        // the name and the options in guest memory, for the call only (the loader copies the name)
        uint64_t saved;
        uint8_t *s = guest_scratch(c, 48, &saved);
        memset(s, 0, 48);
        memcpy(s + 32, COURSEVOTE_CARD, sizeof COURSEVOTE_CARD);
        wr64(s, (uint64_t)(uintptr_t)(s + 32));                 // {const char *name}
        s[20] = 1, s[21] = 1;                                   // the options: 0, 0, 0, 0, 1, 1
        guest_call(c, a->vp_tex_request, 3, b + a->vp_btn_tex, (uint64_t)(uintptr_t)s, (uint64_t)(uintptr_t)(s + 16), 0);
        guest_scratch_end(c, saved);
        asked++;
    }
    say("the vote's Random card: %s (%d of %d button(s), mode %u, flags %#x)", asked ? COURSEVOTE_CARD : "none shows Random",
        asked, n, mode, flags);
}

static void hook_card(Cpu *c) {
    const struct game_addrs *a = g_a;
    const uint64_t page = c->x[0];
    const int mine = a && ours(page, a->vp_vtable);
    const uint64_t r = guesthook_original(c, g_orig_card);   // the buttons, and the game's C_Random on Random
    if (mine) g_page_ms = plat_ms(), card(c, a, page);
    c->x[0] = r;
}

// Each full set of options this game's vote node holds, once per change, with the time since the vote's first set (2.2.1):
// a guest that gets a second set shows when it came, against the vote page's own line (card)
static struct { uint64_t node, first; uint32_t opt[OPTIONS]; int sets; } g_seen;

static void seen(Cpu *c, const struct game_addrs *a, uint64_t node, const uint32_t opt[OPTIONS], int full, uint64_t now) {
    if (!full) {   // a vote starts without options: the next full set is its first, also in a node used again
        if (g_seen.node == node) g_seen.sets = 0, memset(g_seen.opt, 0, sizeof g_seen.opt);
        return;
    }
    if (g_seen.node != node) g_seen.node = node, g_seen.sets = 0, memset(g_seen.opt, 0, sizeof g_seen.opt);
    if (!memcmp(g_seen.opt, opt, sizeof g_seen.opt)) return;
    if (!g_seen.sets) g_seen.first = now;
    memcpy(g_seen.opt, opt, sizeof g_seen.opt);
    g_seen.sets++;
    const int page = g_page_ms && g_page_ms >= g_seen.first;
    say("the vote's options here: %08x %08x %08x %08x (set %d, %llu ms after the first; %s; the page %s)", opt[0],
        opt[1], opt[2], opt[3], g_seen.sets, (unsigned long long)(now - g_seen.first),
        online_host(c, a) ? "the host" : "a guest",
        !g_card_on ? "not watched" : page ? "laid out already" : "not laid out yet");
}

static void hook_vote(Cpu *c) {
    const struct game_addrs *a = g_a;
    uint64_t node = c->x[0];
    if (a && ours(node, a->vc_vtable)) {
        Cpu was = *c;
        uint64_t now = plat_ms();
        own_vote(c, a, node, now);
        int hold = before_vote(c, a, node, now) == HOLD;
        uint32_t opt[OPTIONS];
        seen(c, a, node, opt, options(node + a->vc_options, opt), now);
        pfeed_vote(opt);   // the Discord status: the vote runs, with these options (presence_feed.h)
        // the original needs the registers and c->pc as they came
        memcpy(c->x, was.x, sizeof c->x), c->sp = was.sp, c->pc = was.pc;
        if (hold) return;
    }
    guesthook_original(c, g_orig_vote);
}

// One read of the raced list: its newest course and where its head and count stand (0: unreadable)
static int raced_once(const struct game_addrs *a, uint32_t *newest, uint32_t *pushes) {
    if (plat_mem_readable(at(a->re_global)) < 8) return 0;
    uint64_t g = rd64(at(a->re_global));
    if (!g || plat_mem_readable(at(g + a->cv_raced)) < 8) return 0;
    const uint8_t *raced = at(rd64(at(g + a->cv_raced)));
    if (!raced || plat_mem_readable(raced) < L_COUNT + 4 || !sane(raced)) return 0;
    if (plat_mem_readable(at(rd64(raced + L_ITEMS))) < 4 * (size_t)rds32(raced + L_CAP)) return 0;
    *newest = coursevote_newest(raced);
    *pushes = coursevote_pushes(raced);
    return 1;
}

int coursevote_raced_now(uint32_t *newest, uint32_t *pushes) {
    const struct game_addrs *a = g_a;
    uint32_t n1, p1, n2, p2;
    if (!a || plat_load(&g_drawing) || !raced_once(a, &n1, &p1)) return 0;
    if (!raced_once(a, &n2, &p2) || plat_load(&g_drawing) || n1 != n2 || p1 != p2) return 0;   // torn or cut meanwhile
    *newest = n1, *pushes = p1;
    return 1;
}

int coursevote_install(const struct game_addrs *a) {
    static int tried;
    if (tried) return g_a != NULL;
    tried = 1;
    char off[8] = "";
    if (plat_getenv("MKWMP_NO_COURSE_VOTE", off, sizeof off) && !strcmp(off, "1")) {
        mkwmp_log("course vote: off (MKWMP_NO_COURSE_VOTE=1)");
        return 0;
    }
    if (!a || !a->cv_enter) {
        mkwmp_log("course vote: no addresses for this game build: off");
        return 0;
    }
    if (!g_rt.call || (!g_rt.host_fn_at && !g_rt.call_original) || !game_guard_coursevote(a)) {
        mkwmp_log("course vote: guard mismatch: off");
        return 0;
    }
    if (!plat_thread_start(logger, NULL)) {
        mkwmp_log("course vote: no thread for its log: off");
        return 0;
    }
    g_a = a;   // before the hooks go in: they may run at once
    if (!guesthook_vtable(a->cv_vtable, a->cv_slot, hook_draw, &g_orig_draw)) {
        g_a = NULL;
        mkwmp_log("course vote: the hook did not go in: off");
        return 0;
    }
    int vote = guesthook_vtable(a->vc_vtable, a->vc_slot, hook_vote, &g_orig_vote);
    // the Random card with "Classic Track": its own guards; without them the game's C_Random
#ifdef MKWMP_BUILTIN
    (void)hook_card;   // the card is a file of the mod's romfs/, which a host that builds the mod in (the PS5) does not load
    const int card = 0;
#else
    const int card = game_guard_votecard(a) && guesthook_vtable(a->vp_vtable, a->vp_slot, hook_card, &g_orig_card);
#endif
    g_card_on = card;
    mkwmp_log("course vote: Random card %s", card ? "on (\"Classic Track\": " COURSEVOTE_CARD ")" : "off (the game's C_Random)");
    // The vote the host writes: its own guards (the send, the clock, the enter's way); without them the 2.1.16 vote.
    // The 2.1.x guests' rule: on in an Alpha build (a version with '-': its testers meet 2.1.x players), off in a stable
    // one (the servers' min_mod_version is raised to it); MKWMP_VOTE_TRANSITION=1 or 0 decides instead.
    g_send_ok = game_guard_votesend(a);
    // 2.2.1: that vote in the game's own send (one message), by the message lookup's hook; without it, sent after it
    g_lookup_ok = g_send_ok && game_guard_votelookup(a) &&
                  guesthook_vtable(a->vl_vtable, a->vl_slot, hook_lookup, &g_orig_lookup);
    mkwmp_log("course vote: the host's vote %s", !g_send_ok ? "is off (no guards for the send)"
                                              : g_lookup_ok ? "rides the game's own send (one message)"
                                                            : "goes after the game's own send (no lookup for this build)");
    char tr[8] = "";
    if (plat_getenv("MKWMP_VOTE_TRANSITION", tr, sizeof tr) && (!strcmp(tr, "0") || !strcmp(tr, "1")))
        g_transition = tr[0] == '1';
    else
        g_transition = strchr(MKWMP_VERSION, '-') != NULL;
    mkwmp_log("course vote: on: online, as the host, the options are never empty%s; a new host sends options when "
              "there are none (%s)",
              g_send_ok ? (g_transition ? ", and the host writes the vote: 2 courses, 1 road and Random a course (no road "
                                          "while a 2.1.x guest's Classic VS would be on)"
                                        : ", and the host writes the vote: 2 courses, 1 road and Random a course")
                        : " and Random is drawn again while it copies another option (the host's own vote: no guards for "
                          "this build)",
              vote ? "on" : "off");
    return 1;
}
