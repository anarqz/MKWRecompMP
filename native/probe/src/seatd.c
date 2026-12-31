// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The launcher's local API answered in the game (seatd.h): the seat server called directly with the mod's settings.
#include "seatd.h"

#include "config.h"
#include "log.h"
#include "natcheck.h"
#include "notify.h"
#include "online/core.h"
#include "online/net.h"
#include "online/own.h"
#include "plat.h"
#include "presence_feed.h"
#include "seatapi.h"
#include "infinity_load.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MUTES_MAX = SEATD_MUTES_MAX, IDENTITY_RENEW_MS = 300000 };

static PlatLock g_lock = PLAT_LOCK_INIT;   // one request at a time (launcher.c serialises too)
static SeatdConfig C;
static int g_started;
static int g_have_status, g_own_accounts;    // the status was read, and says that the server keeps its own accounts
static int32_t g_leaving;                    // seatd_stop: no seat is taken any more
static char g_sid[80], g_skey[160];          // the seat session
static uint64_t g_identity_at;               // when the server gets a fresh pass (renew_identity)
static SeatdMute g_mutes[MUTES_MAX];
static int g_nmutes;
enum { MUTE_KEYS = 3, PER_KEY = 22 };   // 64 of "id:name" (20 digits, 16 characters) in settings of <= 1024 bytes
_Static_assert(MUTE_KEYS * PER_KEY >= MUTES_MAX, "every mute fits the settings");

// The friends watcher's (g_flock: the long poll does not hold g_lock)
static PlatLock g_flock = PLAT_LOCK_INIT;
static char g_presence[160];                 // the friends routes' token
static SeatApiFriends g_friends;
static int g_have_friends;
static char g_devices[8192];                 // the voice engine's last device list (POST /local/v1/voice/devices)

// ---- texts of the notices (English, Brazilian Portuguese)
enum { N_ONLINE, N_PLAYING, N_WANTS, N_ACCEPTED, N_MORE, N_FRIENDS_ON, N_ONE_ON, N_COUNT };
static const char *const N_EN[N_COUNT] = {"%s is online", "%s is playing online", "%s wants to be your friend",
                                          "%s accepted your friend request", "and %d more", "%d friends online: %s",
                                          "%s is online"};
static const char *const N_PT[N_COUNT] = {"%s está online", "%s está jogando online", "%s quer ser seu amigo",
                                          "%s aceitou seu pedido de amizade", "e mais %d", "%d amigos online: %s",
                                          "%s está online"};
static const char *nt(int id) { return C.lang_pt ? N_PT[id] : N_EN[id]; }

// ---- mutes, kept in the mod's settings as "id:name,..." (lock held)
static void mutes_load(void) {
    if (!C.setting_get) return;   // no settings: the list kept in memory is all there is
    g_nmutes = 0;
    for (int k = 1; k <= MUTE_KEYS; k++) {
        char key[16], list[1100];
        snprintf(key, sizeof key, "mutes.%d", k);
        if (!C.setting_get(key, list, sizeof list)) continue;
        for (char *t = list, *next; t && *t && g_nmutes < MUTES_MAX; t = next) {
            next = strchr(t, ',');
            if (next) *next++ = 0;
            char *colon = strchr(t, ':');
            if (colon) *colon++ = 0;
            unsigned long long id = strtoull(t, NULL, 10);
            if (!id) continue;
            g_mutes[g_nmutes].account = id;
            snprintf(g_mutes[g_nmutes++].name, sizeof g_mutes[0].name, "%s", colon && seatapi_name_ok(colon) ? colon : "");
        }
    }
}

static void mutes_save(void) {
    if (!C.setting_set) return;
    for (int k = 0; k < MUTE_KEYS; k++) {
        char key[16], list[PER_KEY * 40 + 1] = "";
        size_t n = 0;
        for (int i = k * PER_KEY; i < g_nmutes && i < (k + 1) * PER_KEY; i++)
            n += (size_t)snprintf(list + n, sizeof list - n, "%s%llu%s%s", n ? "," : "", g_mutes[i].account,
                                  g_mutes[i].name[0] ? ":" : "", g_mutes[i].name);
        snprintf(key, sizeof key, "mutes.%d", k + 1);
        C.setting_set(key, n ? list : NULL);
    }
}

// A server message inside our JSON: no quotes, backslashes or control characters.
static const char *clean(const char *m) {
    static _Thread_local char out[200];
    size_t k = 0;
    for (size_t i = 0; m && m[i] && k + 1 < sizeof out; i++)
        out[k++] = (m[i] == '"' || m[i] == '\\' || (unsigned char)m[i] < 0x20) ? ' ' : m[i];
    out[k] = 0;
    return out;
}

static int reply(char *buf, size_t cap, const char **body, int status, const char *fmt, ...) __attribute__((format(printf, 5, 6)));
static int reply(char *buf, size_t cap, const char **body, int status, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    *body = buf;
    return status;
}

// ---- the friends watcher: the server's long poll, a notice per change (notify.c: mkwmp.log only, nothing in the game)
static int find(const SeatApiFriend *list, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (!strcmp(list[i].name, name)) return i;
    return -1;
}

static void notices(const SeatApiFriends *was, const SeatApiFriends *now) {
    char text[160];
    int said = 0, more = 0;
    for (int i = 0; i < now->nfriends; i++) {
        const SeatApiFriend *f = &now->friends[i];
        int at = find(was->friends, was->nfriends, f->name);
        const char *before = at >= 0 ? was->friends[at].state : "";
        int id = -1;
        if (at < 0 && find(was->outgoing, was->noutgoing, f->name) >= 0) id = N_ACCEPTED;
        else if (!strcmp(f->state, "playing") && strcmp(before, "playing")) id = N_PLAYING;
        else if (!strcmp(f->state, "online") && (!strcmp(before, "offline") || at < 0)) id = N_ONLINE;
        if (id < 0) continue;
        if (said++ < 3) {
            snprintf(text, sizeof text, nt(id), f->name);
            notify_push(id == N_ACCEPTED ? NOTIFY_SUCCESS : NOTIFY_INFO, text);
        } else {
            more++;
        }
    }
    for (int i = 0; i < now->nincoming; i++) {
        if (find(was->incoming, was->nincoming, now->incoming[i].name) >= 0) continue;
        if (said++ < 3) {
            snprintf(text, sizeof text, nt(N_WANTS), now->incoming[i].name);
            notify_push(NOTIFY_INFO, text);
        } else {
            more++;
        }
    }
    if (more) {
        snprintf(text, sizeof text, nt(N_MORE), more);
        notify_push(NOTIFY_INFO, text);
    }
}

// The first answer: who is online already, in one notice.
static void first_notice(const SeatApiFriends *now) {
    char names[120] = "";
    int on = 0;
    size_t n = 0;
    for (int i = 0; i < now->nfriends; i++) {
        if (!strcmp(now->friends[i].state, "offline")) continue;
        if (on++ < 3) n += (size_t)snprintf(names + n, sizeof names - n, "%s%s", n ? ", " : "", now->friends[i].name);
    }
    char text[200];
    if (on == 1) snprintf(text, sizeof text, nt(N_ONE_ON), names);
    else if (on > 1) snprintf(text, sizeof text, nt(N_FRIENDS_ON), on, names);
    if (on) notify_push(NOTIFY_INFO, text);
    for (int i = 0; i < now->nincoming && i < 3; i++) {
        snprintf(text, sizeof text, nt(N_WANTS), now->incoming[i].name);
        notify_push(NOTIFY_INFO, text);
    }
}

// A call with name and PIN answered 404 PROFILE_NOT_FOUND: the server purged the profile (30 days unused) and the
// player gets it back with the PIN saved in the mod's settings, as the launcher's presence_token() does. 1: restored,
// call again; 0: *r says why not (409 NAME_REGISTERED: someone else has the name now). Only a 6-digit PIN may
// re-create a profile: a device key (mkwmp_pin.h) is never sent to a restore, and the 404 stands.
static int restored(SeatApiResult *r) {
    if (r->status != 404 || strcmp(r->code, "PROFILE_NOT_FOUND")) return 0;
    if (C.infinity || !mkwmp_pin_is_six_digits(C.pin)) return 0;
    SeatApiResult q = seatapi_restore(C.server, C.name, C.pin);
    if (q.status == 201) {
        mkwmp_log("seat: profile %s was purged by the server: restored with the saved PIN", C.name);
        return 1;
    }
    mkwmp_log("seat: restoring profile %s: %d %s %s", C.name, q.status, q.code, q.message);
    if (q.status == 409 || q.status == 403 || q.status == 400) *r = q;
    return 0;
}

static void watcher(void *unused) {
    (void)unused;
    static SeatApiFriends now, was;
    char cursor[64] = "", next[64], token[160] = "";
    int have = 0, backoff = 5;
    for (;;) {
        if (!C.server[0]) {   // not known yet (server_known)
            plat_sleep_ms(1000);
            continue;
        }
        if (!token[0]) {
            SeatApiResult r = seatapi_presence(C.server, C.name, C.pin, token, sizeof token);
            if (!token[0] && restored(&r)) r = seatapi_presence(C.server, C.name, C.pin, token, sizeof token);
            if (!token[0]) {
                mkwmp_log("friends: sign-in: %d %s", r.status, r.message);
                plat_sleep_ms((uint32_t)(r.retry_after > 0 ? r.retry_after : backoff) * 1000);
                if (backoff < 120) backoff *= 2;
                continue;
            }
            plat_lock(&g_flock);
            snprintf(g_presence, sizeof g_presence, "%s", token);
            plat_unlock(&g_flock);
            cursor[0] = 0;
            backoff = 5;
        }
        SeatApiResult r = seatapi_friends_wait(C.server, token, cursor, next, sizeof next, &now);
        if (r.status == 401) {   // expired, or another sign-in replaced it: once more
            token[0] = 0;
            continue;
        }
        if (r.status != 200) {
            mkwmp_log("friends: %d %s", r.status, r.message);
            plat_sleep_ms(15000);
            continue;
        }
        if (have) notices(&was, &now);
        else first_notice(&now);
        plat_lock(&g_flock);
        g_friends = now;
        g_have_friends = 1;
        plat_unlock(&g_flock);
        was = now;
        have = 1;
        if (!next[0] || !strcmp(next, cursor)) plat_sleep_ms(10000);   // a server without the long poll
        snprintf(cursor, sizeof cursor, "%s", next);
    }
}

static int g_watching;   // the watcher's thread runs (g_lock)

void seatd_start(const SeatdConfig *cfg) {
    plat_lock(&g_lock);
    if (strcmp(C.server, cfg->server)) g_have_status = g_own_accounts = 0, natcheck_set_port(0);   // another server: asked anew
    C = *cfg;
    plat_store(&g_leaving, 0);
    g_started = 1;
    mutes_load();
    if (cfg->watch_friends && !C.infinity && !g_watching) g_watching = plat_thread_start(watcher, NULL);
    plat_unlock(&g_lock);
    mkwmp_log("seat: no launcher; the plugin signs in to %s as %s itself (%d muted player(s) kept)", C.server[0] ? C.server : "the official server", C.name,
              g_nmutes);
}

void seatd_watch_friends(void) {
    plat_lock(&g_lock);
    if (g_started && !C.infinity && !g_watching) {
        C.watch_friends = 1;
        g_watching = plat_thread_start(watcher, NULL);
    }
    plat_unlock(&g_lock);
}

// ---- the seat as the player sees it (seatd.h SeatdSeat), told to whoever shows it (lock held)
static void (*g_seat_sink)(const SeatdSeat *seat);

void seatd_on_seat(void (*sink)(const SeatdSeat *seat)) {
    plat_lock(&g_lock);
    g_seat_sink = sink;
    plat_unlock(&g_lock);
}

// The players of a view's "room" object ({"lobby":..,"ussid":3,"ussids":[3,5,12],..}): how many ids it lists.
static int room_players(const char *room) {
    const char *p = room ? strstr(room, "\"ussids\"") : NULL;
    p = p ? strchr(p, '[') : NULL;
    int n = 0;
    for (p = p ? p + 1 : NULL; p && *p && *p != ']';) {
        while (*p == ' ' || *p == ',') p++;
        if (*p < '0' || *p > '9') break;
        n++;
        while (*p >= '0' && *p <= '9') p++;
    }
    return n;
}

// A word of a view's "room" object ({"kind":"race","state":"racing",..}): "" when it has none or it is not a plain word.
static void room_word(const char *room, const char *key, char *out, size_t cap) {
    out[0] = 0;
    char pat[24];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = room ? strstr(room, pat) : NULL;
    p = p ? p + strlen(pat) : NULL;
    while (p && (*p == ' ' || *p == ':')) p++;
    if (!p || *p != '"') return;
    size_t n = 0;
    for (p++; *p && *p != '"' && n + 1 < cap; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')) { out[0] = 0; return; }
        out[n++] = *p;
    }
    out[*p == '"' ? n : 0] = 0;
}

// The room's capacity ("capacity":24); 0 when it says none.
static int room_capacity(const char *room) {
    const char *p = room ? strstr(room, "\"capacity\"") : NULL;
    p = p ? p + 10 : NULL;
    while (p && (*p == ' ' || *p == ':')) p++;
    int n = 0;
    while (p && *p >= '0' && *p <= '9' && n < 1000) n = n * 10 + (*p++ - '0');
    return n;
}

static void seat_tell(int state, const SeatApiView *v, const SeatApiResult *why) {
    {   // the Discord status (presence_feed.h): queued or seated, and the room's kind, state and size
        char kind[16] = "", rstate[16] = "";
        const int seated = state == SEATD_SEAT_SEATED && v;
        if (seated) room_word(v->room, "kind", kind, sizeof kind), room_word(v->room, "state", rstate, sizeof rstate);
        pfeed_seat(state, v ? v->position : 0, v ? v->seats_total : 0, seated ? room_players(v->room) : 0,
                   seated ? room_capacity(v->room) : 0, kind, rstate);
    }
    if (!g_seat_sink) return;
    SeatdSeat s = {.state = state};
    if (v) s.position = v->position, s.total = v->seats_total, s.room_players = state == SEATD_SEAT_SEATED ? room_players(v->room) : 0;
    if (why) {
        snprintf(s.code, sizeof s.code, "%s", why->code);
        snprintf(s.message, sizeof s.message, "%s", why->message);
    }
    g_seat_sink(&s);
}

// The settings name no server: Infinity's list has the official one, which they keep from now on. Waited for a moment; the
// game asks again. Lock held.
static int server_known(SeatApiResult *r) {
    enum { WAIT_MS = 10000 };
    char now[256] = "";
    if (C.server[0]) return 1;
    for (uint64_t from = plat_ms(); !C.server[0]; plat_sleep_ms(50)) {
        if (C.setting_get && C.setting_get("server", now, sizeof now) && seatapi_base(now, C.server, sizeof C.server)) break;   // the pages' part (net.c) was first
        C.server[0] = 0;
        if (!online_core_running() && net_first(C.server, sizeof C.server)) {
            if (C.setting_set) C.setting_set("server", C.server);
            break;
        }
        C.server[0] = 0;
        if (plat_load(&g_leaving) || net_missing() || net_no_server() || plat_ms() - from > WAIT_MS) {
            const char *why = net_no_server();
            memset(r, 0, sizeof *r);
            snprintf(r->code, sizeof r->code, "NO_SERVER");
            snprintf(r->message, sizeof r->message, "%s", why ? why : "There is no server to play on yet");
            return 0;
        }
    }
    // the PIN was the official server's, or another one's: it never goes to one that it wasn't made for (join)
    if (!C.infinity && !own_pin_is_for(C.setting_get, C.server, C.name, C.pin)) memset(C.pin, 0, sizeof C.pin);
    return 1;
}

// The lobby, its CA and the voice port, once per game (lock held).
static void fetch_status(void) {
    if (g_have_status) return;
    SeatApiStatus s;
    SeatApiResult r = seatapi_status(C.server, &s);
    if (r.status != 200) {
        mkwmp_log("seat: status of %s: %d %s", C.server, r.status, r.message);
        return;
    }
    g_have_status = 1;
    g_own_accounts = !s.identity[0];
    natcheck_set_port(s.nat_port);
    mkwmp_config_set_voice_port(s.voice_port);   // voice on/off is the settings' (voice_get), live
    char path[1024];
    if (plat_home_path(path, sizeof path, "mkwmp-lobby-ca.pem")) {
        if (s.lobby_ca) {
            FILE *f = fopen(path, "wb");
            if (f) {
                fputs(s.lobby_ca, f);
                fclose(f);
            }
        } else {
            remove(path);   // the server has none: the built-in one
        }
    }
    mkwmp_log("seat: server %s: lobby %s, voice port %d, NAT check port %u, %d/%d seats taken, %d queued%s", C.server, s.lobby, s.voice_port, natcheck_port(),
              s.seated, s.seats_total, s.queued, s.lobby_ca ? ", its lobby CA saved" : "");
    free(s.lobby_ca);
}

// The answer seat.c understands for a view (seat_parse).
static int view_reply(const SeatApiView *v, char *buf, size_t cap, const char **body) {
    int seated = !strcmp(v->state, "seated") && v->ticket[0];
    if (C.infinity && seated != net_is_playing()) net_playing_on(seated ? C.server : NULL);   // friends see it
    seat_tell(seated ? SEATD_SEAT_SEATED : SEATD_SEAT_QUEUED, v, NULL);
    if (seated)
        return reply(buf, cap, body, 200, "{\"state\":\"seated\",\"ticket\":\"%s\",\"lobby\":\"%s\",\"name\":\"%s\",\"room\":%s}",
                     v->ticket, v->ticket_lobby, C.name, v->room[0] ? v->room : "null");
    return reply(buf, cap, body, 200, "{\"state\":\"queued\",\"position\":%d,\"seatsTotal\":%d}", v->position,
                 v->seats_total);
}

static int refused(const SeatApiResult *r, char *buf, size_t cap, const char **body) {
    const char *why = !strcmp(r->code, "PIN_WRONG")           ? "Wrong PIN: sign in again in Mods > MKWRecompMP > Options > Account"
                      : !strcmp(r->code, "PROFILE_NOT_FOUND") ? "This name is not registered on this server: Mods > MKWRecompMP > Options > Account"
                      : !strcmp(r->code, "NAME_TAKEN")        ? "This name is already online, maybe on another PC"
                      : !strcmp(r->code, "NAME_REGISTERED")   ? "Your name expired and someone else took it: choose another in Mods > MKWRecompMP > Options > Account"
                      : !strcmp(r->code, "SIGNED_OUT")        ? "Sign in first: Mods > MKWRecompMP > Options > Account"
                      : !strcmp(r->code, "ACCOUNT_CHANGED")   ? "The account changed: start the game again to play online with it"
                      : !strcmp(r->code, "UPDATE_REQUIRED")   ? "This version of MKWRecompMP is too old: update it to play online"
                      : !strcmp(r->code, "PRIVACY_REQUIRED")  ? "Accept the privacy policy first: Mods > MKWRecompMP > Options > Account"
                                                              : r->message;
    mkwmp_log("seat: refused: %s (%s)", r->code, r->message);
    if (C.infinity && net_is_playing()) net_playing_on(NULL);
    seat_tell(SEATD_SEAT_REFUSED, NULL, r);
    return reply(buf, cap, body, 409, "{\"state\":\"refused\",\"message\":\"%s\"}", clean(why));
}

// Gamertags are the same whatever their case, as Infinity and the servers have it (a gamertag is ASCII).
static int same_name(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        const char x = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a, y = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

// Who the player is, from Infinity, for this server: a pass, or why there is none as a server's refusal would say it.
// status 200: token has it.
static SeatApiResult infinity_pass(const char *server, const char *name, char *token, size_t cap, int ms) {
    SeatApiResult r;
    char now[32];
    memset(&r, 0, sizeof r);
    if (net_player(now, sizeof now) && !same_name(now, name)) {   // the game went online as somebody else
        r.status = 409;
        snprintf(r.code, sizeof r.code, "ACCOUNT_CHANGED");
        return r;
    }
    switch (net_pass(server, token, cap, ms, &g_leaving, r.message, sizeof r.message)) {
    case INFINITY_OK: r.status = 200; break;
    case INFINITY_E_UPDATE: r.status = 409, snprintf(r.code, sizeof r.code, "UPDATE_REQUIRED"); break;
    case INFINITY_E_SIGNED_OUT: r.status = 401, snprintf(r.code, sizeof r.code, "SIGNED_OUT"); break;
    case INFINITY_E_REFUSED: r.status = 403, snprintf(r.code, sizeof r.code, "INFINITY_REFUSED"); break;
    default: snprintf(r.code, sizeof r.code, "OFFLINE"); break;   // status 0: no answer
    }
    return r;
}

// Seated with an Infinity account: every 5 minutes a fresh pass, with which the server reads the player's friends again
// (the rooms friends may enter). On a thread of its own: a heartbeat has the game's answer to bring. Lock held.
typedef struct { char server[256], name[17], sid[80], skey[160]; } Renewal;
static void renewal(void *arg) {
    Renewal *n = arg;
    char token[INFINITY_MAX_PASS];
    SeatApiResult r = infinity_pass(n->server, n->name, token, sizeof token, 30000);
    if (r.status == 200) r = seatapi_session_identity(n->server, n->sid, n->skey, token);
    if (r.status < 200 || r.status > 299) mkwmp_event("seat: the pass was not renewed: %d %s", r.status, r.code);
    memset(token, 0, sizeof token);
    memset(n, 0, sizeof *n);
    free(n);
}
static void renew_identity(void) {
    if (!C.infinity || plat_ms() < g_identity_at) return;
    g_identity_at = plat_ms() + IDENTITY_RENEW_MS;
    Renewal *n = calloc(1, sizeof *n);
    if (!n) return;
    memcpy(n->server, C.server, sizeof n->server), memcpy(n->name, C.name, sizeof n->name);
    memcpy(n->sid, g_sid, sizeof n->sid), memcpy(n->skey, g_skey, sizeof n->skey);
    if (!plat_thread_start(renewal, n)) free(n);
}

static SeatApiResult join(SeatApiView *v) {
    if (!C.infinity && C.pin[0]) return seatapi_join(C.server, C.name, C.pin, v);
    SeatApiResult r;
    memset(v, 0, sizeof *v);
    if (!C.infinity || (g_have_status && g_own_accounts)) {   // no account there; and Infinity's is not one of this server's
        memset(&r, 0, sizeof r);
        r.status = 404;
        snprintf(r.code, sizeof r.code, "PROFILE_NOT_FOUND");
        return r;
    }
    char token[INFINITY_MAX_PASS];
    r = infinity_pass(C.server, C.name, token, sizeof token, 10000);
    if (r.status == 200 && !plat_load(&g_leaving)) r = seatapi_join_token(C.server, token, v);
    else if (r.status == 200) r.status = 0;
    memset(token, 0, sizeof token);
    return r;
}

static int seat(char *buf, size_t cap, const char **body) {
    SeatApiView v;
    SeatApiResult r;
    if (!server_known(&r)) {
        mkwmp_event("seat: no server: %s", r.message);
        seat_tell(SEATD_SEAT_UNAVAILABLE, NULL, &r);
        return reply(buf, cap, body, 503, "{\"state\":\"unavailable\",\"message\":\"%s\"}", clean(r.message));
    }
    fetch_status();
    if (g_sid[0]) {
        r = seatapi_poll(C.server, g_sid, g_skey, &v);   // the heartbeat
        if (r.status == 200) {
            renew_identity();
            return view_reply(&v, buf, cap, body);
        }
        if (r.status != 404) {
            mkwmp_event("seat: heartbeat: %d %s", r.status, r.message);
            seat_tell(SEATD_SEAT_UNAVAILABLE, NULL, &r);
            return reply(buf, cap, body, 503, "{\"state\":\"unavailable\",\"message\":\"%s\"}", clean(r.message));
        }
        mkwmp_event("seat: session gone (server restarted or timed out): joining again");
        g_sid[0] = g_skey[0] = 0;
    }
    if (plat_load(&g_leaving)) return reply(buf, cap, body, 503, "{\"state\":\"unavailable\"}");
    r = join(&v);
    if (restored(&r)) r = join(&v);
    if (r.status == 201 || r.status == 200) {
        snprintf(g_sid, sizeof g_sid, "%s", v.session_id);
        snprintf(g_skey, sizeof g_skey, "%s", v.session_key);
        g_identity_at = plat_ms() + IDENTITY_RENEW_MS;   // the join brought a fresh one
        mkwmp_event("seat: joined as %s: %s%s", C.name, v.state, v.ticket[0] ? " with a ticket" : "");
        return view_reply(&v, buf, cap, body);
    }
    // a token the server did not take (Infinity's keys not read yet, a clock apart) is no wrong PIN
    int token_refused = !strcmp(r.code, "TOKEN_INVALID");
    if ((r.status == 401 && !token_refused) || r.status == 403 || r.status == 404 || r.status == 400 ||
        (r.status == 409 && (!strcmp(r.code, "NAME_TAKEN") || !strcmp(r.code, "NAME_REGISTERED") || !strcmp(r.code, "UPDATE_REQUIRED") ||
                              !strcmp(r.code, "ACCOUNT_CHANGED"))) ||
        r.status == 426)
        return refused(&r, buf, cap, body);
    mkwmp_event("seat: join: %d %s %s (retry after %d s)", r.status, r.code, r.message, r.retry_after);
    seat_tell(SEATD_SEAT_UNAVAILABLE, NULL, &r);
    return reply(buf, cap, body, 503, "{\"state\":\"unavailable\",\"message\":\"%s\"}", clean(r.message));
}

// The game's friend list: the watcher's last answer, else one fetch of our own.
static int friends(char *buf, size_t cap, const char **body) {
    static SeatApiFriends f;
    if (C.infinity) {   // without the mod's pages; with them it is online/friendsvc.c that answers
        static InfinityFriend all[SEATAPI_FRIENDS_MAX];
        static int count = -1;
        static uint32_t of;   // net_friends_rev of these
        const uint32_t rev = net_friends_rev();
        if (count < 0 || rev != of) {
            Infinity *inf = infinity_load(net_library(), plat_dl_sym) ? net_hold() : NULL;
            memset(all, 0, sizeof all);
            all[0].size = sizeof all[0];
            count = inf ? infinity_friends(inf, all, SEATAPI_FRIENDS_MAX) : -1, of = rev;
            if (inf) net_release();
        }
        if (count < 0) return reply(buf, cap, body, 503, "{\"state\":\"unavailable\"}");
        size_t len = (size_t)snprintf(buf, cap, "{\"friends\":[");
        for (int i = 0, first = 1; i < count && i < SEATAPI_FRIENDS_MAX && len + 64 < cap; i++) {
            if (all[i].state > INFINITY_FRIEND_PLAYING || !seatapi_name_ok(all[i].name)) continue;
            len += (size_t)snprintf(buf + len, cap - len, "%s{\"name\":\"%s\",\"online\":%s}", first ? "" : ",", all[i].name,
                                    all[i].state != INFINITY_FRIEND_OFFLINE ? "true" : "false");
            first = 0;
        }
        snprintf(buf + len, cap - len, "]}");
        *body = buf;
        return 200;
    }
    if (!C.server[0]) return reply(buf, cap, body, 503, "{\"state\":\"unavailable\"}");
    plat_lock(&g_flock);
    int have = g_have_friends;
    if (have) f = g_friends;
    plat_unlock(&g_flock);
    if (!have) {
        char token[160] = "";
        SeatApiResult r = seatapi_presence(C.server, C.name, C.pin, token, sizeof token);
        if (!token[0] && restored(&r)) r = seatapi_presence(C.server, C.name, C.pin, token, sizeof token);
        if (token[0]) r = seatapi_friends(C.server, token, &f);
        if (r.status != 200) return reply(buf, cap, body, 503, "{\"state\":\"unavailable\",\"message\":\"%s\"}", clean(r.message));
        if (!C.watch_friends) seatapi_presence_end(C.server, token);
        else {
            plat_lock(&g_flock);
            if (!g_presence[0]) snprintf(g_presence, sizeof g_presence, "%s", token);
            plat_unlock(&g_flock);
        }
    }
    size_t n = (size_t)snprintf(buf, cap, "{\"friends\":[");
    for (int i = 0; i < f.nfriends && n + 64 < cap; i++)
        n += (size_t)snprintf(buf + n, cap - n, "%s{\"name\":\"%s\",\"online\":%s}", i ? "," : "", f.friends[i].name,
                              strcmp(f.friends[i].state, "offline") ? "true" : "false");
    snprintf(buf + n, cap - n, "]}");
    *body = buf;
    return 200;
}

// The voice settings: the mod's (written by the MKWMP launcher while the game is closed), read at each poll so a change applies
// at once. Device ids go into JSON: quotes and backslashes are not kept.
static void setting(const char *key, const char *fallback, char *out, size_t cap) {
    if (!C.setting_get || !C.setting_get(key, out, cap)) snprintf(out, cap, "%s", fallback);
    for (char *q = out; *q; q++)
        if (*q == '"' || *q == '\\' || (unsigned char)*q < 0x20) *q = ' ';
}

static int gain(const char *key) {
    char v[16];
    setting(key, "100", v, sizeof v);
    int g = atoi(v);
    return g < 1 ? 1 : g > 100 ? 100 : g;
}

static int voice_get(char *buf, size_t cap, const char **body) {
    char on[8], input[512], output[512];
    mutes_load();   // the settings are the list's truth: Options > Voice & Camera (ui/page_voice.c) edits them live
    setting("voice", C.voice ? "1" : "0", on, sizeof on);
    setting("voice_input", "", input, sizeof input);
    setting("voice_output", "", output, sizeof output);
    size_t n = (size_t)snprintf(buf, cap, "{\"enabled\":%s,\"input\":\"%s\",\"output\":\"%s\",\"inputGain\":%d,"
                                          "\"outputGain\":%d,\"mutes\":[", strcmp(on, "0") ? "true" : "false", input,
                                output, gain("voice_in_gain"), gain("voice_out_gain"));
    for (int i = 0; i < g_nmutes && n + 80 < cap; i++)
        n += (size_t)snprintf(buf + n, cap - n, "%s{\"account\":\"%llu\",\"name\":\"%s\"}", i ? "," : "",
                              g_mutes[i].account, g_mutes[i].name);
    snprintf(buf + n, cap - n, "]}");
    *body = buf;
    return 200;
}

// {"account":"123","name":"x","muted":true} (LAUNCHER_API.md's POST /local/v1/voice/mute; the mod itself no longer
// posts it since it stopped drawing a mute menu in the game): kept across games
static int voice_mute(const char *json, char *buf, size_t cap, const char **body) {
    char num[32] = "", name[40] = "";
    seatapi_json_str(json, "account", num, sizeof num);
    seatapi_json_str(json, "name", name, sizeof name);
    unsigned long long account = strtoull(num, NULL, 10);
    int muted = json && strstr(json, "\"muted\":true");
    if (!account) return reply(buf, cap, body, 400, "{}");
    int at = -1;
    for (int i = 0; i < g_nmutes; i++)
        if (g_mutes[i].account == account) at = i;
    if (muted && at < 0 && g_nmutes < MUTES_MAX) {
        g_mutes[g_nmutes].account = account;
        snprintf(g_mutes[g_nmutes].name, sizeof g_mutes[0].name, "%s", seatapi_name_ok(name) ? name : "");
        g_nmutes++;
    } else if (!muted && at >= 0) {
        g_mutes[at] = g_mutes[--g_nmutes];
    } else {
        return reply(buf, cap, body, 204, "");   // no change
    }
    mutes_save();
    return reply(buf, cap, body, 204, "");
}

static int voice_devices(const char *json, char *buf, size_t cap, const char **body) {
    plat_lock(&g_flock);
    snprintf(g_devices, sizeof g_devices, "%s", json ? json : "");
    plat_unlock(&g_flock);
    return reply(buf, cap, body, 204, "");
}

// A communication error's report (diag.h), relayed to the seat with this seat's session: the seat's status, and its
// code ({"code":"SESSION_NOT_FOUND"} when there is no seat now: the mod keeps the report for the next one).
static int diag(const char *json, char *buf, size_t cap, const char **body) {
    if (!json || !*json) return reply(buf, cap, body, 400, "{\"code\":\"DATA_INVALID\"}");
    if (!g_sid[0]) return reply(buf, cap, body, 404, "{\"code\":\"SESSION_NOT_FOUND\"}");
    SeatApiResult r = seatapi_diag_send(C.server, g_sid, g_skey, json);
    return reply(buf, cap, body, r.status, "{\"code\":\"%s\"}", clean(r.code));
}

int seatd_request(const char *method, const char *path, const char *json, char *buf, size_t cap, const char **body) {
    if (!cap) return 0;
    buf[0] = 0;
    *body = buf;
    plat_lock(&g_lock);
    int st;
    if (!g_started) st = 0;
    else if (!strcmp(path, "/local/v1/seat") && !strcmp(method, "POST")) st = seat(buf, cap, body);
    else if (!strcmp(path, "/local/v1/friends")) st = friends(buf, cap, body);
    else if (!strcmp(path, "/local/v1/voice") && !strcmp(method, "GET")) st = voice_get(buf, cap, body);
    else if (!strcmp(path, "/local/v1/voice/mute")) st = voice_mute(json, buf, cap, body);
    else if (!strcmp(path, "/local/v1/voice/devices")) st = voice_devices(json, buf, cap, body);
    else if (!strcmp(path, "/local/v1/diag") && !strcmp(method, "POST")) st = diag(json, buf, cap, body);
    else st = reply(buf, cap, body, 404, "{}");   // /local/v1/room is gone: the runtime's number pad asks
    plat_unlock(&g_lock);
    return st;
}

int seatd_devices_json(char *out, size_t cap) {
    plat_lock(&g_flock);
    snprintf(out, cap, "%s", g_devices);
    plat_unlock(&g_flock);
    return out[0] != 0;
}

int seatd_mutes(SeatdMute *out, int max) {
    plat_lock(&g_lock);
    int n = g_nmutes < max ? g_nmutes : max;
    memcpy(out, g_mutes, (size_t)n * sizeof *out);
    plat_unlock(&g_lock);
    return n;
}

void seatd_unmute(unsigned long long account) {
    plat_lock(&g_lock);
    for (int i = 0; i < g_nmutes; i++)
        if (g_mutes[i].account == account) {
            g_mutes[i] = g_mutes[--g_nmutes];
            mutes_save();
            break;
        }
    plat_unlock(&g_lock);
}

void seatd_stop(void) {
    plat_store(&g_leaving, 1);   // a join that waits for its pass ends now
    plat_lock(&g_lock);
    plat_lock(&g_flock);
    if (g_sid[0] || g_presence[0]) {
        seatapi_set_timeout_ms(1500);   // the process ends right after: a slow server must not hold it
        if (g_sid[0]) {
            SeatApiResult r = seatapi_leave(C.server, g_sid, g_skey);
            mkwmp_event("seat: given back (%d)", r.status);
        }
        if (g_presence[0]) seatapi_presence_end(C.server, g_presence);
        seatapi_set_timeout_ms(0);
    }
    g_sid[0] = g_presence[0] = 0;
    if (net_is_playing()) net_playing_on(NULL);
    seat_tell(SEATD_SEAT_NONE, NULL, NULL);
    plat_unlock(&g_flock);
    plat_unlock(&g_lock);
}
