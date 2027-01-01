// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
#include "coursevote.h"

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
// The layouts that come up in the two courses as often as their area's base layout (the community's batch 1,
// 2026-12-31: "Airship Fortress 2, Salty Salty Speedway 2, SNES Mario Circuit 2, Shy Guy Bazaar 2"; each one's
// DispName is "ルート2"). Every other added layout keeps weight 0 there and comes up through Random, as in the game.
static const uint32_t kBoosted[] = {
    3518314155u,   // Race_AirshipFortress_B_00
    1491363190u,   // Race_LagoonCity_B_00 (Salty Salty Speedway)
    1161979908u,   // Race_ShyGuyBazaar_B_00
    2522633878u,   // Race_SFCMarioCircuit_B_00 (its base layout is G)
};

static int boosted(uint32_t id) {
    for (size_t i = 0; i < sizeof kBoosted / sizeof kBoosted[0]; i++)
        if (kBoosted[i] == id) return 1;
    return 0;
}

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

// One layout of area a: shown = the two courses (the base layout and the boosted ones, alike), else Random's (the added
// layouts by the game's weight, as 0x1dcd200 draws them; the base layout when the area has none)
static uint32_t pick_layout(const struct vote_area *ar, int a, int shown, uint32_t *rng) {
    uint32_t w[VOTE_MAX_LAYOUTS], total = 0;
    for (int k = 0; k < ar[a].n; k++) {
        w[k] = shown ? (!k || boosted(ar[a].id[k]) ? 100u : 0u) : (k ? ar[a].weight[k] : ar[a].n == 1 ? 100u : 0u);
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

// An area not in `used`: preferably with added layouts (Random's kind) and not raced lately; -1 when every area is used
static int pick_area(const struct vote_area *ar, uint32_t used, uint32_t recent, int with_added, uint32_t *rng) {
    for (int pass = 0; pass < 3; pass++) {
        int cand[VOTE_AREA_COUNT], n = 0;
        for (int a = 0; a < VOTE_AREA_COUNT; a++) {
            if (used >> a & 1) continue;
            if (pass < 2 && recent >> a & 1) continue;
            if (pass < 1 && with_added && ar[a].n < 2) continue;
            cand[n++] = a;
        }
        if (n) return cand[next_rng(rng) % (uint32_t)n];
    }
    return -1;
}

int coursevote_compose(int build, const uint32_t draw[4], const uint32_t *recent, int n_recent, int no_road,
                       uint32_t *rng, struct coursevote_plan *out) {
    memset(out, 0, sizeof *out);
    out->road = -1;
    const struct vote_area *ar = areas_for(build);
    if (!ar || !draw) return 0;
    int r[3], to[3];
    for (int i = 0; i < 3; i++) {   // the game's own three: the current area's roads, or not a draw this table knows
        r[i] = road_of(draw[i]);
        if (r[i] < 0 || VOTE_ROADS[r[i]].from != VOTE_ROADS[r[0]].from) return 0;
        to[i] = VOTE_ROADS[r[i]].to;
    }
    uint32_t used = 1u << VOTE_ROADS[r[0]].from, lately = 0;
    for (int i = 0; recent && i < n_recent; i++) {   // the areas of the races lately: courses, and where roads led
        int a = area_of(ar, recent[i]), rd = a < 0 ? road_of(recent[i]) : -1;
        if (a >= 0 || rd >= 0) lately |= 1u << (a >= 0 ? a : VOTE_ROADS[rd].to);
    }
    if (!no_road) {   // the intermission: one of the three roads, one whose destination the other two do not share
        int k = (int)(next_rng(rng) % 3u);
        for (int t = 0; t < 3; t++) {
            int j = (k + t) % 3, o1 = (j + 1) % 3, o2 = (j + 2) % 3;
            if (to[j] != to[o1] && to[j] != to[o2]) { k = j; break; }
        }
        out->road = k, out->opt[k] = draw[k];
        used |= 1u << to[k];
    }
    for (int i = 0; i < 3; i++) {   // the courses: the other roads' destinations, as Classic VS showed them
        if (i == out->road) continue;
        int a = used >> to[i] & 1 ? pick_area(ar, used, lately, 0, rng) : to[i];
        if (a < 0) return 0;
        out->opt[i] = pick_layout(ar, a, 1, rng);
        used |= 1u << a;
    }
    int ga = area_of(ar, draw[3]);   // Random: the game's own when it is a course of an area not shown (not a copy)
    if (ga >= 0 && !(used >> ga & 1)) {
        out->opt[3] = draw[3], out->random_game = 1;
    } else {
        int a = pick_area(ar, used, lately, 1, rng);
        if (a < 0) return 0;
        out->opt[3] = pick_layout(ar, a, 0, rng);
    }
    return 1;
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
            mkwmp_log("course vote: %s", next->text);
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
    uint64_t g = rd64(at(a->re_global)), gen = rd64(at(node + a->cv_gen));
    const uint8_t *raced = g ? at(rd64(at(g + a->cv_raced))) : NULL;
    uint32_t recent[COURSEVOTE_KEEP_RACED], last = 0;
    int n = 0;
    if (raced && sane(raced) && plat_mem_readable(at(rd64(raced + L_ITEMS))) >= 4 * (size_t)rds32(raced + L_CAP)) {
        int32_t cap = rds32(raced + L_CAP), head = rds32(raced + L_HEAD), count = rds32(raced + L_COUNT);
        const uint8_t *items = at(rd64(raced + L_ITEMS));
        for (int32_t i = count - 1; i >= 0 && n < COURSEVOTE_KEEP_RACED; i--)
            recent[n++] = rd32(items + 4 * (size_t)((head + i) % cap));
        last = n ? recent[0] : 0;
    }
    struct coursevote_plan p;
    int no_road = coursevote_no_road(g_transition, last);
    if (!g_rng) g_rng = (uint32_t)plat_ms() * 2654435761u | 1u;
    if (!coursevote_compose(a->build, opt, recent, n, no_road, &g_rng, &p)) {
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
        say("this game is the host: options %08x %08x %08x %08x after %08x (%d races listed)", opt[0], opt[1],
            opt[2], opt[3], last, n_raced);
        // the vote the host writes, else (another rule's vote, a draw the table does not know, no addresses for the
        // build) the game's own options with Random drawn again while it is a copy, as 2.1.2 to 2.1.16
        if (full && !author(c, a, node, opt)) real_random(c, a, node, opt);
    }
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
    int full = draw_full(c, a, send, keep, keep_dests, 3, opt);
    g_send.drew = 1, g_send.ms = now;
    if (full) author(c, a, send, opt);   // the guests take the last full set that comes (both sends: 0x953df0)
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
    if (mine) card(c, a, page);
    c->x[0] = r;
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
        options(node + a->vc_options, opt);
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
    mkwmp_log("course vote: Random card %s", card ? "on (\"Classic Track\": " COURSEVOTE_CARD ")" : "off (the game's C_Random)");
    // The vote the host writes: its own guards (the send, the clock, the enter's way); without them the 2.1.16 vote.
    // The 2.1.x guests' rule: on in an Alpha build (a version with '-': its testers meet 2.1.x players), off in a stable
    // one (the servers' min_mod_version is raised to it); MKWMP_VOTE_TRANSITION=1 or 0 decides instead.
    g_send_ok = game_guard_votesend(a);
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
