// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Communication errors told to the server (diag.h), the pure part: what a report holds and what is cut out of it (the
// player's name, account ids, uids, addresses), what an answer means, the queue of reports that wait for a seat.
//
//   $zig = "C:\Users\alcmo\tools\zig-x86_64-windows-0.15.2\zig.exe"; $s = "native\probe\src"; $n = "npln\mod-core\src"
//   & $zig cc -target x86_64-windows-gnu -O1 -Wall -Wextra -Werror -DDIAG_PURE -I$s -I$n -o scratch\test_diag.exe `
//       native\probe\tests\test_diag.c $s\diag.c $s\breadcrumbs.c $n\seatapi.c $n\plat_win.c $n\plat_http_win.c -lwinhttp -lcrypt32
//   scratch\test_diag.exe
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "diag.h"
#include "plat.h"

#define HAS(json, s) (strstr((json), (s)) != NULL)

static void cut_name(void) {
    char out[128];
    diag_cut_name("seat: joined as Rafa: seated with a ticket", "rafa", out, sizeof out);
    assert(!strcmp(out, "seat: joined as <me>: seated with a ticket"));
    diag_cut_name("RAFA and rafa", "Rafa", out, sizeof out);
    assert(!strcmp(out, "<me> and <me>"));
    diag_cut_name("a b c", "a", out, sizeof out);   // a one-letter name is left: it would cut every such letter
    assert(!strcmp(out, "a b c"));
    diag_cut_name("nothing here", NULL, out, sizeof out);
    assert(!strcmp(out, "nothing here"));
    diag_cut_name("Rafa Rafa Rafa", "Rafa", out, 8);   // cut short, still terminated
    assert(strlen(out) == 7);
}

static void report(void) {
    static SeatApiDiag d;
    DiagError e = {NULL, 0x9b928162u, {0x35ce38, 0x20d43dc, 0x1000, 0, 0, 0}, 3, 100000, 1767032063000LL};
    DiagContext c = {"1.9.0", "2.1.4", "pc", "created", "9836b38d-1234-5678-9abc-def012345678", 1, 4.5, 28.4, 7, 13, 14, 2};
    CrumbEvent ev[4] = {
        {72000, 1, "seat: joined as Rafa: seated with a ticket"},
        {80000, 1, "plugin: mkwmp: account id 0xfdce68175e65999"},
        {90000, 1, "Pia UDP send 51257 -> 189.124.13.171:1753 (93 bytes)"},
        {99500, 1, "room: uid 0fa1b2c3-d4e5-f607-1829-3a4b5c6d7e8f left; error at main+0x243df40"},
    };
    const char *json = diag_build(&d, &e, &c, ev, 4, "rafa");
    assert(json);
    assert(HAS(json, "\"kind\":\"comm_error\""));
    assert(HAS(json, "\"error\":\"0x9b928162\""));
    assert(HAS(json, "\"frames\":[\"main+0x35ce38\",\"main+0x20d43dc\",\"main+0x1000\"]"));
    assert(HAS(json, "\"game\":\"1.9.0\"") && HAS(json, "\"mod\":\"2.1.4\"") && HAS(json, "\"platform\":\"pc\""));
    assert(HAS(json, "\"mesh\":\"created\""));
    assert(HAS(json, "\"lobby\":\"9836b38d\"") && !HAS(json, "9836b38d-"));   // the first 8, as the server's lines
    assert(HAS(json, "\"isHost\":true"));
    assert(HAS(json, "\"raceSecs\":28.4"));
    assert(HAS(json, "\"matchSeq\":7") && HAS(json, "\"peers5s\":13") && HAS(json, "\"peers60s\":14"));
    assert(HAS(json, "\"suppressed\":2"));
    assert(HAS(json, "\"at\":1767032063000"));
    // the breadcrumbs: ages back from the error, oldest first; nothing that names a player, no address
    assert(HAS(json, "\"-28.0s seat: joined as <me>: seated with a ticket\""));
    assert(HAS(json, "account id <id>") && !HAS(json, "fdce68175e65999"));
    assert(!HAS(json, "189.124") && !HAS(json, "1753"));
    assert(HAS(json, "uid <uid> left") && !HAS(json, "0fa1b2c3"));
    assert(HAS(json, "main+0x243df40"));   // a main offset is no id
    assert(!HAS(json, "Rafa") && !HAS(json, "rafa"));
    char *log = strstr(json, "\"log\":[");
    assert(log && strstr(log, "-0.5s room"));
    assert(json[strlen(json) - 1] == '}');

    // nothing known: null, never a made-up value
    DiagContext none = {"", "dev", "ps5", "", "", -1, -1, -1, 0, 0, 0, 0};
    e.nframes = 0;
    json = diag_build(&d, &e, &none, NULL, 0, NULL);
    assert(json);
    assert(HAS(json, "\"game\":null") && HAS(json, "\"mesh\":null") && HAS(json, "\"lobby\":null"));
    assert(HAS(json, "\"isHost\":null") && HAS(json, "\"raceSecs\":null") && HAS(json, "\"roomAgeSecs\":null"));
    assert(HAS(json, "\"frames\":[]"));

    // a full ring: the newest DIAG_LOG_LINES, and the report still fits the server's limit
    static CrumbEvent many[CRUMB_EVENTS];
    for (int i = 0; i < CRUMB_EVENTS; i++) {
        many[i].ms = 1000 + (uint64_t)i;
        memset(many[i].text, 'a' + i % 26, CRUMB_TEXT - 1);
        many[i].text[CRUMB_TEXT - 1] = 0;
        snprintf(many[i].text, 12, "event %03d", i);
        many[i].text[9] = ' ';
    }
    e.at_ms = 2000;
    json = diag_build(&d, &e, &c, many, CRUMB_EVENTS, "rafa");
    assert(json && strlen(json) <= SEATAPI_DIAG_MAX);
    assert(!HAS(json, "event 023") && HAS(json, "event 024") && HAS(json, "event 063"));

    // a lost mesh: its own kind, no error id and no frames, the same context and breadcrumbs
    DiagError lost = {"mesh_lost", 0, {0x1234, 0, 0, 0, 0, 0}, 1, 100000, 1767032063000LL};
    json = diag_build(&d, &lost, &c, ev, 4, "rafa");
    assert(json && HAS(json, "\"kind\":\"mesh_lost\"") && HAS(json, "\"error\":null") && HAS(json, "\"frames\":[]"));
    assert(HAS(json, "\"lobby\":\"9836b38d\"") && HAS(json, "\"peers60s\":14") && HAS(json, "-0.5s room"));

    // the host's course vote (2.2.2): its own kind, and its outcome line reaches the server whole (the hash and the
    // main offsets are shorter than an id)
    CrumbEvent vote[1] = {{99800, 1, "course vote: outcome: two messages: not written: the send's lookup never came; "
                                     "lookups 2/0 hash 00000000 x30 a6e970 ext -"}};
    DiagError ve = {"vote", 0, {0}, 0, 100000, 1767032063000LL};
    json = diag_build(&d, &ve, &c, vote, 1, "rafa");
    assert(json && HAS(json, "\"kind\":\"vote\"") && HAS(json, "\"error\":null") && HAS(json, "\"frames\":[]"));
    assert(HAS(json, "-0.2s course vote: outcome: two messages: not written: the send's lookup never came; lookups 2/0 "
                     "hash 00000000 x30 a6e970 ext -"));

    // netsnap.h's lines reach the server whole: the phase groups are no id, and a gamertag made of the same digits or
    // words ("22", "act") leaves them alone, while it is still cut from every other line
    CrumbEvent snap[3] = {
        {99000, 1, "netsnap: phase 22222.22222.22222.22221.00000.0 ri ffffff/800000/0/0 | play ffffff racers 7fffff"},
        {99000, 1, "netsnap: table 24 act 23 loc 800000 | racing 7fffff | stations 22 | members 24 with station 22"},
        {99500, 1, "seat: joined as 22"},
    };
    json = diag_build(&d, &e, &c, snap, 3, "22");
    assert(json && HAS(json, "phase 22222.22222.22222.22221.00000.0 ri ffffff/800000/0/0") && !HAS(json, "<id>"));
    assert(HAS(json, "stations 22 | members 24 with station 22") && HAS(json, "joined as <me>"));
    json = diag_build(&d, &e, &c, snap, 3, "act");
    assert(json && HAS(json, "table 24 act 23 loc"));
}

// When a lost mesh is reported: nothing in for 20 s while this game still sends, online, in a room of 2+, no error.
// Steps a second apart; in/out are the ages of the last packet each way.
static void mesh_step(void) {
    DiagMesh m = {0, 0, 0};
    const uint64_t NONE = UINT64_MAX;
    assert(!diag_mesh_step(&m, 1, 1, 0, 0, 1000, 0) && !m.armed);     // alone in the room: never armed
    assert(!diag_mesh_step(&m, 1, 0, 0, 0, 2000, 0) && !m.armed);     // no room told yet
    assert(!diag_mesh_step(&m, 1, 5, NONE, 0, 3000, 0) && !m.armed);  // nothing ever came in
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, 4000, 0) && m.armed);  // a room of 5 that answers: armed
    // the mesh stops answering a game that keeps sending: reported 15 s after the 5 s of nothing, once
    uint64_t t = 4000;
    for (uint64_t in = 5000; in < 20000; in += 1000) assert(!diag_mesh_step(&m, 1, 5, in, 100, t += 1000, 0));
    assert(diag_mesh_step(&m, 1, 5, 20000, 100, t += 1000, 0) && !m.armed);
    assert(!diag_mesh_step(&m, 1, 5, 21000, 100, t += 1000, 0));      // once
    // packets in again: armed again; a short gap is nothing
    assert(!diag_mesh_step(&m, 1, 5, 300, 100, t += 1000, 0) && m.armed);
    assert(!diag_mesh_step(&m, 1, 5, 3000, 100, t += 1000, 0) && m.armed && !m.silent_since);
    // the game stops sending too (a new search, the menu): its own leave, never reported
    assert(!diag_mesh_step(&m, 1, 5, 6000, 6000, t += 1000, 0) && !m.armed);
    for (int i = 0; i < 30; i++) assert(!diag_mesh_step(&m, 1, 5, 7000 + 1000u * i, 100, t += 1000, 0));
    // an error posted during the silence (or up to a minute before it) covers it
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    uint64_t err = t + 8000;
    for (uint64_t in = 5000; in <= 30000; in += 1000) {
        t += 1000;
        assert(!diag_mesh_step(&m, 1, 5, in, 100, t, t > err ? err : 0));
    }
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, err) && m.armed);   // 40 s after that error: covered still
    for (uint64_t in = 5000; in <= 20000; in += 1000) assert(!diag_mesh_step(&m, 1, 5, in, 100, t += 1000, err));
    // online ends during a silence: not reported
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    assert(!diag_mesh_step(&m, 1, 5, 6000, 100, t += 1000, 0) && m.silent_since);
    assert(!diag_mesh_step(&m, 0, 5, 7000, 100, t += 1000, 0) && !m.armed && !m.silent_since);
    for (int i = 0; i < 30; i++) assert(!diag_mesh_step(&m, 1, 5, 8000 + 1000u * i, 100, t += 1000, 0));
    // the seat drops the room (none, then 1) and one send comes 3 s late during the silence: still reported
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    assert(!diag_mesh_step(&m, 1, 5, 5000, 100, t += 1000, 0) && m.silent_since);
    for (uint64_t in = 6000; in < 20000; in += 1000) {
        int room = in < 10000 ? 5 : in < 14000 ? 0 : 1;
        uint64_t out = in == 12000 ? 3000 : 100;
        assert(!diag_mesh_step(&m, 1, room, in, out, t += 1000, 0));
    }
    assert(diag_mesh_step(&m, 1, 1, 20000, 100, t += 1000, 0));
    // the seat drops the room in the seconds before the silence starts: the room while it answered counts, reported
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    assert(!diag_mesh_step(&m, 1, 0, 3000, 100, t += 1000, 0));
    for (uint64_t in = 5000; in < 20000; in += 1000) assert(!diag_mesh_step(&m, 1, 0, in, 100, t += 1000, 0));
    assert(diag_mesh_step(&m, 1, 0, 20000, 100, t += 1000, 0));
    // the room was down to this player while packets still came in: no silence starts, nothing
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    assert(!diag_mesh_step(&m, 1, 1, 400, 100, t += 1000, 0) && m.room_answering == 1);
    assert(!diag_mesh_step(&m, 1, 1, 5000, 100, t += 1000, 0) && !m.armed && !m.silent_since);
    for (int i = 0; i < 30; i++) assert(!diag_mesh_step(&m, 1, 5, 6000 + 1000u * i, 100, t += 1000, 0));
    // an error more than a minute before the silence does not cover it
    assert(!diag_mesh_step(&m, 1, 5, 200, 100, t += 1000, 0) && m.armed);
    err = t - 70000;
    for (uint64_t in = 5000; in < 20000; in += 1000) assert(!diag_mesh_step(&m, 1, 5, in, 100, t += 1000, err));
    assert(diag_mesh_step(&m, 1, 5, 20000, 100, t += 1000, err));
}

static void outcome(void) {
    assert(diag_outcome(204, "") == DIAG_SENT);
    assert(diag_outcome(404, "SESSION_NOT_FOUND") == DIAG_KEEP);   // no seat now: for the next one
    assert(diag_outcome(404, "HTTP_404") == DIAG_DROP);            // a server without the route
    assert(diag_outcome(404, "") == DIAG_DROP);                    // the old MKWMP launcher: no such route
    assert(diag_outcome(0, "") == DIAG_KEEP);                      // no answer
    assert(diag_outcome(503, "") == DIAG_KEEP);
    assert(diag_outcome(429, "RATE_LIMITED") == DIAG_DROP);        // counted in the next one instead
    assert(diag_outcome(400, "DATA_INVALID") == DIAG_DROP);
    assert(diag_outcome(413, "") == DIAG_DROP);
    assert(diag_outcome(415, "HTTP_415") == DIAG_DROP);
}

static void queue(void) {
    char q[256] = "", out[64];
    assert(diag_queue_count(q) == 0);
    assert(!diag_queue_pop(q, out, sizeof out));
    assert(!diag_queue_add(q, sizeof q, ""));
    assert(!diag_queue_add(q, sizeof q, "{\"a\":1}\n{\"b\":2}"));   // one report a line
    for (int i = 0; i < DIAG_QUEUE_MAX + 2; i++) {
        char j[32];
        snprintf(j, sizeof j, "{\"n\":%d}", i);
        assert(diag_queue_add(q, sizeof q, j));
    }
    assert(diag_queue_count(q) == DIAG_QUEUE_MAX);   // the oldest went
    assert(diag_queue_pop(q, out, sizeof out) && !strcmp(out, "{\"n\":2}"));
    assert(diag_queue_count(q) == DIAG_QUEUE_MAX - 1);
    // what does not fit the buffer pushes the oldest out
    char small[40] = "";
    assert(diag_queue_add(small, sizeof small, "{\"x\":\"aaaaaaaaaaaa\"}"));
    assert(diag_queue_add(small, sizeof small, "{\"y\":\"bbbbbbbbbbbb\"}"));
    assert(diag_queue_count(small) == 1 && !strcmp(small, "{\"y\":\"bbbbbbbbbbbb\"}\n"));
    // a report too long for out is dropped, not left to block the queue
    char tiny[4];
    assert(!diag_queue_pop(small, tiny, sizeof tiny) && diag_queue_count(small) == 0);
}

// The room a report's roomAgeSecs and mesh come from: when this player came into the lobby, and whether it was alone.
static void room_entry(void) {
    const uint32_t alone[] = {7}, three[] = {3, 7, 9}, four[] = {2, 5, 7, 8};
    CrumbRoom r;
    crumb_room("lobby-a", 7, alone, 1, 0);
    assert(crumb_room_get(&r) && r.entered_n == 1 && r.since == r.ms);
    uint64_t since = r.since;
    plat_sleep_ms(20);
    crumb_room("lobby-a", 7, three, 3, 0);   // others came: still the room this player made
    assert(crumb_room_get(&r) && r.n == 3 && r.entered_n == 1 && r.since == since && r.ms > since);
    assert(r.entered_first == 7);
    crumb_room("lobby-b", 7, four, 4, 0);    // moved into a room already there
    assert(crumb_room_get(&r) && r.entered_n == 4 && r.entered_first == 2 && r.since == r.ms && r.since > since);
    since = r.since;
    crumb_room(NULL, 0, NULL, 0, 0);         // a reply without the room (the seat dropped a stale one)...
    assert(!crumb_room_get(&r) && r.since == 0 && r.entered_n == 0);
    plat_sleep_ms(20);
    crumb_room("lobby-b", 7, three, 3, 0);   // ...and it is back: the same entry
    assert(crumb_room_get(&r) && r.since == since && r.entered_n == 4 && r.entered_first == 2);
    crumb_room_reset();                      // left online: the same lobby later is a new entry
    plat_sleep_ms(20);
    crumb_room("lobby-b", 7, three, 3, 0);
    assert(crumb_room_get(&r) && r.since > since && r.entered_n == 3 && r.entered_first == 3);
    crumb_room("lobby-c", 7, NULL, 0, 0);    // a room without its list: size unknown
    assert(crumb_room_get(&r) && r.entered_n == 0 && r.entered_first == 0);
    crumb_room_reset();
    assert(!crumb_room_get(&r));
}

int main(void) {
    cut_name();
    report();
    outcome();
    queue();
    room_entry();
    mesh_step();
    puts("diag: ok");
    return 0;
}
