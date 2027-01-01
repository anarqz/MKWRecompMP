// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Communication errors, told to the server (diag.h).
#include "diag.h"
#include "netsnap.h"

#include "config.h"
#include "launcher.h"
#include "log.h"
#include "plat.h"
#include "rosterhook.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MKWMP_VERSION
#define MKWMP_VERSION "dev"
#endif

#if defined(__PROSPERO__)
#define DIAG_PLATFORM "ps5"
#elif defined(_WIN32)
#define DIAG_PLATFORM "pc"
#elif defined(__linux__)
#define DIAG_PLATFORM "linux"
#else
#define DIAG_PLATFORM "other"
#endif

// ---- pure ----------------------------------------------------------------------------------------------------------

void diag_cut_name(const char *s, const char *name, char *out, size_t cap) {
    if (!cap) return;
    size_t nl = name ? strlen(name) : 0, o = 0;
    while (*s && o + 1 < cap) {
        if (nl >= 2) {   // a one-letter name would cut every such letter
            size_t k = 0;
            while (k < nl && s[k] && tolower((unsigned char)s[k]) == tolower((unsigned char)name[k])) k++;
            if (k == nl) {
                for (const char *m = "<me>"; *m && o + 1 < cap; m++) out[o++] = *m;
                s += nl;
                continue;
            }
        }
        out[o++] = *s++;
    }
    out[o] = 0;
}

// s with what names a player cut out: every hex number of 12 digits or more (account ids, as "account id 0x..." has
// them; the guest's main offsets are shorter) as <id>, and every UUID (8-4-4-4-12 hex: uids) as <uid>.
static void cut_ids(const char *s, char *out, size_t cap) {
    size_t o = 0;
    while (*s && o + 1 < cap) {
        const char *p = s;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
        size_t hex = 0;
        while (isxdigit((unsigned char)p[hex])) hex++;
        int uuid = hex == 8 && p == s;
        if (uuid) {   // 8-4-4-4-12
            static const int part[] = {4, 4, 4, 12};
            const char *q = p + 8;
            for (int i = 0; i < 4 && uuid; i++) {
                if (*q != '-') { uuid = 0; break; }
                q++;
                int k = 0;
                while (k < part[i] && isxdigit((unsigned char)q[k])) k++;
                if (k != part[i]) uuid = 0;
                q += k;
            }
            if (uuid && !isxdigit((unsigned char)*q)) {
                for (const char *m = "<uid>"; *m && o + 1 < cap; m++) out[o++] = *m;
                s = q;
                continue;
            }
        }
        if (hex >= 12 && !isalnum((unsigned char)p[hex])) {
            for (const char *m = "<id>"; *m && o + 1 < cap; m++) out[o++] = *m;
            s = p + hex;
            continue;
        }
        // copy the run as it is (a word, or one other character), so a long hex inside a word is not cut from its middle
        if (isalnum((unsigned char)*s)) {
            while (isalnum((unsigned char)*s) && o + 1 < cap) out[o++] = *s++;
        } else {
            out[o++] = *s++;
        }
    }
    out[o] = 0;
}

const char *diag_build(SeatApiDiag *d, const DiagError *e, const DiagContext *c, const CrumbEvent *ev, int nev,
                       const char *own_name) {
    char id[16], frames[DIAG_FRAMES][24];
    const char *fp[DIAG_FRAMES];
    int comm = !e->kind || !strcmp(e->kind, "comm_error");
    snprintf(id, sizeof id, "%#010x", e->id);
    int nf = !comm || e->nframes < 0 ? 0 : e->nframes > DIAG_FRAMES ? DIAG_FRAMES : e->nframes;
    for (int i = 0; i < nf; i++) {
        snprintf(frames[i], sizeof frames[i], "main+%#llx", (unsigned long long)e->frames[i]);
        fp[i] = frames[i];
    }
    seatapi_diag_begin(d, comm ? "comm_error" : e->kind);
    seatapi_diag_str(d, "error", comm ? id : NULL);
    seatapi_diag_strs(d, "frames", fp, nf);
    seatapi_diag_str(d, "game", c->game && *c->game ? c->game : NULL);
    seatapi_diag_str(d, "mod", c->mod && *c->mod ? c->mod : NULL);
    seatapi_diag_str(d, "platform", c->platform);
    seatapi_diag_str(d, "mesh", c->mesh && *c->mesh ? c->mesh : NULL);
    if (c->lobby && *c->lobby) {
        char lobby[9];
        snprintf(lobby, sizeof lobby, "%s", c->lobby);   // the first 8, as the server's lines have it
        seatapi_diag_str(d, "lobby", lobby);
    } else {
        seatapi_diag_str(d, "lobby", NULL);
    }
    seatapi_diag_bool(d, "isHost", c->host);
    seatapi_diag_num(d, "roomAgeSecs", c->room_age_s < 0 ? 0.0 / 0.0 : c->room_age_s);
    seatapi_diag_num(d, "raceSecs", c->match_s < 0 ? 0.0 / 0.0 : c->match_s);
    seatapi_diag_int(d, "matchSeq", c->match_seq);
    seatapi_diag_int(d, "peers5s", c->peers_5s);
    seatapi_diag_int(d, "peers60s", c->peers_60s);
    seatapi_diag_int(d, "suppressed", c->suppressed);
    seatapi_diag_int(d, "at", e->at_unix_ms);

    // the breadcrumbs, newest DIAG_LOG_LINES: "-12.3s text", the age counted back from the error
    static char lines[DIAG_LOG_LINES][SEATAPI_DIAG_LINE_MAX + 1];
    const char *lp[DIAG_LOG_LINES];
    int first = nev > DIAG_LOG_LINES ? nev - DIAG_LOG_LINES : 0, n = 0;
    for (int i = first; i < nev; i++) {
        char a[CRUMB_TEXT + 16], b[CRUMB_TEXT + 16];
        double age = ev[i].ms <= e->at_ms ? (double)(e->at_ms - ev[i].ms) / 1000.0 : 0.0;
        // netsnap.h's lines hold only numbers: a short gamertag such as "22" or "act" would cut them to pieces
        if (!strncmp(ev[i].text, NETSNAP_PREFIX, sizeof NETSNAP_PREFIX - 1)) snprintf(a, sizeof a, "%s", ev[i].text);
        else diag_cut_name(ev[i].text, own_name, a, sizeof a);
        cut_ids(a, b, sizeof b);
        snprintf(lines[n], sizeof lines[n], "-%.1fs %s", age, b);
        lp[n] = lines[n];
        n++;
    }
    seatapi_diag_log(d, lp, n);
    return seatapi_diag_end(d);
}

int diag_mesh_step(DiagMesh *m, int online, int room_n, uint64_t in_age_ms, uint64_t out_age_ms, uint64_t now_ms,
                   uint64_t last_error_ms) {
    if (!online) {   // left online: its own path, not a lost mesh
        m->armed = 0, m->silent_since = 0;
        return 0;
    }
    if (in_age_ms < DIAG_MESH_SILENT_MS) {   // the mesh answers
        if (in_age_ms <= 1000) {   // a packet in the last second: the room as it is while the mesh still runs
            if (room_n >= 2) m->armed = 1;
            m->room_answering = room_n;
        }
        m->silent_since = 0;
        return 0;
    }
    if (!m->armed) return 0;
    // this game stopped sending too (for as long as the silence counts): it left on its own. One late send is not that.
    if (out_age_ms >= DIAG_MESH_SILENT_MS) {
        m->armed = 0, m->silent_since = 0;
        return 0;
    }
    if (!m->silent_since) {
        // a room of others while the mesh last answered; after that the seat may drop the room before the report (it
        // is what a server that closed the streams does), so a smaller room or none later does not cancel it. A room
        // really down to this player alone has nobody sending in, and never arms.
        if (m->room_answering < 2) {
            m->armed = 0;
            return 0;
        }
        m->silent_since = now_ms;
    }
    uint64_t began = now_ms > in_age_ms ? now_ms - in_age_ms : 0;   // the last packet in
    if (last_error_ms && last_error_ms + DIAG_MESH_QUIET_MS >= began) {   // an error's report covers it
        m->armed = 0, m->silent_since = 0;
        return 0;
    }
    if (now_ms - m->silent_since < DIAG_MESH_CONFIRM_MS) return 0;
    m->armed = 0, m->silent_since = 0;
    return 1;
}

int diag_outcome(int status, const char *code) {
    if (status >= 200 && status <= 299) return DIAG_SENT;
    if (status == 404) return code && !strcmp(code, "SESSION_NOT_FOUND") ? DIAG_KEEP : DIAG_DROP;   // else no such route
    if (status == 0 || status == 408 || status >= 500) return DIAG_KEEP;   // no answer, or the server could not take it
    return DIAG_DROP;   // 400 / 413 / 415: it will never be taken; 429: the minute was used, it is counted instead
}

int diag_queue_count(const char *q) {
    int n = 0;
    for (; *q; q++)
        if (*q == '\n') n++;
    return n;
}

int diag_queue_add(char *q, size_t cap, const char *json) {
    size_t len = strlen(json), have = strlen(q);
    if (!len || memchr(json, '\n', len) || len + 2 > cap) return 0;
    while (have && (diag_queue_count(q) >= DIAG_QUEUE_MAX || have + len + 2 > cap)) {   // drop the oldest
        char *nl = strchr(q, '\n');
        size_t cut = nl ? (size_t)(nl - q) + 1 : have;
        memmove(q, q + cut, have - cut + 1);
        have -= cut;
    }
    memcpy(q + have, json, len);
    q[have + len] = '\n';
    q[have + len + 1] = 0;
    return 1;
}

int diag_queue_pop(char *q, char *out, size_t cap) {
    char *nl = strchr(q, '\n');
    if (!nl) return 0;
    size_t len = (size_t)(nl - q);
    int ok = len + 1 <= cap;
    if (ok) memcpy(out, q, len), out[len] = 0;
    memmove(q, nl + 1, strlen(nl + 1) + 1);
    return ok;
}

// ---- the hooks -----------------------------------------------------------------------------------------------------
#ifndef DIAG_PURE

static volatile int32_t g_slot;            // 0 free, 1 being written (the game's thread), 2 ready for the worker
static DiagError g_err;
static volatile int32_t g_suppressed;      // errors not reported since the last report
static volatile uint64_t g_last_error_ms;  // plat_ms() of the last communication error posted (0: none)
static volatile int32_t g_seated;          // a seat was had since the last session-less answer
static volatile int32_t g_vote;            // a vote outcome waits for a free minute (diag_vote)
static volatile int32_t g_started;
static PlatEvent *g_wake;
static char g_path[1024];
static char g_queue[DIAG_QUEUE_MAX * (SEATAPI_DIAG_MAX + 1) + 1];   // the worker's
static SeatApiDiag g_d;                                             // the worker's

static void queue_save(void) {
    if (!g_path[0]) return;
    if (!g_queue[0]) plat_remove(g_path);
    else if (!plat_write_private(g_path, g_queue, strlen(g_queue))) mkwmp_log("diag: %s could not be written", g_path);
}

static void queue_load(void) {
    if (!plat_home_path(g_path, sizeof g_path, "mkwmp-diag.txt")) {
        g_path[0] = 0;
        return;
    }
    long n = plat_read_file(g_path, g_queue, sizeof g_queue - 1);
    g_queue[n > 0 ? n : 0] = 0;
    // only whole lines that are JSON objects: a torn or foreign file is dropped
    static char clean[sizeof g_queue];
    clean[0] = 0;
    char *line = g_queue;
    for (char *nl; (nl = strchr(line, '\n')); line = nl + 1) {
        *nl = 0;
        if (line[0] == '{' && nl > line && nl[-1] == '}') diag_queue_add(clean, sizeof clean, line);
    }
    memcpy(g_queue, clean, strlen(clean) + 1);
    int count = diag_queue_count(g_queue);
    if (count) mkwmp_log("diag: %d report(s) of an earlier run wait for a seat", count);
}

// "code" of the answer's JSON ({"code":"SESSION_NOT_FOUND"}), else "".
static void answer_code(const char *body, char *out, size_t cap) {
    out[0] = 0;
    const char *p = body ? strstr(body, "\"code\"") : NULL;
    if (!p || !(p = strchr(p + 6, '"'))) return;
    p++;
    size_t n = 0;
    while (p[n] && p[n] != '"' && n + 1 < cap) n++;
    memcpy(out, p, n);
    out[n] = 0;
}

static int send_one(const char *json) {
    char buf[1024], code[48];
    const char *body = NULL;
    int st = launcher_request_json("POST", "/local/v1/diag", json, buf, sizeof buf, &body);
    answer_code(body, code, sizeof code);
    int what = diag_outcome(st, code);
    if (what != DIAG_SENT) mkwmp_log("diag: the report was %s: %d %s", what == DIAG_KEEP ? "kept for later" : "dropped", st,
                                     code[0] ? code : "");
    if (what == DIAG_KEEP && st == 404) plat_store(&g_seated, 0);   // no seat: the next one sends it
    return what;
}

static const char *state_of(const char *key, char *out, size_t cap) {
    char k[CRUMB_KEY], v[CRUMB_VALUE];
    out[0] = 0;
    for (int i = 0; i < CRUMB_STATES; i++)
        if (crumb_state_at(i, k, v) && !strcmp(k, key)) {
            snprintf(out, cap, "%s", v);
            break;
        }
    return out;
}

static const char *report_of(const DiagError *e) {
    static CrumbEvent ev[CRUMB_EVENTS];
    int nev = crumb_events(ev, CRUMB_EVENTS);
    char game[CRUMB_VALUE], mesh[CRUMB_VALUE];
    DiagContext c = {state_of("game", game, sizeof game), MKWMP_VERSION, DIAG_PLATFORM, state_of("mesh", mesh, sizeof mesh),
                     "", -1, -1, -1, 0, 0, 0, 0};
    CrumbRoom room;
    if (crumb_room_get(&room) && room.lobby[0]) {
        c.lobby = room.lobby;
        c.host = crumb_room_host(&room);
        c.room_age_s = e->at_ms >= room.since ? (double)(e->at_ms - room.since) / 1000.0 : 0;
        // Seat-server joins never pass through the JoinRandomSessionJob steps npln.c watches for "mesh": the room the
        // seat first told says it instead (alone in it: this game made the mesh; else it joined one already there).
        // A guess: the seat tells the room late (breadcrumbs.h), so a creator joined quickly by others reads "joined".
        if (!mesh[0] && room.entered_n == 1 && room.entered_first == room.ussid) c.mesh = "created";
        else if (!mesh[0] && room.entered_n > 1) c.mesh = "joined";
    }
    uint64_t match_ms = roster_match_ms();
    c.match_seq = roster_match_seq(NULL);
    if (match_ms && e->at_ms >= match_ms) c.match_s = (double)(e->at_ms - match_ms) / 1000.0;
    c.peers_5s = crumb_peer_count(5000);
    c.peers_60s = crumb_peer_count(60000);
    c.suppressed = e->kind ? 0 : plat_xchg(&g_suppressed, 0);   // the errors' count stays for the next error report
    const char *json = diag_build(&g_d, e, &c, ev, nev, mkwmp_config()->name);
    if (!json && e->kind) mkwmp_log("diag: the %s report did not fit", e->kind);
    else if (!json) mkwmp_log("diag: the report of %#x did not fit", e->id);
    return json;
}

// The report of e now, or counted when the minute is used. 1 when one was built (the loop starts again).
static int report_now(const DiagError *e, int spaced, uint64_t now, uint64_t *last_send) {
    if (!spaced) {
        plat_inc(&g_suppressed);   // the minute is used: counted in the next report
        return 0;
    }
    const char *r = report_of(e);
    if (!r) return 0;
    int what = send_one(r);
    if (what != DIAG_KEEP || plat_load(&g_seated)) *last_send = now;
    if (what == DIAG_KEEP && diag_queue_add(g_queue, sizeof g_queue, r)) queue_save();
    if (what == DIAG_SENT && e->kind) mkwmp_log("diag: %s reported", e->kind);
    else if (what == DIAG_SENT) mkwmp_log("diag: %#x reported", e->id);
    return 1;
}

// A confirmed lost mesh, built when it was confirmed and held (diag.h): the worker's.
static struct {
    char json[SEATAPI_DIAG_MAX + 1];
    uint64_t began;   // plat_ms() of the last packet in before the silence
    uint64_t due;     // not before
    uint64_t until;   // dropped after
} g_mesh;

static void mesh_hold(uint64_t now, uint64_t in_age) {
    DiagError e = {"mesh_lost", 0, {0}, 0, now, 0};
    int64_t t[2];
    plat_realtime(t);
    e.at_unix_ms = t[0] * 1000 + t[1] / 1000000;
    const char *r = report_of(&e);
    if (!r || strlen(r) >= sizeof g_mesh.json) return;
    memcpy(g_mesh.json, r, strlen(r) + 1);
    g_mesh.began = now > in_age ? now - in_age : 0;
    // 0-30 s from the whole wall clock in ms, scrambled (Knuth's multiplicative hash): members confirm within a second
    // of each other, so the low digits alone would not spread them
    uint64_t wall = (uint64_t)e.at_unix_ms;
    g_mesh.due = now + DIAG_MESH_HOLD_MS + (wall * 2654435761u >> 16) % DIAG_MESH_JITTER_MS;
    g_mesh.until = g_mesh.due + DIAG_MESH_PENDING_MS;
}

// The held report, when its time came and the error minute is free; dropped once an error came after the silence
// began (the game's report covers it) or it waited too long. 1 when it was sent (the loop starts again).
static int mesh_flush(uint64_t now, int spaced, uint64_t *last_send) {
    if (!g_mesh.json[0]) return 0;
    uint64_t err = plat_load(&g_last_error_ms);
    if ((err && err >= g_mesh.began) || now > g_mesh.until) {
        mkwmp_log("diag: the lost-mesh report was dropped (%s)", err && err >= g_mesh.began ? "an error report covers it"
                                                                                             : "no free minute in time");
        g_mesh.json[0] = 0;
        return 0;
    }
    if (now < g_mesh.due || !spaced) return 0;
    int what = send_one(g_mesh.json);
    if (what != DIAG_KEEP || plat_load(&g_seated)) *last_send = now;
    // not answered: tried again a minute later, until `until`, never put in the queue (an error must still be able to
    // drop it, and it must not push a waiting error report out of the file)
    if (what == DIAG_KEEP) {
        g_mesh.due = now + DIAG_SPACING_MS;
        return 1;
    }
    if (what == DIAG_SENT) mkwmp_log("diag: mesh_lost reported");
    g_mesh.json[0] = 0;
    return 1;
}

static void worker(void *unused) {
    (void)unused;
    uint64_t last_send = 0;   // plat_ms() of the last report that reached a server (0: none yet)
    static char json[SEATAPI_DIAG_MAX + 1];
    DiagMesh mesh = {0, 0, 0};
    uint64_t last_mesh = 0;   // plat_ms() of the last lost-mesh report (0: none)
    for (;;) {
        plat_event_wait(g_wake, 1000);   // a second: the mesh is looked at that often (diag_mesh_step)
        uint64_t now = plat_ms();
        int spaced = !last_send || now - last_send >= DIAG_SPACING_MS;
        if (plat_load(&g_slot) == 2) {
            DiagError e = g_err;
            plat_store(&g_slot, 0);
            if (report_now(&e, spaced, now, &last_send)) continue;
        }
        if (spaced && plat_cas(&g_vote, 0, 1) == 1) {   // the host's vote outcome: it waits while the minute is used
            DiagError e = {"vote", 0, {0}, 0, now, 0};
            int64_t t[2];
            plat_realtime(t);
            e.at_unix_ms = t[0] * 1000 + t[1] / 1000000;
            if (report_now(&e, 1, now, &last_send)) continue;
        }
        char online[CRUMB_VALUE];
        CrumbRoom room;
        int room_n = crumb_room_get(&room) ? room.n : 0;
        uint64_t in_age = crumb_pia_age(0, now);
        if (diag_mesh_step(&mesh, !strcmp(state_of("online", online, sizeof online), "1"), room_n, in_age,
                           crumb_pia_age(1, now), now, plat_load(&g_last_error_ms))) {
            mkwmp_event("diag: the mesh stopped answering (nothing in for %llu s while sending) with no communication error",
                        (unsigned long long)(in_age / 1000));
            if (!g_mesh.json[0] && (!last_mesh || now - last_mesh >= DIAG_MESH_SPACING_MS)) {
                last_mesh = now;
                mesh_hold(now, in_age);   // held, then sent on a free error minute (diag.h)
            }
        }
        if (mesh_flush(now, spaced, &last_send)) continue;
        // a waiting report, once a seat is had and the minute allows
        if (g_queue[0] && spaced && plat_load(&g_seated) && diag_queue_pop(g_queue, json, sizeof json)) {
            int what = send_one(json);
            last_send = now;
            if (what == DIAG_KEEP) diag_queue_add(g_queue, sizeof g_queue, json);
            queue_save();
            if (what == DIAG_SENT) mkwmp_log("diag: a waiting report was sent (%d left)", diag_queue_count(g_queue));
        }
    }
}

void diag_start(void) {
    const char *off = getenv("MKWMP_NO_DIAG");
    if (off && *off && strcmp(off, "0")) {
        mkwmp_log("diag: off (MKWMP_NO_DIAG): communication errors are not told to the server");
        return;
    }
    if (plat_xchg(&g_started, 1)) return;
    queue_load();
    g_wake = plat_event_new(0);
    if (!g_wake || !plat_thread_start(worker, NULL)) {
        mkwmp_log("diag: no thread: communication errors are not told to the server");
        plat_store(&g_started, 0);
        return;
    }
    mkwmp_log("diag: on: each communication error goes to the server (at most one a minute)");
}

void diag_comm_error(uint32_t id, const uint64_t *frames, int nframes) {
    if (!plat_load(&g_started) || !g_wake) return;
    plat_store(&g_last_error_ms, plat_ms());   // a mesh lost right after it is this error's, not a report of its own
    if (plat_cas(&g_slot, 1, 0) != 0) {   // one not taken yet: this one is counted
        plat_inc(&g_suppressed);
        return;
    }
    g_err.kind = NULL;
    g_err.id = id;
    g_err.nframes = nframes < 0 ? 0 : nframes > DIAG_FRAMES ? DIAG_FRAMES : nframes;
    for (int i = 0; i < g_err.nframes; i++) g_err.frames[i] = frames[i];
    g_err.at_ms = plat_ms();
    int64_t t[2];
    plat_realtime(t);
    g_err.at_unix_ms = t[0] * 1000 + t[1] / 1000000;
    plat_store(&g_slot, 2);
    plat_event_set(g_wake);
}

void diag_seated(void) {
    if (!plat_load(&g_started) || !g_wake) return;
    plat_store(&g_seated, 1);
    plat_event_set(g_wake);
}

void diag_vote(void) {
    if (!plat_load(&g_started) || !g_wake) return;
    plat_store(&g_vote, 1);
    plat_event_set(g_wake);
}

#endif
