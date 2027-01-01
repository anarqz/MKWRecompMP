// The course vote (coursevote.h): the cut of the game's lists and its undoing against a plain model, at every capacity,
// head and count and with entries the game adds meanwhile; the guards; the host's draw against a fake node that leaves
// out what the lists name, as the game's does, and a slot that gets no course keeps what it held; the vote node of a
// guest that becomes the host before any options arrived; a copied Random, drawn again. Run twice: "host" (the runtime's table of host functions)
// and "plugin" (override_address + call_original, what the released mod uses).
//
//   $zig = "C:\Users\alcmo\tools\zig-x86_64-windows-0.15.2\zig.exe"; $s = "native\probe\src"; $n = "npln\mod-core\src"
//   & $zig cc -target x86_64-windows-gnu -O2 -Wall -Wextra -Werror -I$n -I$n\online -o scratch\test_coursevote.exe `
//       native\probe\tests\test_coursevote.c native\probe\tests\stub_coff.c native\probe\tests\stub_diag.c $s\coursevote.c $s\guesthook.c `
//       $s\gameaddrs.c $s\vote_courses.c $s\ui\strings.c $s\presence_feed.c $s\log.c $n\plat_win.c
//   scratch\test_coursevote.exe host <folder for its mkwmp.log>
//   scratch\test_coursevote.exe plugin <another folder>
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../src/coursevote.h"
#include "../src/gameaddrs.h"
#include "../src/guesthook.h"
#include "../src/log.h"
#include "../src/vote_courses.h"
#include "plat.h"

RtApi g_rt;

static uint64_t host(const void *p) { return (uint64_t)(uintptr_t)p; }
static void w64(uint8_t *p, uint64_t v) { memcpy(p, &v, 8); }
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static int32_t r32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }

// ---- a list of the game's
typedef struct { _Alignas(8) uint8_t h[0x18]; uint32_t items[64]; } List;
static void list_set(List *l, int cap, int head, const uint32_t *v, int n) {
    memset(l, 0, sizeof *l);
    w64(l->h, host(l->items)), w32(l->h + 8, (uint32_t)cap), w32(l->h + 0xc, (uint32_t)head), w32(l->h + 0x10, (uint32_t)n);
    for (int i = 0; i < n; i++) l->items[(head + i) % cap] = v[i];
}
static int list_get(const List *l, uint32_t *v) {
    int cap = r32(l->h + 8), head = r32(l->h + 0xc), n = r32(l->h + 0x10);
    assert(head >= 0 && head < cap && n >= 0 && n <= cap);
    for (int i = 0; i < n; i++) v[i] = l->items[(head + i) % cap];
    return n;
}
// 0xca4f10
static void game_push(List *l, uint32_t id) {
    int cap = r32(l->h + 8), head = r32(l->h + 0xc), n = r32(l->h + 0x10);
    if (!id || (n && l->items[(head + n - 1) % cap] == id)) return;
    if (n >= cap) head = head + 1 >= cap ? 0 : head + 1, n--;
    l->items[(head + n) % cap] = id;
    w32(l->h + 0xc, (uint32_t)head), w32(l->h + 0x10, (uint32_t)(n + 1));
}

static void test_lists(void) {
    uint32_t v[64], got[64];
    for (int i = 0; i < 64; i++) v[i] = 100u + (uint32_t)i;
    for (int cap = 1; cap <= 32; cap++)
        for (int head = 0; head < cap; head++)
            for (int n = 0; n <= cap; n++)
                for (int keep = 1; keep <= 17; keep += keep == 1 ? 1 : 5)
                    for (int added = 0; added <= 2; added++) {
                        List l, ref;
                        struct coursevote_cut u;
                        list_set(&l, cap, head, v, n), ref = l;
                        w64(ref.h, host(ref.items));
                        assert(coursevote_newest(l.h) == (n ? v[n - 1] : 0));
                        coursevote_cut(l.h, keep, &u);
                        int k = n < keep ? n : keep;
                        assert(list_get(&l, got) == k && !memcmp(got, v + n - k, 4u * (size_t)k));
                        assert(u.on == (n > keep) && !memcmp(l.items, ref.items, sizeof l.items));   // no course moved
                        // what the game adds during the cut: the undone list is the one it would have had
                        if (k + added <= cap)
                            for (int i = 0; i < added; i++) game_push(&l, 900u + (uint32_t)i), game_push(&ref, 900u + (uint32_t)i);
                        coursevote_uncut(l.h, &u);
                        uint32_t want[64];
                        int m = list_get(&ref, want);
                        assert(list_get(&l, got) == m && !memcmp(got, want, 4u * (size_t)m));
                    }
    // cleared while cut: stays cleared
    List l;
    struct coursevote_cut u;
    list_set(&l, 24, 5, v, 24);
    coursevote_cut(l.h, 16, &u);
    w32(l.h + 0xc, 0), w32(l.h + 0x10, 0);
    coursevote_uncut(l.h, &u);
    assert(r32(l.h + 0x10) == 0 && r32(l.h + 0xc) == 0);
    // not lists: left alone
    static const int bad[][3] = {{0, 0, 0}, {65, 0, 20}, {24, 24, 20}, {24, -1, 20}, {24, 0, 25}, {24, 0, -1}};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        list_set(&l, 24, 0, v, 24);
        w32(l.h + 8, (uint32_t)bad[i][0]), w32(l.h + 0xc, (uint32_t)bad[i][1]), w32(l.h + 0x10, (uint32_t)bad[i][2]);
        List before = l;
        coursevote_cut(l.h, 1, &u);
        assert(!u.on && !memcmp(&l, &before, sizeof l) && coursevote_newest(l.h) == 0);
    }
    list_set(&l, 24, 0, v, 24), w64(l.h, 0);
    coursevote_cut(l.h, 1, &u);
    assert(!u.on && !coursevote_newest(l.h) && !coursevote_newest(NULL));
}

// ---- the fake nodes
enum { FN_DRAW = 0x1000, FN_VOTE = 0x2000, FN_HOST = 0x3000, FN_CONN = 0x4000, FN_OTHER = 0x5000, COURSES = 30 };
// the vote the host writes: the send, the context, the clock's two parts and the room
enum { FN_SEND = 0x6000, FN_CTX = 0x7000, FN_TA = 0x8000, FN_TB = 0x9000, FN_RA = 0xa000, FN_RB = 0xb000 };
enum { FN_PAGE = 0xc000, FN_TEX = 0xd000 };   // the vote page's layout (vp_enter) and the texture request
// the message registry's find-by-hash (vl_fn), where the vote send's br returns to (vl_ret), and what it finds
enum { FN_LOOKUP = 0xe000, RET_SEND = 0xf004, RET_OTHER = 0xf104, DEF = 0xdef0 };
enum { CTX = 0xc7c7, ROOMS = 0x4242, TA = 123456789012ull, TB = -4321 };
enum { AREA = 1000 };   // the list of destinations holds areas, never the id of a course (0xca4e20, 0x6d5230)
static struct game_addrs A;
static uint64_t g_vt[32], g_vt2[32], g_vtv[32], g_vtv2[32], g_vtp[64], g_vtl[8], g_global;
// The game's one message per send (what the lookup left in the options), how many, and a send whose option pointers
// are not the node's (g_odd_ptr)
static uint32_t g_own[4];
static int g_own_sends, g_lookups, g_odd_ptr, g_send_ret_other;   // g_send_ret_other: the vote's lookup comes with
                                                                   // another x30 (what the outcome line calls "never came")
extern int diag_votes;                                             // stub_diag.c: the outcomes handed to the reports
static _Alignas(16) uint8_t g_odd[12];
static _Alignas(16) uint8_t g_node[0x100], g_gen[0x40], g_vote[0x100], g_got[4][12], g_g[0x300], g_opt[4][12];
static _Alignas(16) uint8_t g_stack[4096], g_room[0x100];
#define SP (host(g_stack) + sizeof g_stack)
static List g_raced, g_dests;
static int g_draws, g_votes, g_sent, g_connected = 1, g_courses = COURSES, g_is_host = 1, g_saw_raced, g_saw_dests;
static int g_copies, g_copy_from;   // the host's next g_copies draws copy option g_copy_from over Random, as 1.9.0's
// With roads: the host's draw gives the first three roads (from g_road_skip on) of area g_roads_from in 1.9.0's table,
// and Random g_random_id (0: a copy of option 1)
static int g_roads_from = -1, g_road_skip, g_sends, g_room_on;
static uint32_t g_random_id, g_mode, g_msg[4][2];
static uint64_t g_clock = 0x5151, g_clock_ptr, g_msg_time;

static int road_slots_from(int area, int skip, uint32_t out[3]) {
    int k = 0;
    for (int i = 0; i < VOTE_ROAD_COUNT && k < 3; i++)
        if (VOTE_ROADS[i].from == area && skip-- <= 0) out[k++] = VOTE_ROADS[i].id;
    return k == 3;
}

// The send's first step (0xa6db80): br to slot vl_slot of the registry's vtable, with x30 where it returns to, x1 &hash,
// the option pointers in x25, x22, x23 and [x29+0x60] (0x1d25ea0's registers); the hook, if any, else the lookup
static struct { uint64_t at; GuestFn fn; } g_hook[8];
static int g_hooks, g_plugin;
static void game_lookup(Cpu *c);
static void lookup(uint64_t ret, const uint64_t o[4]) {
    static uint32_t hash = 0x92a5f285u;
    static _Alignas(16) uint8_t frame[0x80];
    Cpu s;
    memset(&s, 0, sizeof s);
    w64(frame + 0x60, o[3]);
    s.x[0] = 0x1e61, s.x[1] = host(&hash), s.x[25] = o[0], s.x[22] = o[1], s.x[23] = o[2], s.x[29] = host(frame);
    s.x[30] = ret, s.sp = SP - 0x200, s.pc = g_vtl[A.vl_slot];
    int hooked = 0;
    for (int i = 0; i < g_hooks; i++)
        if (g_hook[i].at == g_vtl[A.vl_slot]) {
            if (!g_plugin) s.pc = FN_LOOKUP;
            g_hook[i].fn(&s), hooked = 1;
        }
    if (!hooked) s.pc = FN_LOOKUP, game_lookup(&s);
    assert(s.x[0] == DEF && s.x[30] == ret);
}
static void game_lookup(Cpu *c) { g_lookups++, c->x[0] = DEF; }
// The game's own send at the end of the host's draw: another message's lookup first (left alone), then the vote's,
// and the one message carries what the options hold after it
static void own_send(void) {
    uint8_t before[4][12];
    memcpy(before, g_opt, sizeof before);
    const uint64_t o[4] = {host(g_opt[0]), host(g_opt[1]), host(g_odd_ptr ? g_odd : g_opt[2]), host(g_opt[3])};
    lookup(RET_OTHER, o);
    assert(!memcmp(before, g_opt, sizeof before));
    lookup(g_send_ret_other ? RET_OTHER : RET_SEND, o);
    for (int i = 0; i < 4; i++) g_own[i] = (uint32_t)r32(g_opt[i] + 4);
    g_own_sends++;
}

// The host's draw (here: the first four courses not left out: the raced list, and the two neighbours, id +- 1, of every
// destination but the newest; the course at +4 and +8, the type at +0 left as it is), then its send. Nothing on anyone
// else.
static void draw_options(void);
static void game_draw(Cpu *c) {
    g_draws++;
    c->x[0] = 0x7777;
    if (!g_connected || !g_is_host) return;
    g_sent++;
    draw_options();
    own_send();
}
static void draw_options(void) {
    if (g_roads_from >= 0) {
        uint32_t r[3];
        assert(road_slots_from(g_roads_from, g_road_skip, r));
        for (int i = 0; i < 3; i++) w32(g_opt[i], 0), w32(g_opt[i] + 4, r[i]), w32(g_opt[i] + 8, r[i]);
        if (g_random_id) w32(g_opt[3], 0), w32(g_opt[3] + 4, g_random_id), w32(g_opt[3] + 8, g_random_id);
        else memcpy(g_opt[3], g_opt[1], 12);
        return;
    }
    uint32_t v[64], out[128];
    int n = g_saw_raced = list_get(&g_raced, v), m = 0;
    for (int i = 0; i < n; i++) out[m++] = v[i];
    n = g_saw_dests = list_get(&g_dests, v);
    for (int i = 0; i < n - 1; i++) assert(v[i] > AREA), out[m++] = v[i] - AREA - 1, out[m++] = v[i] - AREA + 1;
    for (uint32_t id = 1, k = 0; id <= (uint32_t)g_courses && k < 4; id++) {
        int left_out = 0;
        for (int i = 0; i < m; i++) left_out |= out[i] == id;
        if (!left_out) w32(g_opt[k] + 4, id), w32(g_opt[k++] + 8, id);
    }
    if (g_copies > 0 && r32(g_opt[3] + 4)) g_copies--, memcpy(g_opt[3], g_opt[g_copy_from], 12);
}
// VoteCourse's update (0x1d46d1c): in a session a guest waits for all four options, the host goes on
static int got_all(void) { return r32(g_got[0] + 4) && r32(g_got[1] + 4) && r32(g_got[2] + 4) && r32(g_got[3] + 4); }
static void game_vote(Cpu *c) {
    assert(c->pc == FN_VOTE && c->sp == SP && c->x[1] == 0x1234 && c->x[19] == 0x1919);   // as they came
    g_votes++;
    if (!g_vote[A.vc_made] && (g_is_host || got_all())) g_vote[A.vc_made] = 1;
    c->x[0] = 0x8888;
}
static uint64_t r64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
// The send (0x1d25c50): x0 ctx, x1 &hash, x2..x7 options 0..2 and their ids, [sp] option 3, [sp+8] its id,
// [sp+0x10] &time; what the message would carry: (type, id) per option
static void game_send(Cpu *c) {
    g_sends++, g_sent++;
    assert(c->x[0] == CTX && r32((const uint8_t *)(uintptr_t)c->x[1]) == (int32_t)0x92a5f285u);
    assert(c->sp % 16 == 0 && c->sp < SP && c->sp >= host(g_stack));   // below the caller's sp, on its stack
    const uint8_t *sp = (const uint8_t *)(uintptr_t)c->sp;
    uint64_t p[4][2] = {{c->x[2], c->x[3]}, {c->x[4], c->x[5]}, {c->x[6], c->x[7]}, {r64(sp), r64(sp + 8)}};
    for (int i = 0; i < 4; i++) {
        assert(p[i][0] == host(g_opt[i]) && p[i][1] == p[i][0] + 4);
        g_msg[i][0] = (uint32_t)r32((const uint8_t *)(uintptr_t)p[i][0]);
        g_msg[i][1] = (uint32_t)r32((const uint8_t *)(uintptr_t)p[i][1]);
    }
    g_msg_time = r64((const uint8_t *)(uintptr_t)r64(sp + 16));
    const uint64_t o[4] = {p[0][0], p[1][0], p[2][0], p[3][0]};
    lookup(RET_SEND, o);   // the mod's own send looks its message up too, from the same return address
    for (int i = 0; i < 4; i++) assert(g_msg[i][1] == (uint32_t)r32((const uint8_t *)(uintptr_t)p[i][1]));   // untouched
    c->x[0] = 0;
}
static void game_page(Cpu *c), game_tex(Cpu *c);   // test_card's
static int game_run(Cpu *c, uint64_t fn) {
    if (fn == FN_DRAW) game_draw(c);
    else if (fn == FN_PAGE) game_page(c);
    else if (fn == FN_TEX) game_tex(c);
    else if (fn == FN_VOTE) game_vote(c);
    else if (fn == FN_SEND) game_send(c);
    else if (fn == FN_LOOKUP) game_lookup(c);
    else if (fn == FN_CTX) assert(c->x[0] == host(g_node)), c->x[0] = CTX;
    else if (fn == FN_TA) assert(c->x[0] == g_clock && c->x[1] == CTX), c->x[0] = TA;
    else if (fn == FN_TB) c->x[0] = 0xffffffff00000000ull | (uint32_t)(int32_t)TB;   // only w0 counts, signed
    else if (fn == FN_RA) c->x[0] = ROOMS;
    else if (fn == FN_RB) assert(c->x[0] == ROOMS), c->x[0] = g_room_on ? host(g_room) : 0;
    else if (fn == FN_HOST) assert(g_connected), c->x[0] = 0xabc00 | (uint64_t)g_is_host;   // only w0's bit 0 counts
    else if (fn == FN_CONN) c->x[0] = 0xabc00 | (uint64_t)g_connected;
    else return 0;
    return 1;
}
static uint64_t fake_call(Cpu *c, uint64_t fn, int n, ...) {
    if (n) {
        va_list ap;
        va_start(ap, n);
        for (int i = 0; i < n; i++) c->x[i] = va_arg(ap, uint64_t);
        va_end(ap);
    }
    uint64_t pc = c->pc, x0;
    c->pc = fn;
    int hooked = 0;
    for (int i = 0; g_plugin && i < g_hooks; i++)   // an address override sees the mod's own calls too
        if (g_hook[i].at == fn) g_hook[i].fn(c), hooked = 1;
    if (!hooked) assert(game_run(c, fn));
    x0 = c->x[0];
    if (fn == FN_DRAW || fn == FN_HOST || fn == FN_CONN) {   // a guest call leaves nothing of the caller-saved
        for (int i = 1; i < 18; i++) c->x[i] = 0xdead;
        c->pc = 0xdead;
    } else c->pc = pc;
    return x0;
}
static int fake_host_fn_at(uint64_t at, GuestFn fn) { g_hook[g_hooks].at = at, g_hook[g_hooks++].fn = fn; return 1; }
static int fake_override(uint64_t at, GuestFn fn) { assert(at == FN_DRAW || at == FN_VOTE || at == FN_PAGE || at == FN_LOOKUP); return fake_host_fn_at(at, fn); }
static uint64_t fake_call_original(Cpu *c) { assert(game_run(c, c->pc)); return c->x[0]; }

static void run(uint8_t *node, const uint64_t *vt, int slot, uint64_t want) {
    Cpu c;
    memset(&c, 0, sizeof c);
    w64(node, host(vt));
    c.x[0] = host(node), c.pc = vt[slot], c.sp = SP, c.x[1] = 0x1234, c.x[19] = 0x1919;
    int before = g_votes, hooked = 0;
    for (int i = 0; i < g_hooks; i++)
        if (g_hook[i].at == vt[slot]) {
            if (!g_plugin) c.pc = slot == A.vc_slot ? FN_VOTE : FN_DRAW;
            g_hook[i].fn(&c), hooked = 1;
        }
    if (!hooked) game_run(&c, vt[slot]);
    assert(c.x[0] == want && g_votes == before + (slot == A.vc_slot));   // its return as it came
}
static void draw(const uint64_t *vt) { memset(g_opt, 0, sizeof g_opt), run(g_node, vt, A.cv_slot, 0x7777); }
static int32_t option(int i) { return r32(g_opt[i] + 4); }

static char g_log[65536];
static int logged(const char *text) {
    char path[512];
    for (int i = 0; i < 40; i++) {
        log_flush();
        assert(plat_home_path(path, sizeof path, "mkwmp.log"));
        FILE *f = fopen(path, "rb");
        if (f) {
            size_t n = fread(g_log, 1, sizeof g_log - 1, f);
            fclose(f);
            g_log[n] = 0;
            if (strstr(g_log, text)) return 1;
        }
        plat_sleep_ms(50);
    }
    return 0;
}

static void install(void) {
    const struct game_addrs *r190 = game_addrs_for(GAME_190), *r180 = game_addrs_for(GAME_180);
    assert(r190->cv_enter && r180->cv_enter && !game_addrs_for(GAME_100)->cv_enter);
    assert(r190->cv_slot == r180->cv_slot && r190->cv_gen == r180->cv_gen);
    assert(r190->cv_guard[sizeof A.cv_guard / sizeof A.cv_guard[0] - 1].at == 0);   // the list has its end
    A = *r190;
    A.cv_vtable = host(g_vt), A.cv_enter = FN_DRAW, A.re_global = host(&g_global);
    A.cv_connected = FN_CONN, A.cv_is_host = FN_HOST, A.vc_vtable = host(g_vtv), A.vc_update = FN_VOTE;
    static uint32_t word = 0x11111111;
    memset(A.cv_guard, 0, sizeof A.cv_guard);
    A.cv_guard[0].at = host(&word), A.cv_guard[0].word = word;
    g_vt[A.cv_slot] = g_vt2[A.cv_slot] = FN_DRAW;
    g_vtv[A.vc_slot] = g_vtv2[A.vc_slot] = FN_VOTE;
    g_global = host(g_g);
    w64(g_g + A.cv_raced, host(g_raced.h)), w64(g_g + A.cv_dests, host(g_dests.h));
    w64(g_node + A.cv_gen, host(g_gen));
    for (int i = 0; i < 4; i++) w64(g_gen + A.cv_options + 8 * i, host(g_opt[i])), w64(g_vote + A.vc_options + 8 * i, host(g_got[i]));
    g_rt.call = fake_call;
    if (g_plugin) g_rt.override_address = fake_override, g_rt.call_original = fake_call_original;
    else g_rt.host_fn_at = fake_host_fn_at;
    // the vote the host writes
    assert(r190->cv_send && r180->cv_send && !game_addrs_for(GAME_100)->cv_send && r190->build == GAME_190);
    assert(r190->cv_send_guard[sizeof A.cv_send_guard / sizeof A.cv_send_guard[0] - 1].at == 0);
    A.cv_send = FN_SEND, A.cv_ctx = FN_CTX, A.cv_time_a = FN_TA, A.cv_time_b = FN_TB, A.cv_room_a = FN_RA;
    A.cv_room_b = FN_RB, g_clock_ptr = host(&g_clock), A.cv_time_obj = host(&g_clock_ptr);
    w64(g_g + A.cv_mode, host(&g_mode));
    memset(A.cv_send_guard, 0, sizeof A.cv_send_guard);
    A.cv_send_guard[0].at = host(&word), A.cv_send_guard[0].word = word;
    struct game_addrs bad = A;
    assert(game_guard_votesend(&A));
    bad.cv_send_guard[0].word++;
    assert(!game_guard_votesend(&bad) && !game_guard_votesend(NULL));
    bad = A, bad.cv_send = 0;
    assert(!game_guard_votesend(&bad));
    bad = A;
    assert(game_guard_coursevote(&A));
    bad.cv_guard[0].word++;
    assert(!game_guard_coursevote(&bad));
    bad = A, bad.cv_enter = FN_OTHER;
    assert(!game_guard_coursevote(&bad) && !game_guard_coursevote(NULL));
    bad = A, bad.vc_update = FN_OTHER;
    assert(!game_guard_coursevote(&bad) && !g_hooks);
    // the Random card
    assert(r190->vp_enter && r180->vp_enter && !game_addrs_for(GAME_100)->vp_enter && r190->vp_slot == r180->vp_slot);
    assert(r190->vp_guard[sizeof A.vp_guard / sizeof A.vp_guard[0] - 1].at == 0);
    assert(r190->vp_btn_tex == r180->vp_btn_tex && r190->vp_btn_random == r180->vp_btn_random && r190->vp_btns == r180->vp_btns);
    A.vp_vtable = host(g_vtp), A.vp_enter = FN_PAGE, A.vp_tex_request = FN_TEX;
    g_vtp[A.vp_slot] = FN_PAGE;
    memset(A.vp_guard, 0, sizeof A.vp_guard);
    A.vp_guard[0].at = host(&word), A.vp_guard[0].word = word;
    assert(game_guard_votecard(&A));
    bad = A, bad.vp_guard[0].word++;
    assert(!game_guard_votecard(&bad) && !game_guard_votecard(NULL));
    bad = A, bad.vp_enter = FN_OTHER;
    assert(!game_guard_votecard(&bad));
    bad = A, bad.vp_tex_request = 0;
    assert(!game_guard_votecard(&bad));
    // the vote sent once: the message lookup
    assert(r190->vl_fn && r180->vl_fn && !game_addrs_for(GAME_100)->vl_fn && r190->vl_slot == r180->vl_slot);
    assert(r190->vl_guard[sizeof A.vl_guard / sizeof A.vl_guard[0] - 1].at == 0 && r190->vl_ret && r180->vl_ret);
    A.vl_vtable = host(g_vtl), A.vl_fn = FN_LOOKUP, A.vl_ret = RET_SEND;
    g_vtl[A.vl_slot] = FN_LOOKUP;
    memset(A.vl_guard, 0, sizeof A.vl_guard);
    A.vl_guard[0].at = host(&word), A.vl_guard[0].word = word;
    assert(game_guard_votelookup(&A));
    bad = A, bad.vl_guard[0].word++;
    assert(!game_guard_votelookup(&bad) && !game_guard_votelookup(NULL));
    bad = A, bad.vl_fn = FN_OTHER;
    assert(!game_guard_votelookup(&bad));
    bad = A, bad.vl_ret = 0;
    assert(!game_guard_votelookup(&bad));
    assert(coursevote_install(&A) == 1 && coursevote_install(&A) == 1 && g_hooks == 4);
    assert(logged("course vote: the host's vote rides the game's own send (one message)"));
    assert(logged("a new host sends options when there are none (on)"));
    assert(logged("course vote: Random card on (\"Classic Track\": " COURSEVOTE_CARD ")"));
}

// 24 races on courses 1..24 (the newest 24), the last 7 destinations among them
static void dests_of(const uint32_t *raced) {   // the areas of 7 races
    uint32_t v[7];
    for (int i = 0; i < 7; i++) v[i] = AREA + raced[i];
    list_set(&g_dests, 7, 3, v, 7);
}
static void lay_out(void) {
    uint32_t v[24];
    for (int i = 0; i < 24; i++) v[i] = 1u + (uint32_t)i;
    list_set(&g_raced, 24, 9, v, 24);
    dests_of(v + 17);
}

static void test_draw(void) {
    List r, d;
    lay_out(), r = g_raced, d = g_dests;
    // the raced list for mixed Classic VS (hacks.h): its newest course, and head and count, which every course added moves
    uint32_t newest = 0, pushes = 0, pushes2 = 0;
    assert(coursevote_raced_now(&newest, &pushes) && newest == 24 && pushes == (9u << 8 | 24u));
    uint32_t again[24];
    for (int i = 0; i < 24; i++) again[i] = 2u + (uint32_t)i;   // a full list adds 25 (its head moves) ...
    list_set(&g_raced, 24, 10, again, 24);
    assert(coursevote_raced_now(&newest, &pushes2) && newest == 25 && pushes2 != pushes);
    again[23] = 25, list_set(&g_raced, 24, 11, again, 24);   // ... and 25 again: the same newest, another push
    assert(coursevote_raced_now(&newest, &pushes) && newest == 25 && pushes != pushes2);
    w32(g_raced.h + 8, 0);   // a list that makes no sense (capacity 0): not read
    assert(!coursevote_raced_now(&newest, &pushes));
    g_raced = r;
    draw(g_vt);   // offline: the game's own lists
    assert(g_saw_raced == 24 && g_saw_dests == 7 && !memcmp(&r, &g_raced, sizeof r));
    probe_set_online();
    draw(g_vt);   // a normal draw online: the game's own lists (2.0.21; 2.0.19 and 2.0.20 cut the raced list to 8)
    assert(g_saw_raced == 24 && g_saw_dests == 7);
    for (int i = 0; i < 4; i++) assert(option(i) == 25 + i);   // 1..24 raced
    assert(!memcmp(&r, &g_raced, sizeof r) && !memcmp(&d, &g_dests, sizeof d));
    assert(logged("course vote: this game is the host: the game drew 00000019 0000001a 0000001b 0000001c after 00000018 "
                  "(24 races listed)"));
    draw(g_vt2);   // another node class with the same function: the game's own lists
    assert(g_saw_raced == 24 && g_saw_dests == 7);
    list_set(&g_raced, 24, 0, NULL, 0), list_set(&g_dests, 7, 0, NULL, 0);
    draw(g_vt);
    assert(g_saw_raced == 0 && g_saw_dests == 0);
    lay_out(), g_is_host = 0, draw(g_vt), g_is_host = 1;   // a guest draws nothing
    for (int i = 0; i < 4; i++) assert(!option(i));
}

// ---- empty options
static void vote_frame(void) { run(g_vote, g_vtv, A.vc_slot, 0x8888); }
static void new_vote(int is_host) {
    memset(g_got, 0, sizeof g_got), g_vote[A.vc_made] = 0, g_is_host = is_host, g_connected = 1, g_sent = 0;
}
static void enter_send(void) { run(g_node, g_vt, A.cv_slot, 0x7777); }   // without clearing what the slots hold

static void test_first_draw(void) {
    // 8 courses in the game: the game's own lists leave none of them; the newest 8 races and the newest destination
    // leave 2; the newest race and destination all four
    uint32_t v[24];
    for (int i = 0; i < 24; i++) v[i] = 1u + (uint32_t)(i % 18);
    List r, d;
    list_set(&g_raced, 24, 5, v, 24), dests_of(v + 17), r = g_raced, d = g_dests;
    g_courses = 8, new_vote(1), memset(g_opt, 0, sizeof g_opt);
    enter_send();
    assert(g_sent == 3 && option(0) && option(1) && option(2) && option(3));
    assert(g_saw_raced == 1 && g_saw_dests == 1 && !memcmp(&r, &g_raced, sizeof r) && !memcmp(&d, &g_dests, sizeof d));
    assert(logged("the draw left an option empty (") && logged("drawn again, all four are there"));
    // a host of an earlier vote: last vote's courses still in the slots, which a slot the draw gives none would keep (and
    // look full): cleared first, so it is drawn again; a guest's slots are left as they were
    for (int i = 0; i < 4; i++) w32(g_opt[i] + 4, 99);
    g_sent = 0, enter_send();
    assert(g_sent == 3 && option(2) && option(2) != 99 && option(3) && option(3) != 99);
    for (int i = 0; i < 4; i++) w32(g_opt[i] + 4, 99);
    g_is_host = 0, g_sent = 0, enter_send(), g_is_host = 1;
    assert(!g_sent && option(0) == 99 && option(3) == 99);
    // also when the last race was on a road
    g_raced.items[(5 + 23) % 24] = 777;
    memset(g_opt, 0, sizeof g_opt), g_sent = 0, enter_send();
    assert(g_sent >= 2 && option(3));
    // three courses in all: it gives up after two more draws, the lists as they were
    list_set(&g_raced, 24, 5, v, 24), r = g_raced;
    g_courses = 3, memset(g_opt, 0, sizeof g_opt), g_sent = 0, enter_send();
    assert(g_sent == 3 && !option(3) && !memcmp(&r, &g_raced, sizeof r) && !memcmp(&d, &g_dests, sizeof d));
    assert(logged("drawn again, still not all four"));
    // a guest, or no session: the empty slots are nothing to mend
    g_is_host = 0, g_sent = 0, enter_send();
    g_is_host = 1, g_connected = 0, enter_send();
    assert(!g_sent);
    g_courses = COURSES, g_connected = 1;
}

static void slow(void) { plat_sleep_ms(COURSEVOTE_GRACE_MS + 100); }
static void held_frame(void) {   // the game's update is left out, the registers are as they came
    Cpu c;
    memset(&c, 0, sizeof c);
    w64(g_vote, host(g_vtv));
    c.x[0] = host(g_vote), c.sp = SP, c.x[1] = 0x1234, c.pc = g_plugin ? FN_VOTE : g_vtv[A.vc_slot];
    uint64_t pc = c.pc;
    int before = g_votes;
    for (int i = 0; i < g_hooks; i++)
        if (g_hook[i].at == g_vtv[A.vc_slot]) g_hook[i].fn(&c);
    assert(g_votes == before && c.x[0] == host(g_vote) && c.x[1] == 0x1234 && c.sp == SP && c.pc == pc && !g_vote[A.vc_made]);
}

static void test_new_host(void) {
    lay_out();
    // the host from the start: nothing of the mod's, even in frames before its options arrive
    new_vote(1), memset(g_opt, 0, sizeof g_opt), enter_send();
    assert(g_sent == 1);
    vote_frame();
    assert(g_sent == 1 && g_vote[A.vc_made] == 1 && !got_all());
    // a guest whose options arrive: untouched, also when it is the host later
    new_vote(0), enter_send(), vote_frame(), vote_frame();
    for (int i = 0; i < 4; i++) w32(g_got[i] + 4, 20u + (uint32_t)i);
    g_is_host = 1, vote_frame();
    assert(!g_sent && g_vote[A.vc_made] == 1 && r32(g_got[0] + 4) == 20);
    // a guest that waited without options becomes the host: it draws, sends, and votes on them
    new_vote(0), memset(g_opt, 0, sizeof g_opt), enter_send(), vote_frame();
    for (int i = 0; i < 4; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 25), vote_frame();
    assert(!g_sent && !g_vote[A.vc_made]);
    for (int i = 0; i < 4; i++) w32(g_opt[i], 7), w32(g_got[i] + 8, 99);
    g_is_host = 1, vote_frame();
    assert(g_sent == 1 && g_vote[A.vc_made] == 1 && got_all());
    for (int i = 0; i < 4; i++)
        assert(r32(g_got[i] + 4) == option(i) && r32(g_got[i]) == 7 && r32(g_got[i] + 8) == 99);   // 8 bytes of the 12
    assert(g_saw_raced == 24 && g_saw_dests == 7);   // as a normal draw of the host: the game's own lists
    assert(logged("became the host of a vote without options for 3 s: drew and sent 00000019"));
    vote_frame();
    assert(g_sent == 1);   // once
    // the host just before its first frame in the vote (its enter ran as a guest's): held for a moment, then the same.
    // One option missing is as good as none.
    new_vote(0), enter_send(), g_is_host = 1, w32(g_got[0] + 4, 20), w32(g_got[1] + 4, 21), w32(g_got[2] + 4, 22);
    held_frame();
    for (int i = 0; i < 3; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4), held_frame();
    assert(!g_sent);
    plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 100), vote_frame();
    assert(g_sent == 1 && got_all() && g_vote[A.vc_made] == 1);
    // ... and when the old host's options arrive in that moment, or this game's own draw comes, they are taken
    new_vote(0), enter_send(), g_is_host = 1, held_frame();
    for (int i = 0; i < 4; i++) w32(g_got[i] + 4, 20u + (uint32_t)i);
    vote_frame();
    assert(!g_sent && g_vote[A.vc_made] == 1);
    new_vote(0), enter_send(), g_is_host = 1, held_frame(), enter_send(), vote_frame();
    assert(g_sent == 1 && g_vote[A.vc_made] == 1);
    // a vote that ended without options leaves nothing behind for the next one, where this game is the host
    new_vote(0), enter_send(), vote_frame(), slow(), new_vote(1), enter_send(), vote_frame();
    assert(g_sent == 1 && g_vote[A.vc_made] == 1);
    // a pause in the frames starts the moment again
    new_vote(0), enter_send(), vote_frame(), slow(), g_is_host = 1, held_frame();
    assert(!g_sent);
    // few courses left: more draws, as above
    uint32_t v[24];
    for (int i = 0; i < 24; i++) v[i] = 1u + (uint32_t)(i % 18);
    list_set(&g_raced, 24, 5, v, 24), dests_of(v + 17);
    new_vote(0), g_courses = 8, memset(g_opt, 0, sizeof g_opt), enter_send(), g_is_host = 1, held_frame();
    for (int i = 0; i < 3; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4), held_frame();
    plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 100), vote_frame();
    assert(g_sent == 3 && got_all() && g_saw_raced == 1 && g_saw_dests == 1);
    g_courses = COURSES, lay_out();
    // out of the session, another class, a node that is gone: left alone
    new_vote(0), enter_send(), g_connected = 0, vote_frame();
    g_connected = 1, g_is_host = 1, run(g_vote, g_vtv2, A.vc_slot, 0x8888);
    assert(!g_sent);
    new_vote(0), enter_send(), w64(g_node, host(g_vt2)), g_is_host = 1, held_frame();
    for (int i = 0; i < 3; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4), held_frame();
    plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 100), vote_frame();
    assert(!g_sent && logged("has no node to draw with"));
}

// ---- Random: while it is a copy of another option (1.8.0, 1.9.0) the host draws and sends again in SendVoteElection,
// up to COURSEVOTE_RANDOM_TRIES times; a guest does nothing, nor a new host in the vote itself
static void test_random(void) {
    uint8_t o[4][12];
    const uint8_t *opt[4] = {o[0], o[1], o[2], o[3]};
    memset(o, 0, sizeof o);
    for (int i = 0; i < 4; i++) w32(o[i] + 4, 10u + (uint32_t)i), w32(o[i] + 8, 10u + (uint32_t)i);
    assert(coursevote_random_copy(opt) == -1);   // a course of its own
    for (int i = 0; i < 3; i++) memcpy(o[3], o[i], 12), assert(coursevote_random_copy(opt) == i);
    w32(o[3] + 8, 99);   // the same course at +4, not the same 12 bytes: no copy
    assert(coursevote_random_copy(opt) == -1);
    memcpy(o[3], o[1], 12), w32(o[3], 1);   // another type
    assert(coursevote_random_copy(opt) == -1);
    memset(o[0], 0, 12), memset(o[3], 0, 12);   // empty: nothing to draw again for
    assert(coursevote_random_copy(opt) == -1);
    memcpy(o[3], o[1], 12), opt[0] = NULL;
    assert(coursevote_random_copy(opt) == 1);
    opt[3] = NULL;
    assert(coursevote_random_copy(opt) == -1 && coursevote_random_copy(NULL) == -1);

    lay_out();
    // three copies: drawn and sent again three times, the fourth draw has a Random of its own
    new_vote(1), g_copies = 3, g_copy_from = 1, draw(g_vt);
    assert(g_sent == 4 && !g_copies && option(1) == 26 && option(3) == 28 && g_saw_raced == 24);
    assert(logged("Random was option 2's course 0000001a: drawn again 3 time(s), Random of its own: 00000019 0000001a "
                  "0000001b 0000001c"));
    // a copy every time: it stops after COURSEVOTE_RANDOM_TRIES more
    new_vote(1), g_copies = 100, g_copy_from = 0, draw(g_vt);
    assert(g_sent == 1 + COURSEVOTE_RANDOM_TRIES && option(3) == option(0));
    assert(COURSEVOTE_RANDOM_TRIES == 24 && logged("drawn again 24 time(s), Random still a copy: 00000019"));
    // a guest: nothing drawn, nothing sent
    new_vote(0), g_copies = 5, draw(g_vt);
    assert(!g_sent && g_copies == 5);
    // a guest that waited without options becomes the host: the guests are in the vote already, so one draw, sent once,
    // and its Random as it is
    new_vote(0), g_copies = 2, g_copy_from = 2, memset(g_opt, 0, sizeof g_opt), enter_send(), vote_frame();
    for (int i = 0; i < 4; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 25), vote_frame();
    g_is_host = 1, vote_frame();
    assert(g_sent == 1 && g_copies == 1 && got_all() && r32(g_got[3] + 4) == 27 && g_vote[A.vc_made] == 1);
    g_copies = 0;
}

// ---- the vote the host writes (2.2.0): the pure composition on both builds' real tables
enum { SFC = 22, CINEMA = 5, LAGOON = 16, LAVA = 17, RAFTING = 20, RAINBOW = 21 };
static const uint32_t kOnly190[] = {3518314155u, 1491363190u, 1161979908u, 204907104u, 4065453109u, 1356640547u,
                                    4087228326u, 1739925307u};   // the layouts 1.9.0 added (AirshipFortress B, ...)
static const struct vote_area *tab(int build) { return build == GAME_180 ? VOTE_AREAS_180 : VOTE_AREAS_190; }
static int course_area(int build, uint32_t id, int *k) {
    for (int a = 0; a < VOTE_AREA_COUNT; a++)
        for (int j = 0; j < tab(build)[a].n; j++)
            if (tab(build)[a].id[j] == id) return *k = j, a;
    return -1;
}
static int road_index(uint32_t id) {
    for (int i = 0; i < VOTE_ROAD_COUNT; i++)
        if (VOTE_ROADS[i].id == id) return i;
    return -1;
}
static int in(const uint32_t *v, size_t n, uint32_t id) {
    for (size_t i = 0; i < n; i++)
        if (v[i] == id) return 1;
    return 0;
}
static uint32_t fmix(uint32_t h) { h ^= h >> 16, h *= 0x85ebca6bu, h ^= h >> 13, h *= 0xc2b2ae35u; return h ^ (h >> 16); }

static void test_compose(void) {
    uint32_t rng = 12345, t = 777;
    struct coursevote_plan p;
    static const int builds[2] = {GAME_180, GAME_190};
    long sfc[VOTE_MAX_LAYOUTS] = {0}, randoms = 0, randoms_added = 0, votes = 0, courses = 0, added_shown = 0;
    for (int b = 0; b < 2; b++) {
        const int build = builds[b];
        const struct vote_area *ar = tab(build);
        for (int from = 0; from < VOTE_AREA_COUNT; from++) {
            int rs[VOTE_ROAD_COUNT], n = 0;
            for (int i = 0; i < VOTE_ROAD_COUNT; i++)
                if (VOTE_ROADS[i].from == from) rs[n++] = i;
            if (n < 3) continue;
            for (int trial = 0; trial < 400; trial++) {
                int pick[3];
                for (int i = 0; i < 3; i++) {   // three different roads of the area, as the game draws them
                    int again;
                    do {
                        t = t * 1103515245u + 12345u;
                        pick[i] = rs[(t >> 8) % (uint32_t)n];
                        again = 0;
                        for (int j = 0; j < i; j++) again |= pick[j] == pick[i];
                    } while (again);
                }
                uint32_t draw[4] = {VOTE_ROADS[pick[0]].id, VOTE_ROADS[pick[1]].id, VOTE_ROADS[pick[2]].id, 0};
                int ra = (int)((t >> 4) % VOTE_AREA_COUNT);   // Random: a copy, or a course of any area
                draw[3] = trial % 3 == 0 ? draw[1] : ar[ra].id[(t >> 12) % ar[ra].n];
                int no_road = trial % 5 == 0;
                assert(coursevote_compose(build, draw, NULL, 0, 0, no_road, &rng, &p));
                votes++;
                uint32_t used = 1u << from, beside = 0;
                int roads = 0, courses_near = 0;
                for (int i = 0; i < 3; i++)
                    if (i != p.road) beside |= 1u << VOTE_ROADS[pick[i]].to;
                beside &= ~(1u << (p.road >= 0 ? VOTE_ROADS[pick[p.road]].to : 31));
                for (int i = 0; i < 3; i++) {
                    int area, k = 0;
                    if (i == p.road) {
                        assert(p.opt[i] == draw[i]);
                        roads++, area = VOTE_ROADS[road_index(draw[i])].to;
                    } else {   // a course: any layout of its area (2.2.1: the added ones too)
                        area = course_area(build, p.opt[i], &k);
                        assert(area >= 0);
                        if (area == SFC) sfc[k]++;
                        courses_near += beside >> area & 1;
                        if (k > 0) added_shown++;
                        courses++;
                    }
                    assert(!(used >> area & 1));   // four different areas, none the current one
                    used |= 1u << area;
                }
                assert(p.shown == (used & ~(1u << from)));
                if (beside) assert(courses_near >= 1);   // one course in a road's destination, when there is one to take
                assert(roads == !no_road && (no_road ? p.road == -1 : p.road >= 0 && p.road < 3));
                int k3 = 0, a3 = course_area(build, p.opt[3], &k3);
                assert(a3 >= 0 && !(used >> a3 & 1));   // Random: a course of another area
                if (p.random_game) assert(p.opt[3] == draw[3]);
                else randoms++, randoms_added += k3 > 0;
                if (draw[3] != draw[1] && !(used >> course_area(build, draw[3], &k3) & 1)) assert(p.random_game);
                for (int i = 0; build == GAME_180 && i < 4; i++) assert(!in(kOnly190, 8, p.opt[i]));
            }
        }
    }
    // SNES Mario Circuit (2.2.1): the base layout (G) half the time in the courses, its three added routes the other
    // half, alike (the game's weights 25/25/25)
    long sfc_all = sfc[0] + sfc[1] + sfc[2] + sfc[3];
    assert(sfc_all > 400 && sfc[0] * 10 > sfc_all * 4 && sfc[0] * 10 < sfc_all * 6);
    for (int k = 1; k < 4; k++) assert(sfc[k] * 10 > sfc_all * 1 && sfc[k] * 10 < sfc_all * 25 / 10);
    assert(randoms > 1000 && randoms_added * 10 > randoms * 8);   // a picked Random is an added layout, as the game's
    assert(added_shown * 100 > courses * 15);   // the added layouts show in the courses now (they never did before 2.2.1)
    // the areas raced lately are left to Random last: every area with added layouts but Boo Cinema raced lately, so
    // Random takes Boo Cinema's added layouts, unless a course of the vote shows Boo Cinema already
    uint32_t road3[3], recent[VOTE_AREA_COUNT];
    int nr = 0;
    assert(road_slots_from(LAGOON, 0, road3));
    for (int a = 0; a < VOTE_AREA_COUNT; a++)
        if (VOTE_AREAS_190[a].n > 1 && a != CINEMA) recent[nr++] = VOTE_AREAS_190[a].id[0];
    for (int i = 0; i < 50; i++) {
        uint32_t draw[4] = {road3[0], road3[1], road3[2], road3[1]};
        int k;
        assert(coursevote_compose(GAME_190, draw, recent, nr, 0, 0, &rng, &p));
        assert(!p.random_game);
        if (!(p.shown >> CINEMA & 1)) assert(course_area(GAME_190, p.opt[3], &k) == CINEMA && k > 0);
        for (int s = 0; s < 3; s++) {   // no course raced lately while others are left
            int a = course_area(GAME_190, p.opt[s], &k);
            for (int j = 0; a >= 0 && j < nr; j++) assert(course_area(GAME_190, recent[j], &k) != a);
        }
    }
    // the host's last votes: their areas are not offered again (courses always; the road when another road can go)
    for (int i = 0; i < 400; i++) {
        t = t * 1103515245u + 12345u;
        uint32_t offered = 0;
        for (int j = 0; j < 6; j++) offered |= 1u << ((t >> (j * 5)) % VOTE_AREA_COUNT);
        offered &= ~(1u << LAGOON);
        uint32_t draw[4] = {road3[0], road3[1], road3[2], road3[1]};
        assert(coursevote_compose(GAME_190, draw, NULL, 0, offered, 0, &rng, &p));
        int k, free_road = 0;
        for (int s = 0; s < 3; s++)
            if (s != p.road) assert(!(offered >> course_area(GAME_190, p.opt[s], &k) & 1));
        for (int s = 0; s < 3; s++) {   // a road whose destination no other road shares and is not offered
            int to = VOTE_ROADS[road_index(road3[s])].to, shared = 0;
            for (int j = 0; j < 3; j++) shared |= j != s && VOTE_ROADS[road_index(road3[j])].to == to;
            free_road |= !shared && !(offered >> to & 1);
        }
        if (free_road) assert(!(offered >> VOTE_ROADS[road_index(p.opt[p.road])].to & 1));
    }
    struct coursevote_offered o = {{0}, 0};
    assert(coursevote_offered_mask(&o) == 0);
    coursevote_offered_add(&o, 1u), coursevote_offered_add(&o, 2u);
    assert(coursevote_offered_mask(&o) == 3u);
    coursevote_offered_add(&o, 4u);   // the oldest one goes (COURSEVOTE_OFFERED_VOTES = 2)
    assert(COURSEVOTE_OFFERED_VOTES != 2 || coursevote_offered_mask(&o) == 6u);
    // a lobby that votes on and on (1.9.0): what each vote shows against the two before it
    long chain = 0, course_again = 0, road_again = 0, chain_added = 0, chain_courses = 0;
    for (int from = LAGOON, v = 0; v < 2000; v++) {
        int rs[VOTE_ROAD_COUNT], n = 0, pick[3];
        for (int i = 0; i < VOTE_ROAD_COUNT; i++)
            if (VOTE_ROADS[i].from == from) rs[n++] = i;
        if (n < 3) { from = LAGOON, v--; continue; }   // a place with fewer roads: not the plain draw, start over
        for (int i = 0; i < 3; i++) {
            int again;
            do {
                t = t * 1103515245u + 12345u;
                pick[i] = rs[(t >> 8) % (uint32_t)n];
                again = 0;
                for (int j = 0; j < i; j++) again |= pick[j] == pick[i];
            } while (again);
        }
        static uint32_t raced[COURSEVOTE_KEEP_RACED];
        static int n_raced;
        static struct coursevote_offered last;
        int ra = (int)((t >> 4) % VOTE_AREA_COUNT);
        uint32_t draw[4] = {VOTE_ROADS[pick[0]].id, VOTE_ROADS[pick[1]].id, VOTE_ROADS[pick[2]].id,
                            VOTE_AREAS_190[ra].id[0]};
        uint32_t before = coursevote_offered_mask(&last);
        assert(coursevote_compose(GAME_190, draw, raced, n_raced, before, 0, &rng, &p));
        coursevote_offered_add(&last, p.shown);
        chain++;
        for (int s = 0; s < 3; s++) {
            int k, a = s == p.road ? VOTE_ROADS[road_index(p.opt[s])].to : course_area(GAME_190, p.opt[s], &k);
            if (s == p.road) road_again += before >> a & 1;
            else course_again += before >> a & 1, chain_added += k > 0, chain_courses++;
        }
        t = t * 1103515245u + 12345u;   // the lobby's pick: any of the four
        int win = (int)((t >> 10) % 4u), k;
        uint32_t id = p.opt[win];
        from = win == p.road ? VOTE_ROADS[road_index(id)].to : course_area(GAME_190, id, &k);
        memmove(raced + 1, raced, sizeof raced - sizeof raced[0]);
        raced[0] = id, n_raced += n_raced < COURSEVOTE_KEEP_RACED;
    }
    assert(course_again == 0);   // a course never shows a place of the two votes before it
    printf("course vote: a lobby's %ld votes: a course again 0, the road again %ld; added layouts %ld of %ld courses\n",
           chain, road_again, chain_added, chain_courses);
    // 2.2.3: a draw that is not three roads of one area (2.2.2's reports) still gets 2 courses + 1 road + Random: a
    // course in a road's slot, roads of two areas, no road at all (the area then where the last race ended), the 16:08
    // UTC vote of 2027-01-01 (two roads of Rafting River and Boo Cinema); no road where the area has none or is unknown
    uint32_t other[3];
    assert(road_slots_from(CINEMA, 0, other));
    const uint32_t cin = VOTE_AREAS_190[CINEMA].id[0], lag = VOTE_AREAS_190[LAGOON].id[0];
    const uint32_t rainbow = VOTE_AREAS_190[RAINBOW].id[0], lava = VOTE_AREAS_190[LAVA].id[0];
    struct { uint32_t draw[4], last; int from; } odd[] = {
        {{VOTE_AREAS_190[0].id[0], road3[1], road3[2], 0}, 0, LAGOON},
        {{road3[0], other[1], road3[2], 0}, 0, LAGOON},
        {{road3[0], other[1], road3[2], 0}, cin, CINEMA},
        {{cin, lava, VOTE_AREAS_190[1].id[0], 0}, lag, LAGOON},
        {{cin, lava, VOTE_AREAS_190[1].id[0], 0}, road3[0], VOTE_ROADS[road_index(road3[0])].to},
        {{0xf640c6cdu, 0x3c4a0398u, 0x73b19581u, 0xdf561e57u}, 0, RAFTING},
        {{cin, lava, lag, 0}, 0, -1},
        {{cin, lava, lag, 0}, rainbow, -1},
        {{1, 2, 3, lava}, 0, -1},
    };
    for (size_t v = 0; v < sizeof odd / sizeof odd[0]; v++)
        for (int i = 0; i < 100; i++) {
            const uint32_t last[1] = {odd[v].last};
            assert(coursevote_compose(GAME_190, odd[v].draw, last, odd[v].last ? 1 : 0, 0, 0, &rng, &p));
            uint32_t used = odd[v].from >= 0 ? 1u << odd[v].from : 0;
            int k, roads = 0;
            for (int s = 0; s < 3; s++) {
                int a;
                if (s == p.road) {
                    const int rd = road_index(p.opt[s]);
                    assert(rd >= 0 && VOTE_ROADS[rd].from == odd[v].from);
                    a = VOTE_ROADS[rd].to, roads++;
                } else {
                    a = course_area(GAME_190, p.opt[s], &k);
                }
                assert(a >= 0 && !(used >> a & 1));   // four different areas, none the current one
                used |= 1u << a;
            }
            assert(roads == (odd[v].from >= 0));
            const int a3 = course_area(GAME_190, p.opt[3], &k);
            assert(a3 >= 0 && !(used >> a3 & 1));
        }
    uint32_t good[4] = {road3[0], road3[1], road3[2], 0};
    assert(!coursevote_compose(GAME_100, good, NULL, 0, 0, 0, &rng, &p) && coursevote_compose(GAME_190, good, NULL, 0, 0, 0, &rng, &p));
    assert(!coursevote_compose(GAME_190, NULL, NULL, 0, 0, 0, &rng, &p));
    const uint32_t alien[4] = {1, 2, 3, 4}, after_lag[1] = {lag};   // no race the table knows: another kind of vote
    assert(!coursevote_compose(GAME_190, alien, after_lag, 1, 0, 0, &rng, &p));
    // the 2.1.x guests' rule: off without the transition; with it, a road only after a course whose hash says so
    uint32_t road_after = 0, course_after = 0;
    for (uint32_t c = 1; !road_after || !course_after; c++) *(fmix(c) % 3 == 0 ? &road_after : &course_after) = c;
    assert(!coursevote_no_road(0, 0) && !coursevote_no_road(0, course_after) && !coursevote_no_road(0, road_after));
    assert(coursevote_no_road(1, 0) && coursevote_no_road(1, course_after) && !coursevote_no_road(1, road_after));
    printf("course vote: %ld votes composed; SNES Mario Circuit in the courses: G %ld, A %ld, B %ld, C %ld\n", votes, sfc[0],
           sfc[1], sfc[2], sfc[3]);
}

// ---- the vote the host writes, through the hooks: written into the node's options, sent again with the game's send
// (registers, stack arguments, time), the host's own vote node set to it; the game's vote for other ways
static void test_author(void) {
    lay_out();
    const uint32_t cinema_b = 904505590u;   // Race_Cinema_B_00: far from Salty Salty Speedway
    uint32_t r[3];
    assert(road_slots_from(LAGOON, 0, r));
    g_roads_from = LAGOON, g_road_skip = 0, g_random_id = cinema_b;
    // 2.2.1: written in the game's own send, the one message (no send of the mod's)
    new_vote(1), g_sends = 0, g_own_sends = 0, draw(g_vt);
    assert(!g_sends && g_sent == 1 && g_own_sends == 1);
    int roads = 0;
    for (int i = 0; i < 4; i++) {
        assert(!r32(g_opt[i]) && r32(g_opt[i] + 4) == r32(g_opt[i] + 8));   // as the game writes: type 0, id, id
        assert(g_own[i] == (uint32_t)option(i));                            // what the one message carries
        if (i < 3) roads += (uint32_t)option(i) == r[i];
    }
    assert(roads == 1 && (uint32_t)option(3) == cinema_b);
    assert(logged("wrote the vote into the game's own send: ") && logged("Random the game's; mode 0, flags 00000000; the game drew"));
    // 2.2.2: the outcome of every vote the game hosts, a breadcrumb and a report
    assert(logged("course vote: outcome: one message: rode the game's send; lookups 2/1"));
    vote_frame();   // the host's own vote node: the ids it sent
    for (int i = 0; i < 4; i++) assert(!r32(g_got[i]) && r32(g_got[i] + 4) == option(i));
    assert(logged("this game's own vote had other options than the ones it sent: set to them"));
    // the votes after it show other areas (the host remembers its last votes)
    uint32_t shown = 0;
    for (int i = 0; i < 3; i++) {
        int kk, ar = course_area(GAME_190, (uint32_t)option(i), &kk);
        shown |= 1u << (ar >= 0 ? ar : VOTE_ROADS[road_index((uint32_t)option(i))].to);
    }
    new_vote(1), draw(g_vt);
    for (int i = 0; i < 3; i++) {
        int kk, ar = course_area(GAME_190, (uint32_t)option(i), &kk);
        if (ar >= 0) assert(!(shown >> ar & 1));
    }
    // a send whose option pointers are not the node's: left as it is, and the vote sent after it (2.2.0's way)
    g_odd_ptr = 1, new_vote(1), g_sends = 0, g_own_sends = 0, draw(g_vt), g_odd_ptr = 0;
    assert(g_sends == 1 && g_sent == 2 && g_own_sends == 1);
    for (int i = 0; i < 4; i++) assert(g_msg[i][0] == 0 && g_msg[i][1] == (uint32_t)option(i));   // the second message
    assert(g_msg_time == (uint64_t)((int64_t)TA + TB) / 1000u);
    assert(logged("other option pointers than the node's: the vote goes second") && logged("wrote and sent the vote: "));
    assert(logged("outcome: two messages: not written: option 3 is not the node's; lookups 2/1 "
                  "hash 92a5f285"));
    // the vote send's lookup never comes from where the single send expects it: two messages, and the line says so
    g_send_ret_other = 1, new_vote(1), g_sends = 0, g_own_sends = 0, draw(g_vt), g_send_ret_other = 0;
    assert(g_sends == 1 && g_own_sends == 1);
    assert(logged("outcome: two messages: not written: the send's lookup never came; lookups 2/0 hash 00000000"));
    // a copied Random: an added layout of an area not shown
    g_random_id = 0, new_vote(1), g_sends = 0, draw(g_vt);
    int k = 0;
    assert(!g_sends && course_area(GAME_190, (uint32_t)option(3), &k) >= 0 && k > 0 && logged("Random picked"));
    // another rule's vote (mode 5): the game's, with Random drawn again as before
    g_mode = 5, new_vote(1), g_sends = 0, g_own_sends = 0, draw(g_vt);
    assert(!g_sends && g_sent == 1 + COURSEVOTE_RANDOM_TRIES && logged("the vote is the game's: mode 5, flags 00000000"));
    assert(g_own_sends == g_sent && road_index((uint32_t)option(0)) >= 0);   // the game's options, untouched
    assert(logged("outcome: the game's vote: not armed: not the plain way before the game's draw"));
    g_mode = 0, g_random_id = cinema_b;
    // a room's way: its course rule 3 is the game's; another rule, or no room, is written
    w32(g_g + A.cv_flags, 1u << 13), g_room_on = 1, w32(g_room + A.cv_room_rule, 3);
    new_vote(1), g_sends = 0, draw(g_vt);
    assert(!g_sends && logged("the vote is the game's: mode 0, flags 00002000"));
    for (int i = 0; i < 3; i++) assert((uint32_t)option(i) == r[i]);   // the game's roads, all three
    w32(g_room + A.cv_room_rule, 2), new_vote(1), g_sends = 0, draw(g_vt);
    roads = 0;
    for (int i = 0; i < 3; i++) roads += (uint32_t)option(i) == r[i];
    assert(!g_sends && roads == 1);
    g_room_on = 0, new_vote(1), g_sends = 0, draw(g_vt);
    roads = 0;
    for (int i = 0; i < 3; i++) roads += (uint32_t)option(i) == r[i];
    assert(!g_sends && roads == 1);
    w32(g_g + A.cv_flags, 0);
    // a guest draws and sends nothing
    new_vote(0), g_sends = 0, g_own_sends = 0, draw(g_vt);
    assert(!g_sends && !g_sent && !g_own_sends);
    // a guest that waited without options becomes the host: it draws, writes in its send, and votes on what it wrote
    new_vote(0), memset(g_opt, 0, sizeof g_opt), enter_send(), vote_frame();
    for (int i = 0; i < 4; i++) plat_sleep_ms(COURSEVOTE_GRACE_MS / 4 + 25), vote_frame();
    g_sends = 0, g_own_sends = 0, g_is_host = 1, vote_frame();
    assert(!g_sends && g_own_sends == 1 && got_all() && g_vote[A.vc_made] == 1);
    assert(logged("outcome: one message, as a new host: rode the game's send"));
    for (int i = 0; i < 4; i++) assert(r32(g_got[i] + 4) == option(i) && g_own[i] == (uint32_t)option(i));
    roads = 0;
    for (int i = 0; i < 3; i++) roads += (uint32_t)option(i) == r[i];
    assert(roads == 1);
    // a draw with no race the table knows (the fake courses 1..30): another kind of vote, the game's
    g_roads_from = -1, g_random_id = 0;
    new_vote(1), g_sends = 0, draw(g_vt);
    assert(!g_sends && logged("is not the current area's roads"));
    assert(logged("outcome: the game's vote: not written: the draw is not one the table knows"));
    assert(diag_votes >= 6);   // each outcome line went on to the reports
    // a guest logs each set of options it gets, once: a second set (2.2.0's two sends) shows as set 2
    new_vote(0), vote_frame();
    for (int i = 0; i < 4; i++) w32(g_got[i] + 4, 60u + (uint32_t)i);
    vote_frame(), vote_frame();
    w32(g_got[2] + 4, 70), vote_frame();
    assert(logged("the vote's options here: 0000003c 0000003d 0000003e 0000003f (set 1, 0 ms after the first; a guest"));
    assert(logged("the vote's options here: 0000003c 0000003d 00000046 0000003f (set 2, "));
    memset(g_got, 0, sizeof g_got), vote_frame();   // the next vote in the same node: its first set is set 1 again
    for (int i = 0; i < 4; i++) w32(g_got[i] + 4, 80u + (uint32_t)i);
    vote_frame();
    assert(logged("the vote's options here: 00000050 00000051 00000052 00000053 (set 1, "));
}

// ---- the vote's Random card (gameaddrs.h vp_*): the page lays its buttons out and asks C_Random for the Random one; on
// the plain way the mod then asks its own card for that holder, and for no other button
static _Alignas(16) uint8_t g_page[0xd00], g_btn[4][0x700];
static uint64_t g_btns[4];
static int g_pages, g_texs;
static char g_tex[4][16];   // what each button's holder was last asked for
static void game_page(Cpu *c) {
    assert(c->x[0] == host(g_page));
    g_pages++;
    for (int i = 0; i < 4; i++) snprintf(g_tex[i], sizeof g_tex[i], "%s", g_btn[i][A.vp_btn_random] ? "C_Random" : "course");
    c->x[0] = 1;
}
static void game_tex(Cpu *c) {   // (holder, &{name}, options[6]), both in guest memory below the caller's sp
    g_texs++;
    int b = -1;
    for (int i = 0; i < 4; i++)
        if (c->x[0] == host(g_btn[i] + A.vp_btn_tex)) b = i;
    assert(b >= 0 && c->x[1] < SP && c->x[1] >= host(g_stack) && c->x[2] < SP && c->x[2] >= host(g_stack));
    static const uint8_t opts[6] = {0, 0, 0, 0, 1, 1};
    assert(!memcmp((const void *)(uintptr_t)c->x[2], opts, 6));
    const char *name = (const char *)(uintptr_t)r64((const uint8_t *)(uintptr_t)c->x[1]);
    assert((uint64_t)(uintptr_t)name < SP && (uint64_t)(uintptr_t)name >= host(g_stack));
    snprintf(g_tex[b], sizeof g_tex[b], "%s", name);
    c->x[0] = 0;
}
static void page(void) {
    Cpu c;
    memset(&c, 0, sizeof c);
    w64(g_page, host(g_vtp));
    c.x[0] = host(g_page), c.pc = g_vtp[A.vp_slot], c.sp = SP, c.x[19] = 0x1919;
    int hooked = 0, before = g_pages;
    for (int i = 0; i < g_hooks; i++)
        if (g_hook[i].at == g_vtp[A.vp_slot]) {
            if (!g_plugin) c.pc = FN_PAGE;
            g_hook[i].fn(&c), hooked = 1;
        }
    assert(hooked && c.x[0] == 1 && g_pages == before + 1 && c.sp == SP && c.x[19] == 0x1919);
}
static void test_card(void) {
    for (int i = 0; i < 4; i++) g_btns[i] = host(g_btn[i]), g_btn[i][A.vp_btn_random] = i == 3;
    w32(g_page + A.vp_btn_count, 4), w64(g_page + A.vp_btns, host(g_btns));
    g_mode = 0, w32(g_g + A.cv_flags, 0), g_room_on = 0;
    page();   // the plain way: Random gets ours, the courses keep theirs
    assert(g_texs == 1 && !strcmp(g_tex[3], COURSEVOTE_CARD) && !strcmp(g_tex[0], "course") && !strcmp(g_tex[2], "course"));
    assert(logged("the vote's Random card: " COURSEVOTE_CARD " (1 of 4 button(s)"));
    g_mode = 5, page();   // another rule's vote: the game's
    assert(g_texs == 1 && !strcmp(g_tex[3], "C_Random"));
    g_mode = 0, w32(g_g + A.cv_flags, 1u << 13), g_room_on = 1, w32(g_room + A.cv_room_rule, 3);
    page();   // a room whose own rule skips roads: the game's
    assert(g_texs == 1 && !strcmp(g_tex[3], "C_Random"));
    w32(g_room + A.cv_room_rule, 0), page();   // a room as plain as the plain draw: ours
    assert(g_texs == 2 && !strcmp(g_tex[3], COURSEVOTE_CARD));
    w32(g_g + A.cv_flags, 0), g_room_on = 0;
    g_btn[3][A.vp_btn_random] = 0, page();   // no button shows Random
    assert(g_texs == 2 && logged("none shows Random (0 of 4"));
    w32(g_page + A.vp_btn_count, 0x7fff), page();   // a count no page has: nothing read past it
    assert(g_texs == 2);
    w32(g_page + A.vp_btn_count, 4), g_btn[3][A.vp_btn_random] = 1;
}

int main(int argc, char **argv) {
    assert(argc > 2 && (!strcmp(argv[1], "host") || !strcmp(argv[1], "plugin")));
    g_plugin = !strcmp(argv[1], "plugin");
    test_lists();
    plat_set_home(argv[2]);   // where this run's mkwmp.log goes
    log_init();
    install();
    test_draw();
    test_first_draw();
    test_new_host();
    test_random();
    test_compose();
    test_author();
    test_card();
    printf("course vote (%s): the lists, the guards, the draw, the empty options, the new host, Random, the vote the host "
           "writes, the Random card and their log passed\n", argv[1]);
    return 0;
}
