// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Communication errors, told to the server: each one the game posts while online goes to the seat server as a report
// (POST /local/v1/diag, which seatd.c or the launcher relays to the seat's POST /seat/v1/sessions/{id}/diag; npln
// seatapi.h). The server writes it to its log beside the lobby's lines, so a lobby that drops all at once shows what
// every game saw. Nothing is kept on the server but that log line.
//
//   - What a report holds: the error id and the guest return addresses that led to it (main offsets), the game build,
//     the mod version, the platform, the mesh role, the room as the seat last told it (lobby, host), the seconds since
//     this game's last referee request (its match start), how many Pia peers it heard lately, and the last breadcrumbs
//     (breadcrumbs.h: seat, lobby, matchmaking, mesh). No uid, account id or name: the player's own name is cut out of
//     the breadcrumbs, and addresses go too (seatapi_redact here, and again on the server).
//   - The game's thread only copies the error and signals; a worker thread of its own builds and sends.
//   - At most one report a minute (the server's own limit, per gamertag): errors in between are counted and the count
//     goes in the next report. Without a seat, or on a failed send, the report waits in mkwmp-diag.txt (kept across
//     launches, at most DIAG_QUEUE_MAX reports) and is sent after the next seat.
//   - A mesh that stops answering a game still sending to it, with no communication error, is reported too (kind
//     "mesh_lost", diag_mesh_step).
//   - The host's course vote (2.2.2, kind "vote"): each vote this game hosts leaves a "course vote: outcome: ..."
//     breadcrumb (coursevote.c), and the newest one goes on the next free minute. Its breadcrumbs say whether the host's
//     vote rode the game's one message, and if not which step fell through; the live lobbies of 2027-01-01 showed
//     guests a mix of two messages under 2.2.1 hosts that log the single send as installed.
//   - MKWMP_NO_DIAG=1 turns it off.
#ifndef MKWMP_DIAG_H
#define MKWMP_DIAG_H

#include "breadcrumbs.h"
#include "seatapi.h"

#include <stddef.h>
#include <stdint.h>

enum { DIAG_FRAMES = 6, DIAG_QUEUE_MAX = 5, DIAG_LOG_LINES = 40, DIAG_SPACING_MS = 61000 };

// One error as the hook saw it, or a mesh that went silent (kind "mesh_lost": no id, no frames).
typedef struct {
    const char *kind;               // NULL: "comm_error"
    uint32_t id;
    uint64_t frames[DIAG_FRAMES];   // main offsets: the caller of the post, then the return addresses above it
    int nframes;
    uint64_t at_ms;                 // plat_ms() when it was posted
    int64_t at_unix_ms;             // wall clock then (ms since 1970)
} DiagError;

// What the game and the mod knew at that moment (diag.c fills it from breadcrumbs.h and rosterhook.h).
typedef struct {
    const char *game, *mod, *platform, *mesh;   // "1.9.0", "2.1.4", "pc" / "ps5" / "linux", "created" / "joined" / ""
    const char *lobby;                          // the room's lobby as the seat last told it; "" = none known
    int host;                                   // 1 this player hosts the room, 0 not, -1 unknown
    double room_age_s;                          // seconds since the seat first told this room (-1: none)
    double match_s;                             // seconds since this game's last referee request (-1: none yet)
    uint32_t match_seq;                         // referee requests this game made since it started
    int peers_5s, peers_60s;                    // Pia endpoints heard in the last 5 s / 60 s
    int suppressed;                             // errors not reported since the last report
} DiagContext;

// ---- pure (tests/test_diag.c)
// The report of e: its fields, then the breadcrumbs ev (oldest first) as "-12.3s text", each with own_name (the player's
// gamertag; NULL or "" = none) cut out. The body, or NULL when it did not fit (seatapi_diag_end).
const char *diag_build(SeatApiDiag *d, const DiagError *e, const DiagContext *c, const CrumbEvent *ev, int nev,
                       const char *own_name);
// s with every occurrence of name (any case) as <me>, into out.
void diag_cut_name(const char *s, const char *name, char *out, size_t cap);

// A mesh lost under a game that has not noticed: whole lobbies have dropped with no communication error posted on any
// member (2026-12-29, 14 members at once), so the error hook alone never sees them. Once a second the worker asks
// diag_mesh_step with how long ago this game last received and last sent a mesh packet (breadcrumbs.h crumb_pia_age):
//   - armed while online, in a room the seat tells with 2 or more, and packets come in;
//   - nothing in for 5 s while this game keeps sending starts a silence, if the room had 2 or more while packets still
//     came in (the seat may already have dropped it); it is
//     confirmed once it has lasted DIAG_MESH_CONFIRM_MS more (about 20 s with nothing in), still online. The room
//     may shrink or go meanwhile: a server that closed the streams drops it from the seat's reply.
//   - never when this game stopped sending too for 5 s (it left on its own: a new search, the menu), when a
//     communication error was posted from DIAG_MESH_QUIET_MS before the silence on (that report covers it), or after
//     leaving online.
// A confirmed silence is built into a report at once and held DIAG_MESH_HOLD_MS plus up to DIAG_MESH_JITTER_MS (so a
// lobby's members do not all send in one second against the server's 30 a minute): an error posted meanwhile drops it,
// since the game's own report says more and the server takes one a minute per player. Then it goes on the first free
// error minute (within DIAG_MESH_PENDING_MS, else dropped), at most one every DIAG_MESH_SPACING_MS, never counted as a
// suppressed error.
enum { DIAG_MESH_SILENT_MS = 5000, DIAG_MESH_CONFIRM_MS = 15000, DIAG_MESH_QUIET_MS = 60000, DIAG_MESH_HOLD_MS = 60000,
       DIAG_MESH_JITTER_MS = 30000, DIAG_MESH_PENDING_MS = 300000, DIAG_MESH_SPACING_MS = 600000 };
typedef struct {
    int armed;
    uint64_t silent_since;   // plat_ms() the silence started (0: none)
    int room_answering;      // the room's size at the last step with a packet in within a second
} DiagMesh;
int diag_mesh_step(DiagMesh *m, int online, int room_n, uint64_t in_age_ms, uint64_t out_age_ms, uint64_t now_ms,
                   uint64_t last_error_ms);

// What to do with a report after the seat answered status (and its code: "SESSION_NOT_FOUND", "HTTP_404"...).
enum { DIAG_SENT, DIAG_KEEP, DIAG_DROP };
int diag_outcome(int status, const char *code);

// The waiting reports, one JSON object a line, oldest first. add keeps the newest DIAG_QUEUE_MAX; pop takes the oldest
// into out (0 when there is none, or it does not fit). Both rewrite q in place; 1 on success.
int diag_queue_add(char *q, size_t cap, const char *json);
int diag_queue_pop(char *q, char *out, size_t cap);
int diag_queue_count(const char *q);

// ---- the hooks (diag.c)
// Start the worker; once, after the log and the settings. Sends what an earlier run left waiting once a seat is had.
void diag_start(void);
// npln.c's error-service hook, on the game's thread: never waits, never allocates.
void diag_comm_error(uint32_t id, const uint64_t *frames, int nframes);
// seat.c: the player is seated (again): waiting reports may go.
void diag_seated(void);
// coursevote.c's logging thread, right after it left a vote outcome in the breadcrumbs: a "vote" report goes on the next
// free minute, with the newest outcome (one waits; a later vote replaces it). Never counted as a suppressed error.
void diag_vote(void);

#endif
