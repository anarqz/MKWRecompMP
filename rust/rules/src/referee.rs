// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
//! The match referee (live-verified 2026-11-13).
//!
//! - Every member writes `@@RefereeRequest/<ussid>/Request/<key>` (create) once per match, with
//!   the same `<key>`. The first one opens `@@RefereeResult/<uuid>` {request_id = key,
//!   status 0, result []}; the start waiter (0x02127388) needs exactly that within 36 s.
//! - Members report `@@RefereeReport/<uuid>/User/<ussid>` {result: [player index, ...]} (the
//!   cumulative finish/elimination order they saw), only while the result is at status 0. Each member writes only its
//!   own report and request (`WorldRules::may_write`): nobody reports for another seat.
//! - Every pair of players is decided by the reporters' majority ([`pair_score`]): who of the two most reporters saw
//!   ahead. A pair the reporters split on (two players out at almost the same moment, live in knockout tours) is a
//!   tie. The VR comes from those pairs: one device that lies is outvoted; two devices that disagree make a tie of it,
//!   never a win.
//! - The published `result` is append-only. The game ranks a player at its place the first time a result lists it and
//!   never looks at it again (1.9.0 `0x243df40`, 1.8.0 `0x240dd14`), so a place once published never moves. The next
//!   player of the [`consensus`] is published only once more than half of the active players' reports agree on it
//!   ([`Match::publish`]); at the verdict the rest of the consensus follows, then whoever no list named.
//! - Indices are bit positions in the game's race-player mask, which has holes where seats left or joined: any value
//!   of the request's `ussid_map` counts, even one at `total_player_count` or above, and so does any index below
//!   `total_player_count` a report names without a map entry (listed, no seat: a game takes the final only once it
//!   lists every racer of its mask). Later requests of the match add the entries the first one's map lacked.
//! - The result stays open, merging the reported order, until the order is complete AND every
//!   player has reported. With a `ussid_map`, "every player" is its players, whatever `total_player_count` says (it can
//!   still count a seat that left in the intermission). Then status 1 + `ratings` {"<ussid>": number}. Finalizing on
//!   the first complete report breaks a slower device still a second from its own end (0x9b928162).
//! - A complete order whose remaining reporters are gone is finalized after [`GRACE_SECS`].
//! - A room's race whose `total_player_count` passes its map (its CPUs) is not final on a complete order while those
//!   racers are unplaced, only once they are or after [`GRACE_SECS`] (#45: placed by index, a CPU still driving at the
//!   last human's finish took its grid slot). A public lobby has no CPUs and never waits.
//! - No result waits on lists that never come (live 2026-12-13, race 225285611: every device listed only the first
//!   four of 14): once the order stops moving for [`idle_secs`], the result is final with the order so far and every
//!   unlisted player placed last. The clock starts at the first listed player, never at an empty report.
//! - Only the match's own players count: the request's `users` / `ussid_map` (else the lobby's members then). A seat
//!   that joined during the match (late joins) is not one of them: its report is ignored (no vote, not a reporter) and
//!   its leaving retires nobody.
//! - A player who leaves the lobby mid-match is retired: no report is expected from them and
//!   their player index is placed after every finisher.
//! - A race's result (scope `normal`: public races and rooms') is closed only by what a majority saw (2026-12-30, the
//!   runtime's finish key: one device that lists every racer at once used to close the result alone, its order final
//!   for every game). A racer is *placed* only once more than half of the active players' reports list it
//!   ([`Match::placed`]); the grace, the verdict on a complete order and the idle deadline go by the placed racers, the
//!   race's deadline counts from the first placed one, and a deadline's final lists the placed racers, then everyone
//!   else by index. [`ABSOLUTE_SECS_RACE`] after the match opened it is final if nobody was placed by then. A pair of
//!   racers neither placed counts for nothing in the VR, and a race that placed nobody moves none. A quick verdict waits
//!   for the grace while an active device is still short of a placed racer, and nothing is placed in the race's first
//!   [`EARLY_SECS`] (a first request naming only its writer would make it the whole majority). Battle and knockout (not
//!   rated) keep the order of every report, as before. When the rules before this one would already have closed a race,
//!   the log says so once, and by how much the verdict came later.
//! - [`Mode`]: the server takes `MKWMP_REFEREE`. `shadow` (unset) closes races as before and logs, at each race's
//!   verdict, what majority placing had and whether it would have been final too; `majority` closes them as above;
//!   `old` as before, without the shadow line.
//! - The final `ratings` are every player's raw rating ([`crate::vr`]). A match of a public lobby whose request says
//!   `rating_enabled`, in a rated scope, changes them by its final order (retired players tied last) and keeps them;
//!   any other match (a room's, say) gives everyone the rating they had.

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::sync::Arc;

use uuid::Uuid;

use lobby::value::{Document, Fields, Value};

use crate::vr::{self, Store};

pub const REQUEST: &str = "docs/@@RefereeRequest/";
pub const RESULT: &str = "docs/@@RefereeResult/";
pub const REPORT: &str = "docs/@@RefereeReport/";
/// Seconds a complete result waits for the remaining players' reports.
pub const GRACE_SECS: f64 = 10.0;
/// Seconds a race's order may stand still before its result is final anyway. Finishers of a race come seconds apart;
/// one a minute behind the last listed is placed last, which is where they finished.
pub const IDLE_SECS_RACE: f64 = 60.0;
/// The same for battle and knockout (and a request naming no mode): their eliminations come a section or a round
/// apart, so a minute of quiet is no end there.
pub const IDLE_SECS_OTHER: f64 = 150.0;
/// Seconds after a race's order first moved (its first listed racer) by which its result is final at the latest,
/// however it moves after that: a game ends its race with an error 70 s after its first finish (`0xf6378925`) unless
/// it has taken the final by then.
pub const FINAL_SECS_RACE: f64 = 60.0;
/// Seconds after a race's match opened by which its result is final whatever a majority listed: no race waits forever
/// on devices that went quiet. Live open-to-final is 122-241 s (159 races of 2026-12-30, every one a full list); the
/// longest course's best time-trial is 254 s, and with the intro, the 30 s the game gives the rest after a finish and
/// [`FINAL_SECS_RACE`] a slow race still ends near 360 s.
pub const ABSOLUTE_SECS_RACE: f64 = 480.0;
/// Seconds lists that together name every racer may stand with nobody placed before the log says so (once a match):
/// past the game's own wait (70 s after its finish, 100 s with the mod), so the line counts the races whose players a
/// quiet device left waiting for a result.
const QUIET_SECS: f64 = 90.0;
/// Seconds after a race's match opened in which nothing is placed and nothing final, in [`Mode::Majority`]: every
/// racer's request comes within a second or so of the first, and no race ends this soon. Until then a first writer that
/// named only itself would be the whole majority.
pub const EARLY_SECS: f64 = 30.0;

/// How a race's result is closed ([`Match::placed`]). `<PREFIX>_REFEREE`: `old`, `shadow` (the default) or `majority`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Mode {
    /// Every listed racer counts, as before 2026-12-30; nothing more is logged.
    Old,
    /// As `Old`, and the log says what majority placing would have done (placed racers, would it be final too).
    Shadow,
    /// Majority placing decides.
    Majority,
}

impl Mode {
    /// The setting's value, in any case; unset or unknown is [`Mode::Shadow`].
    pub fn parse(v: Option<&str>) -> Self {
        Self::known(v).unwrap_or(Mode::Shadow)
    }

    /// The setting's value, in any case: `None` when unknown (unset is [`Mode::Shadow`]).
    fn known(v: Option<&str>) -> Option<Self> {
        match v.map(|v| v.trim().to_ascii_lowercase()).as_deref() {
            None | Some("") | Some("shadow") => Some(Mode::Shadow),
            Some("old") => Some(Mode::Old),
            Some("majority") => Some(Mode::Majority),
            _ => None,
        }
    }

    /// `MKWMP_REFEREE`, read once a process and logged once: the mode, and the value when it is unknown (a typo runs
    /// shadow, and the log says so).
    pub fn from_env() -> Self {
        static MODE: std::sync::OnceLock<Mode> = std::sync::OnceLock::new();
        *MODE.get_or_init(|| {
            let raw = std::env::var("MKWMP_REFEREE").ok();
            let mode = Self::parse(raw.as_deref());
            match (raw.as_deref(), Self::known(raw.as_deref())) {
                (None, _) => eprintln!("referee: mode {mode:?} (MKWMP_REFEREE unset)"),
                (Some(v), Some(_)) => eprintln!("referee: mode {mode:?} (MKWMP_REFEREE {v:?})"),
                (Some(v), None) => {
                    let v: String = v.chars().take(32).collect();
                    eprintln!("referee: mode {mode:?} (MKWMP_REFEREE {v:?} is unknown: old, shadow or majority)");
                }
            }
            mode
        })
    }
}
/// Seconds after a match opened in which a member's own request still adds it to the match's roster (a member seated
/// at the race's start writes its request within a second or so of the others).
pub const ROSTER_GRACE_SECS: f64 = 5.0;
/// Slots of the game's result list (and of its race-player mask).
const MAX_PLAYERS: i64 = 24;
/// The most players (and race-player indices) one match takes.
const MAX_RACE_PLAYERS: usize = MAX_PLAYERS as usize;
/// The most matches a lobby keeps open at once: a bound on memory, above what every seat at its own cap fills. A tour
/// opens all its sections at once; one left before its end (players back to the menu) leaves the sections nobody
/// played open, and a lobby cap of 8 then refused most of the next tour's (live 2026-12-30, rooms 0b1f5d24 and
/// 4728d678: 0x606314c9, the start waiter's 36 s, on every device at once). A newer tour closes them
/// ([`Referee::supersede`]); the caps ([`Referee::make_room`]) are the backstop, and the one a member meets is
/// [`MAX_OPEN_PER_WRITER`].
const MAX_OPEN_MATCHES: usize = MAX_RACE_PLAYERS * MAX_OPEN_PER_WRITER + 16;
// every seat at its own cap fits, and every open match's tour is remembered
const _: () = assert!(MAX_OPEN_MATCHES > MAX_RACE_PLAYERS * MAX_OPEN_PER_WRITER && MAX_TOURS >= MAX_OPEN_MATCHES);
/// The most open matches one member may have opened: two tours of six and room to spare. Past it the member's own
/// oldest that nobody else wrote makes room ([`Referee::make_room`]), else only that member's request is refused: a
/// device flooding keys blocks nobody else.
const MAX_OPEN_PER_WRITER: usize = 16;
/// The most tours a lobby remembers the writers of.
const MAX_TOURS: usize = 512;
/// Seconds a match must have been open before a newer tour or the cap may close it: by then every racer wrote its
/// request (a second or so apart), so the first writer alone is never its majority, and a device flooding fake keys
/// closes at most the cap's worth every this many seconds.
const SETTLED_SECS: f64 = 30.0;

/// Seconds between two refusal lines for one member ([`Referee::log_refusal`]): a device flooding keys fills the log
/// with one line a minute, the count of the rest on the next.
const REFUSAL_LOG_SECS: f64 = 60.0;
/// The most of a request key a log line carries (keys are about 25 bytes; a member writes the rest).
const LOGGED_KEY: usize = 48;

/// The rating scope a request's `mode` names ([`vr::SCOPES`]), if any.
fn scope_of(fields: &Fields) -> Option<&'static str> {
    fields.get("mode").and_then(Value::as_str).and_then(|m| vr::SCOPES.iter().copied().find(|s| *s == m))
}

/// The scope a public lobby's mode fixes for every match in it: `Normal24` races, `Battle24` battles, `Survival24`
/// knockout. A room (`Private24`, whatever its matches are) fixes none.
pub fn scope_of_lobby(mode: &str) -> Option<&'static str> {
    match mode {
        "Normal24" => Some("normal"),
        "Battle24" => Some("battle"),
        "Survival24" => Some("survival"),
        _ => None,
    }
}

/// `key` cut to [`LOGGED_KEY`] characters for the log.
fn short_key(key: &str) -> String {
    let mut s: String = key.chars().take(LOGGED_KEY).collect();
    if s.len() < key.len() {
        s.push('…');
    }
    s
}

/// The tour a request key belongs to: the key without its section number. Keys are `<course>_1_0_<section>_<x>`
/// (`Surv_<course>_…` for knockout), `<x>` the same for every section of one tour and new for every tour; a race is a
/// tour of one section.
fn tour_of(key: &str) -> String {
    let mut parts: Vec<&str> = key.split('_').collect();
    if parts.len() >= 3 {
        parts.remove(parts.len() - 2);
    }
    parts.join("_")
}

/// How long `m`'s order may stand still before the result is final with what it has.
fn idle_secs(m: &Match) -> f64 {
    if m.scope == Some("normal") { IDLE_SECS_RACE } else { IDLE_SECS_OTHER }
}

/// How long after `m`'s order first moved its result is final at the latest: races (scope `normal`, rooms' too)
/// only.
fn final_secs(m: &Match) -> Option<f64> {
    (m.scope == Some("normal")).then_some(FINAL_SECS_RACE)
}

#[derive(Debug)]
struct Match {
    key: String,
    /// The tour of the key ([`tour_of`]).
    tour: String,
    /// A newer tour closed it, or the open-match cap made room ([`Referee::supersede`], [`Referee::make_room`]): final
    /// at the next tick, with what it has.
    superseded: Option<&'static str>,
    /// The member whose request opened it: its open matches count toward [`MAX_OPEN_PER_WRITER`].
    opener: Option<u32>,
    /// Players in the match (`option.total_player_count`).
    total: usize,
    /// Finish / elimination order (0-based race-player indices): the reports' [`consensus`].
    order: Vec<i64>,
    /// The order as published in the open result: append-only, see [`Match::publish`].
    published: Vec<i64>,
    /// ussids that reported.
    reporters: HashSet<u32>,
    /// Each reporter's own list (its longest), with the turn of its first report.
    reports: BTreeMap<u32, (usize, Vec<i64>)>,
    /// Some pair had reporters on both sides (logged once).
    contested: bool,
    /// ussids of the match (request `users` / `ussid_map` values, else the lobby's members).
    players: BTreeSet<u32>,
    /// Race-player index -> ussid, the request's `ussid_map` as sent. Keyed by index: a split-screen seat is one
    /// ussid with two race players, so a ussid may hold more than one index.
    seat_of: BTreeMap<i64, u32>,
    /// Entries of the request's `ussid_map` as sent (before the member and range checks), for the log.
    map_sent: usize,
    /// The lobby's members when the match opened: the racers a later request may map (late joiners come after).
    roster: BTreeSet<u32>,
    /// Indices a later request seated ([`Match::merge_map`]): listed and rated like any seat, never waited for.
    merged: BTreeSet<i64>,
    /// ussids a later request added to the players.
    merged_players: BTreeSet<u32>,
    /// Indices whose later claims collided, and the ussids that held them: never seated again.
    unseated: BTreeSet<i64>,
    unseated_players: BTreeSet<u32>,
    /// Members of the roster who wrote this match's request: racers (the request is written by the race's own rule,
    /// 1.9.0 `0x243e7b0`, a slot of the race rule classes; a member who is not racing writes none). Each holds at least
    /// one index, so the result waits for as many listed and for their reports, bounded by the deadlines.
    writers: BTreeSet<u32>,
    /// The writers whose request came within [`SETTLED_SECS`] of the opening ([`Match::racers_here`]).
    settled_writers: BTreeSet<u32>,
    /// Writers who left the lobby without being one of the players (no map entry): no longer waited for, and not
    /// counted among the retired.
    left: BTreeSet<u32>,
    /// When the match opened: a member whose own request comes within [`ROSTER_GRACE_SECS`] joins the roster (seated at
    /// the race's start).
    opened_at: f64,
    /// Map entries a later request sent for another racer: (index, ussid) -> its writer, taken once a second writer
    /// sends the same pair.
    vouched: BTreeMap<(i64, u32), u32>,
    /// When the order first moved (its first listed racer): a race's [`FINAL_SECS_RACE`] counts from here.
    first_moved_at: Option<f64>,
    /// ussids that left mid-match.
    retired: BTreeSet<u32>,
    /// When every racer was first placed (see [`Match::complete`]): the grace counts from here.
    complete_at: Option<f64>,
    /// The same by the rules before majority placing (every listed racer counts), for the log only.
    old_complete_at: Option<f64>,
    /// The placed racers as last seen ([`Match::placed`]), when they last changed, and when the first was placed.
    placed_last: Vec<i64>,
    placed_moved_at: Option<f64>,
    first_placed_at: Option<f64>,
    /// When, and why, the rules before majority placing would have made the result final (logged once).
    old_final_at: Option<(f64, &'static str)>,
    /// The lists named every racer [`QUIET_SECS`] ago with nobody placed (logged once).
    quiet_logged: bool,
    /// [`FINAL_SECS_RACE`] since the first listing with nobody placed (logged once).
    unplaced_logged: bool,
    /// A room's verdict waited for its unmapped racers ([`Match::waits_for_cpus`], logged once).
    cpus_logged: bool,
    /// The referee's [`Mode`] when the match opened, and its early seconds ([`EARLY_SECS`]).
    mode: Mode,
    early_secs: f64,
    /// When the order last changed (none while nobody is listed): the idle deadline counts from here.
    moved_at: Option<f64>,
    final_: bool,
    create_time: u64,
    /// Each in-time writer's `mode` (the writers of [`SETTLED_SECS`]), in a match whose lobby fixes no scope: the
    /// scope is what most of them sent ([`Match::vote_mode`]).
    mode_votes: BTreeMap<u32, &'static str>,
    /// The scope the lobby fixes ([`scope_of_lobby`]): no writer's `mode` changes it.
    lobby_scope: Option<&'static str>,
    /// The match's rating scope: the lobby's ([`scope_of_lobby`]), else what most in-time writers' requests name (the
    /// first writer's alone at first; 2026-12-31: one device's `mode` used to decide whether majority placing applied).
    scope: Option<&'static str>,
    /// The request's `rating_enabled`.
    rating_enabled: bool,
    /// The course's number ([`course_of`]).
    course: Option<u32>,
    /// ussid -> raw rating, fixed when the result becomes final.
    ratings: Option<BTreeMap<u32, f64>>,
}

impl Match {
    /// A race-player index of this match: a key of the `ussid_map`, any index below `total`, else (no map) any slot of
    /// the game's 24. The indices are bit positions in the game's race-player mask, which has holes where a seat left
    /// or joined, so a mapped index may be `total` or more (`total` = the mask's popcount; live 2026-12-14: index 6 of
    /// 6 players, dropped from every report by a 0..total check, then placed last). An index below `total` without a
    /// map entry (a racer the map leaves out) is listed like any other: a game takes the final only once it lists every
    /// racer of its race-player mask (1.9.0 `0x243df40`; live 2026-12-15: maps of 2-5 entries in races of 7-12 kept
    /// every device in the race until its 70 s error). It has no seat: no vote of its own and no rating.
    ///
    /// Any slot of the game's 24 is taken: listing an index that is not one of a game's racers is harmless (the
    /// consumer ranks it as player 0, which it skips unless player 0 is eligible and not ranked yet, and player 0's own
    /// entry comes first), and an unmapped index never counts toward [`Match::complete`].
    fn is_index(&self, index: i64) -> bool {
        (0..MAX_PLAYERS).contains(&index)
    }

    /// A later request of this match, written by `writer` (the request's own `<ussid>`, which only that seat may write):
    /// the entries of its `ussid_map` the map lacks join it, and their racers join the players. An entry is taken only
    /// for an index not mapped yet, for a racer of the match's roster (the lobby's members when it opened: a late
    /// joiner, seated after, never) who holds no index yet, and only when it maps the writer itself or a second writer
    /// sent the same pair: one device cannot seat another racer anywhere, and nobody moves or takes a second index.
    fn merge_map(&mut self, fields: &Fields, members: &[u32], writer: Option<u32>, mono: f64) -> usize {
        // a member seated at the race's start whose own request comes just after the first: one of the race
        if let Some(w) = writer {
            let member = members.is_empty() || members.contains(&w);
            if member && !self.roster.is_empty() && !self.roster.contains(&w) && mono - self.opened_at <= ROSTER_GRACE_SECS
                && self.roster.len() < MAX_RACE_PLAYERS * 4
            {
                self.roster.insert(w);
            }
            self.note_writer(w, members, mono);
        }
        let Some(map) = fields.get("ussid_map").and_then(Value::entries) else { return 0 };
        self.map_sent = self.map_sent.max(map.0.len());
        let mut added = 0;
        for (index, ussid) in map.0.iter().take(MAX_RACE_PLAYERS * 2) {
            if self.seat_of.len() >= MAX_RACE_PLAYERS || self.vouched.len() >= MAX_RACE_PLAYERS * 4 {
                break;
            }
            let (Ok(i), Some(u)) = (index.parse::<i64>(), ussid.as_int().and_then(|u| u32::try_from(u).ok())) else {
                continue;
            };
            let in_roster = self.roster.is_empty() || self.roster.contains(&u);
            let member = members.is_empty() || members.contains(&u);
            if !(0..MAX_RACE_PLAYERS as i64).contains(&i) || !in_roster || !member || self.unseated.contains(&i) {
                continue;
            }
            let own = writer == Some(u);
            let seconded = match (writer, self.vouched.get(&(i, u))) {
                (Some(w), Some(&first)) => first != w,
                _ => false,
            };
            if !own && !seconded {
                if let Some(w) = writer {
                    self.vouched.entry((i, u)).or_insert(w);
                }
                continue;
            }
            // a later seat claimed for another racer too (by that racer itself, or by two writers): nobody holds it
            if let Some(&held) = self.seat_of.get(&i) {
                if held != u && self.merged.contains(&i) {
                    self.unseat(i);
                }
                continue;
            }
            if self.seat_of.values().any(|&v| v == u) || self.unseated_players.contains(&u)
                || (!self.players.contains(&u) && self.players.len() >= MAX_RACE_PLAYERS)
            {
                continue;
            }
            self.seat_of.insert(i, u);
            self.merged.insert(i);
            if self.players.insert(u) {
                self.merged_players.insert(u);
            }
            added += 1;
        }
        if added > 0 {
            eprintln!("referee: match {}: a later request mapped {added} more racer(s): {} mapped, {} player(s)", self.key,
                      self.seat_of.len(), self.players.len());
        }
        added
    }
    /// `w` wrote this match's request: one of its racers, when a member of its roster.
    fn note_writer(&mut self, w: u32, members: &[u32], mono: f64) {
        let member = members.is_empty() || members.contains(&w);
        if member && (self.roster.is_empty() || self.roster.contains(&w)) && self.writers.len() < MAX_RACE_PLAYERS {
            self.writers.insert(w);
            if mono - self.opened_at <= SETTLED_SECS {
                self.settled_writers.insert(w);
            }
        }
    }

    /// `w`'s request named `mode`: in a match whose lobby fixes no scope (a room), an in-time writer's vote, and the
    /// scope becomes what most votes name. A tie goes to `normal` when it is one of the tied (majority placing then
    /// applies: never fewer checks for a split), else stays as it is. A lobby's scope never moves.
    fn vote_mode(&mut self, w: u32, mode: Option<&'static str>) {
        let Some(mode) = mode else { return };
        if self.lobby_scope.is_some() || !self.settled_writers.contains(&w) || self.mode_votes.contains_key(&w) {
            return;
        }
        self.mode_votes.insert(w, mode);
        let count = |s: &str| self.mode_votes.values().filter(|v| **v == s).count();
        let top = vr::SCOPES.iter().map(|s| count(s)).max().unwrap_or(0);
        let tied: Vec<&'static str> = vr::SCOPES.iter().copied().filter(|s| count(s) == top).collect();
        let scope = if tied.contains(&"normal") {
            Some("normal")
        } else if tied.len() == 1 || !self.scope.is_some_and(|s| tied.contains(&s)) {
            tied.first().copied()
        } else {
            self.scope
        };
        if scope != self.scope {
            eprintln!("referee: match {}: mode {} by {} of {} in-time writer(s) (was {})", self.key, scope.unwrap_or("-"),
                      count(scope.unwrap_or("-")), self.mode_votes.len(), self.scope.unwrap_or("-"));
            self.scope = scope;
        }
    }

    /// Racers known to be in the race and still here: the request writers who did not leave.
    fn writers_here(&self) -> impl Iterator<Item = &u32> + '_ {
        self.writers.iter().filter(|u| !self.retired.contains(u) && !self.left.contains(u))
    }

    /// The racers who decide whether the match may close ([`Referee::supersede`], [`Referee::make_room`]): writers
    /// whose request came within [`SETTLED_SECS`] of its opening (a racer writes at the start; a member writing an old
    /// key later only to hold the match open counts for nothing here), still here.
    fn racers_here(&self) -> impl Iterator<Item = &u32> + '_ {
        self.settled_writers.iter().filter(|u| !self.retired.contains(u) && !self.left.contains(u))
    }

    /// A seat a later request gave, claimed for another racer as well: nobody holds index `i` (it is still listed by
    /// the votes, without a seat), and its holder takes no later seat.
    fn unseat(&mut self, i: i64) {
        let Some(u) = self.seat_of.remove(&i) else { return };
        self.merged.remove(&i);
        self.unseated.insert(i);
        self.unseated_players.insert(u);
        if self.merged_players.contains(&u) && self.indices_of(u).next().is_none() {
            self.players.remove(&u);
            self.merged_players.remove(&u);
        }
        eprintln!("referee: match {}: index {i} claimed for two racers: unseated", self.key);
    }

    /// The race-player indices of `ussid`'s seat (two for a split-screen seat), lowest first.
    fn indices_of(&self, ussid: u32) -> impl Iterator<Item = i64> + '_ {
        self.seat_of.iter().filter(move |(_, &u)| u == ussid).map(|(&i, _)| i)
    }

    /// A race (scope `normal`, rooms' too). Battle and knockout are not rated, and their eliminated devices may report
    /// little: every listed player counts there, as before, in every [`Mode`].
    fn is_race(&self) -> bool {
        self.scope == Some("normal")
    }

    /// A race closed by majority placing ([`Mode::Majority`]).
    fn by_majority(&self) -> bool {
        self.is_race() && self.mode == Mode::Majority
    }

    /// A race whose majority placing is tracked: decided by it, or only logged ([`Mode::Shadow`]).
    fn tracked(&self) -> bool {
        self.is_race() && self.mode != Mode::Old
    }

    /// Within [`EARLY_SECS`] of a race opening: majority placing places nobody yet.
    fn early(&self, mono: f64) -> bool {
        mono - self.opened_at < self.early_secs
    }

    /// The players still here (not retired), reported or not: a device that stays quiet still counts, so a quiet
    /// colluder never shrinks the majority. Only a leave does.
    fn active(&self) -> usize {
        self.players.iter().filter(|u| !self.retired.contains(u)).count().max(1)
    }

    /// More than half of the active players' reports list `index`.
    fn backed(&self, index: i64) -> bool {
        let listed = self.reports.iter().filter(|(u, (_, l))| !self.retired.contains(u) && l.contains(&index)).count();
        listed * 2 > self.active()
    }

    /// The racers the result places, in order: the published, then the rest of the consensus; in a race only those
    /// more than half of the active players' reports list, so one device's list places nobody (it decides only pairs
    /// the others split on). Everyone else goes after them, by index ([`Match::final_order`]).
    fn placed(&self) -> Vec<i64> {
        if self.by_majority() { self.placed_by_majority() } else { self.placed_by_all() }
    }

    /// The published, then the rest of the consensus that more than half of the active players' reports list.
    fn placed_by_majority(&self) -> Vec<i64> {
        let mut out = self.published.clone();
        out.extend(self.order.iter().filter(|&&i| !self.published.contains(&i) && self.backed(i)));
        out
    }

    /// The published, then the rest of the consensus (every listed racer: battle, knockout, [`Mode::Old`]).
    fn placed_by_all(&self) -> Vec<i64> {
        let mut out = self.published.clone();
        out.extend(self.order.iter().filter(|i| !self.published.contains(i)));
        out
    }

    /// Every active reporter's list holds every placed racer: no device is still short of what the majority placed
    /// (a quick verdict otherwise waits for the grace, which gives a slower device its seconds).
    fn seen_by_all(&self, placed: &[i64]) -> bool {
        self.reports.iter().filter(|(u, _)| !self.retired.contains(u)).all(|(_, (_, l))| placed.iter().all(|i| l.contains(i)))
    }

    fn retired_indices(&self, placed: &[i64]) -> Vec<i64> {
        self.seat_of.iter().filter(|(i, u)| self.retired.contains(u) && !placed.contains(i)).map(|(&i, _)| i).collect()
    }

    /// The final result's tail: the retired players, then the players still here not placed (a result made final by a
    /// deadline), each by index.
    fn unplaced_indices(&self) -> Vec<i64> {
        let placed = self.placed();
        let mut out = self.retired_indices(&placed);
        out.extend(self.seat_of.iter().filter(|(i, u)| !self.retired.contains(u) && !placed.contains(i)).map(|(&i, _)| i));
        out
    }

    /// The placed racers changed: the idle deadline counts from here, the race's deadline from the first.
    fn note_placed(&mut self, mono: f64) {
        if !self.tracked() || self.early(mono) {
            return;
        }
        let placed = self.placed_by_majority();
        if placed != self.placed_last {
            if !placed.is_empty() {
                self.placed_moved_at = Some(mono);
                self.first_placed_at.get_or_insert(mono);
            }
            self.placed_last = placed;
        }
    }

    /// The rules before majority placing would make the result final now: logged once, with what the majority has.
    fn old_would(&mut self, mono: f64, why: &'static str) {
        if self.final_ || self.old_final_at.is_some() || !self.by_majority() {
            return;
        }
        self.old_final_at = Some((mono, why));
        eprintln!("referee: match {}: the old rules would be final now ({why}); placed by a majority {} of {} listed ({})",
                  self.key, self.placed().len(), self.order.len(), self.reports_line());
    }

    /// [`Mode::Shadow`], at the verdict the old rules gave: what majority placing has, and whether it would be final too.
    fn shadow_line(&self, mono: f64) -> String {
        let placed = self.placed_by_majority();
        let full = self.complete_by(&placed);
        let would = if full && self.reported_by_all() && self.seen_by_all(&placed) && !self.early(mono) {
            "final too".to_owned()
        } else if full {
            "final after the grace".to_owned()
        } else if let Some(t) = self.first_placed_at {
            format!("waiting: the race's deadline at +{:.0} s", (t + FINAL_SECS_RACE - mono).max(0.0))
        } else {
            format!("waiting, nobody placed: the absolute deadline at +{:.0} s", (self.opened_at + ABSOLUTE_SECS_RACE - mono).max(0.0))
        };
        format!("referee: match {}: shadow: a majority placed {} of {} listed ({} of {} active reported); majority placing \
                 would be {would} ({}); {}",
                self.key, placed.len(), self.order.len(), self.reports.keys().filter(|u| !self.retired.contains(u)).count(),
                self.active(), self.reports_line(), self.seats_line())
    }

    /// For the flip check: the active devices (the voters, [`Match::active`]) beside the seat indices and the slots of
    /// `total_player_count` no seat holds (CPU racers, an index the maps left out), which never vote. "active 21
    /// device(s), 22 seat index(es) of total 23, 1 unmapped". Appended last, so the line's earlier fields read as before.
    fn seats_line(&self) -> String {
        format!("active {} device(s), {} seat index(es) of total {}, {} unmapped", self.active(), self.seat_of.len(), self.total,
                self.total.saturating_sub(self.seat_of.len()))
    }

    /// For the log: each unplaced index with its ussid and whether it left or is still here ("2=54 here, 5=20 left"),
    /// so a stuck tail can be matched to the room's mesh host.
    fn unplaced_line(&self) -> String {
        let parts: Vec<String> = self
            .unplaced_indices()
            .into_iter()
            .map(|i| match self.seat_of.get(&i) {
                Some(u) => format!("{i}={u} {}", if self.retired.contains(u) { "left" } else { "here" }),
                None => format!("{i}=?"),
            })
            .collect();
        if parts.is_empty() { "-".to_owned() } else { parts.join(", ") }
    }

    /// Every player is either in the order or retired. With a `ussid_map`, its players are the match: a seat the
    /// request's `total_player_count` counts but no mapped member holds can never be listed (live 2026-12-14, match
    /// 3770564897_1_0_1_ba570: a seat that left in the intermission was still in the count of 7, 6 mapped, and the
    /// result waited for the idle deadline). Every seat of the first map counts, both of a split-screen seat's; seats a
    /// later request gave, unmapped indices, the roster and `total` never do (a member who is not racing would hold the
    /// result until a deadline). Without a map, `total` (a retired player counts, its index unknown).
    ///
    /// Every racer who wrote the request (see `writers`) holds an index: as many must be listed (a first map of 2-5
    /// seats in a public race of 11 would otherwise end seconds after the first finish, its other racers still driving
    /// and placed by index).
    ///
    /// "Listed" is placed ([`Match::placed`]): in a race, by more than half of the active players' reports.
    fn complete(&self) -> bool {
        self.complete_by(&self.placed())
    }

    /// The same by the rules before majority placing (every listed racer counts), for the log.
    fn complete_old(&self) -> bool {
        self.complete_by(&self.order)
    }

    fn complete_by(&self, listed: &[i64]) -> bool {
        if !self.seat_of.is_empty() {
            return self.first_seats().all(|(i, u)| self.retired.contains(u) || listed.contains(i))
                && listed.len() >= self.writers_here().count();
        }
        listed.len() + self.retired.len() >= self.total
    }

    /// The racers `total_player_count` counts past the mapped seats: in a room, its CPUs (or a seat that left in the
    /// intermission, still in the count).
    fn unmapped_racers(&self) -> usize {
        self.total.saturating_sub(self.seat_of.len())
    }

    /// How many of the placed racers ([`Match::placed`]) hold no seat.
    fn unmapped_placed(&self) -> usize {
        self.placed().iter().filter(|i| !self.seat_of.contains_key(i)).count()
    }

    /// A room's race whose map leaves racers out and does not place them all yet (#45): no verdict on a complete order
    /// then, only the grace's ([`GRACE_SECS`]). The order is complete once the seats are placed, but a CPU nobody
    /// listed goes last by index, so in its grid slot: the race's devices list the CPUs still driving after the last
    /// human's finish, and this gives those lists their seconds. A public lobby has no CPUs and never waits.
    fn waits_for_cpus(&self, room: bool) -> bool {
        room && self.is_race() && !self.seat_of.is_empty() && self.unmapped_placed() < self.unmapped_racers()
    }

    /// The seats of the first request's map (see [`Match::complete`]).
    fn first_seats(&self) -> impl Iterator<Item = (&i64, &u32)> + '_ {
        self.seat_of.iter().filter(|(i, _)| !self.merged.contains(i))
    }

    /// Every player still here reported; with a `ussid_map`, its first seats (see [`Match::complete`]), one report each.
    fn reported_by_all(&self) -> bool {
        if !self.seat_of.is_empty() {
            return self.first_seats().all(|(_, u)| self.retired.contains(u) || self.reporters.contains(u))
                && self.writers_here().all(|u| self.reporters.contains(u));
        }
        self.players.iter().filter(|u| !self.retired.contains(u)).all(|u| self.reporters.contains(u))
            && self.reporters.len() + self.retired.len() >= self.total
    }

    /// The final result's indices, in order: what [`Match::document`] publishes once final.
    fn final_order(&self) -> Vec<i64> {
        let mut order = self.placed();
        order.extend(self.unplaced_indices());
        // then every slot of the game's 24 still unlisted (CPU racers nobody reported, a seat no request mapped), by
        // index: a game ranks only listed racers and takes the final only once every racer of its race-player mask is
        // ranked, so an index left out holds every device in the race. An index that is not one of its racers is
        // harmless: ranked as player 0, which its own (earlier) entry already ranked or which is not eligible (1.9.0
        // `0x243df40`, 1.8.0 `0x240dda8..0x240ddc4`).
        let tail: Vec<i64> = (0..MAX_PLAYERS).filter(|i| !order.contains(i)).collect();
        order.extend(tail);
        order
    }

    /// The log line of a result published final (counts only): listed indices against the request's
    /// `total_player_count` and its `ussid_map` (kept / sent), reporters, and whether the lists were complete.
    fn final_line(&self) -> String {
        format!(
            "referee: match {}: final ({}), {} listed, total_player_count {}, mapped {} of {} sent, {} reporter(s), {} retired, {}, \
             unmapped placed {} of {}",
            self.key,
            self.scope.unwrap_or("no mode"),
            self.final_order().len(),
            self.total,
            self.seat_of.len(),
            self.map_sent,
            self.reporters.len(),
            self.retired.len(),
            if self.complete() { "full list" } else { "deadline" },
            self.unmapped_placed(),
            self.unmapped_racers(),
        )
    }

    /// Once final: every player's rating, changed by this match when it is `rated` (a public lobby's) and kept in
    /// `store`. Only players whose user and race-player index are known take part; the rest keep theirs.
    fn conclude(&mut self, store: Option<&Store>, rated: bool, now: u64, mono: f64) {
        if !self.final_ || self.ratings.is_some() {
            return;
        }
        eprintln!("{}", self.final_line());
        if self.tracked() && !self.by_majority() {
            eprintln!("{}", self.shadow_line(mono));
        }
        if let Some((at, why)) = self.old_final_at {
            eprintln!("referee: match {}: final {:.0} s after the old rules would have been ({why})", self.key,
                      mono - at);
        }
        let scope = self.scope.unwrap_or(vr::SCOPES[0]);
        let user = |u: u32| store.and_then(|s| s.user_of(u));
        let current = |user: Option<&str>| match (store, user) {
            (Some(s), Some(user)) => s.get(user, scope),
            _ => vr::Rating::default(),
        };
        let mut out: BTreeMap<u32, f64> = self.players.iter().map(|&u| (u, current(user(u).as_deref()).rating)).collect();
        // One device alone never moves anyone's rating: at least two players' reports (2026-12-14, one member's fake
        // matches moved a stranger's VR). Majority placing: two of them listing someone, and somebody placed.
        let majority = self.by_majority();
        let placed = self.placed();
        let changes = rated
            && self.rating_enabled
            && self.reporters.len() >= 2
            && (!majority || (self.reports.values().filter(|(_, l)| !l.is_empty()).count() >= 2 && !placed.is_empty()))
            && self.scope.is_some_and(|s| vr::RATED_SCOPES.contains(&s));
        if let (true, Some(store)) = (changes, store) {
            // a player nobody listed (one who left) loses to everyone listed, and ties the others like it; a
            // split-screen seat is one account, rated by its lowest index
            let field: Vec<(u32, String, vr::Rating, i64)> = self
                .players
                .iter()
                .filter_map(|&u| {
                    let index = self.indices_of(u).next()?;
                    let user = user(u)?;
                    let old = current(Some(&user));
                    Some((u, user, old, index))
                })
                .collect();
            if field.len() >= 2 {
                let ratings: Vec<f64> = field.iter().map(|f| f.2.rating).collect();
                // majority placing: a pair neither placed counts for nothing (not a tie: Elo moves a tie between
                // unequal ratings), so what one device alone listed of them moves nobody
                let new = vr::elo_scores_some(&ratings, |i, j| {
                    let (a, b) = (field[i].3, field[j].3);
                    (!majority || placed.contains(&a) || placed.contains(&b)).then(|| pair_score(&self.reports, a, b))
                });
                for ((ussid, user, old, _), rating) in field.iter().zip(new) {
                    store.set(user, scope, vr::Rating { rating, races: old.races + 1, updated: now });
                    out.insert(*ussid, rating);
                }
            }
        }
        self.ratings = Some(out);
    }

    /// "ussid:[i,j,...]" per reporter, for the log.
    fn reports_line(&self) -> String {
        self.reports.iter().map(|(u, (_, l))| format!("{u}:{l:?}")).collect::<Vec<_>>().join(" ")
    }

    /// Extend the published order. The game ranks a player at its place the first time a result lists it and never
    /// looks at it again (1.9.0 `0x243df40`), so a published place must never move, and one device must not fix places
    /// for everyone: the next player of the consensus is published only when more than half of the active (not
    /// retired) players' reports list it and, for every other player not yet published, saw it ahead. The first that
    /// falls short stops it; devices see a finish about a second apart, and the game waits for a rank meanwhile.
    fn publish(&mut self, mono: f64) {
        if self.by_majority() && self.early(mono) {
            return;   // the roster is still coming in (see [`EARLY_SECS`])
        }
        let active: BTreeMap<u32, (usize, Vec<i64>)> =
            self.reports.iter().filter(|(u, _)| !self.retired.contains(u)).map(|(u, r)| (*u, r.clone())).collect();
        let n = self.players.iter().filter(|u| !self.retired.contains(u)).count().max(1);
        let mut everyone: Vec<i64> = self.seat_of.keys().chain(self.order.iter()).copied().collect();
        everyone.sort_unstable();
        everyone.dedup();
        while let Some(x) = self.order.iter().copied().find(|i| !self.published.contains(i)) {
            let listed = active.values().filter(|(_, l)| l.contains(&x)).count();
            let ahead_of_all = everyone
                .iter()
                .filter(|&&y| y != x && !self.published.contains(&y))
                .all(|&y| ahead(&active, x, y) * 2 > n);
            if listed * 2 <= n || !ahead_of_all {
                break;
            }
            self.published.push(x);
        }
    }

    fn document(&self, name: &str, now: u64, session_count: bool) -> Document {
        // once final: the rest of the consensus, then whoever no list named
        let order = if self.final_ { self.final_order() } else { self.published.clone() };
        let mut fields = Fields::new()
            .with("request_id", Value::str(&self.key))
            .with("status", Value::Int(i64::from(self.final_)))
            .with("result", Value::List(order.into_iter().map(Value::Int).collect()));
        if self.final_ {
            let rating = |u: &u32| self.ratings.as_ref().and_then(|r| r.get(u)).copied().unwrap_or(vr::START);
            let ratings = self.players.iter().fold(Fields::new(), |f, u| f.with(&u.to_string(), Value::Double(rating(u))));
            fields.set("ratings", Value::Map(ratings));
        }
        if session_count && self.final_ {
            // 1.8.0's result reader (0x6f972c) reads it unguarded when status != 0.
            fields.set("user_session_count", Value::Int(self.players.len() as i64));
            // Read (when present) since 1.8.0, beside `ratings`: the coefficient every profile carries too.
            let coefficients = self.players.iter().fold(Fields::new(), |f, u| f.with(&u.to_string(), Value::Double(vr::COEFFICIENT)));
            fields.set("coefficients", Value::Map(coefficients));
        }
        Document { name: name.to_owned(), fields, create_time: self.create_time, update_time: now }
    }
}

/// How many reporters saw `a` ahead of `b`: a list with both ranks them; a list with only `a` saw `a` out of the race
/// first (lists are cumulative); a list with neither says nothing.
fn ahead(reports: &BTreeMap<u32, (usize, Vec<i64>)>, a: i64, b: i64) -> usize {
    reports
        .values()
        .filter(|(_, l)| match (l.iter().position(|&i| i == a), l.iter().position(|&i| i == b)) {
            (Some(x), Some(y)) => x < y,
            (Some(_), None) => true,
            _ => false,
        })
        .count()
}

/// `a` against `b` by the reporters' majority: 1 won, 0 lost, 0.5 a tie (split reporters, or none saw either).
fn pair_score(reports: &BTreeMap<u32, (usize, Vec<i64>)>, a: i64, b: i64) -> f64 {
    match ahead(reports, a, b).cmp(&ahead(reports, b, a)) {
        std::cmp::Ordering::Greater => 1.0,
        std::cmp::Ordering::Equal => 0.5,
        std::cmp::Ordering::Less => 0.0,
    }
}

/// The finish order: every player any report lists, by pairs won against the others (a tie half), best first; equal
/// scores (a pair the reporters split on) by race-player index, so reporting first wins nothing. And whether some pair
/// had reporters on both sides.
fn consensus(reports: &BTreeMap<u32, (usize, Vec<i64>)>) -> (Vec<i64>, bool) {
    let mut players: Vec<i64> = Vec::new();
    for (_, l) in reports.values() {
        for &i in l {
            if !players.contains(&i) {
                players.push(i);
            }
        }
    }
    let score = |a: i64| players.iter().filter(|&&b| b != a).map(|&b| pair_score(reports, a, b)).sum::<f64>();
    let mut order = players.clone();
    // equal scores (a split pair) by race-player index: neutral, so reporting first wins nothing
    order.sort_by(|&a, &b| score(b).total_cmp(&score(a)).then(a.cmp(&b)));
    let contested = players.iter().enumerate().any(|(k, &a)| {
        players[k + 1..].iter().any(|&b| ahead(reports, a, b) > 0 && ahead(reports, b, a) > 0)
    });
    (order, contested)
}

/// The course a request names: its `course_id` (game 1.8.0 and later; signed or not), else the number its key starts
/// with (live keys: `226602232_1_0_1_bdd82`). The numbers are MurmurHash3 of the game's own course names.
fn course_of(key: &str, fields: &Fields) -> Option<u32> {
    fields
        .get("course_id")
        .and_then(Value::as_int)
        .and_then(|c| u32::try_from(c).ok().or_else(|| i32::try_from(c).ok().map(|c| c as u32)))
        .filter(|&c| c != 0)
        .or_else(|| key.split_once('_')?.0.parse().ok().filter(|&c| c != 0))
}

/// A result document to store and publish.
#[derive(Debug, Clone, PartialEq)]
pub struct Verdict {
    pub doc: Document,
    pub opened: bool,
    pub final_: bool,
}

/// One lobby's referee.
#[derive(Debug)]
pub struct Referee {
    /// Salt for result ids, so two lobbies never share a result document id.
    salt: String,
    /// Final results carry `user_session_count` and `coefficients` (game 1.8.0 lobbies).
    pub session_count: bool,
    /// Matches here change ratings (a public lobby, not a room).
    pub rated: bool,
    /// Where ratings are read and kept (none: everyone at [`vr::START`]).
    pub store: Option<Arc<Store>>,
    /// How races are closed: [`Mode::Majority`] here; the server sets it from `<PREFIX>_REFEREE` ([`Mode::parse`]).
    pub mode: Mode,
    /// Seconds after a race opened before majority placing places anyone: 0 here, [`EARLY_SECS`] on the server.
    pub early_secs: f64,
    /// The scope the lobby's mode fixes for its matches ([`scope_of_lobby`]); none in a room, where the in-time
    /// writers' requests decide.
    pub lobby_scope: Option<&'static str>,
    matches: HashMap<String, Match>,
    answered: HashSet<String>,
    /// Tour -> when its first section opened, and the members who wrote one of its requests.
    tours: HashMap<String, (f64, BTreeSet<u32>)>,
    /// Member -> when its last refusal line was logged, and the refusals since ([`Referee::log_refusal`]).
    refusals: HashMap<Option<u32>, (f64, u32)>,
}

impl Referee {
    pub fn new(salt: impl Into<String>) -> Self {
        Self {
            salt: salt.into(),
            session_count: false,
            rated: false,
            store: None,
            mode: Mode::Shadow,
            early_secs: 0.0,
            lobby_scope: None,
            matches: HashMap::new(),
            answered: HashSet::new(),
            tours: HashMap::new(),
            refusals: HashMap::new(),
        }
    }

    /// A refusal of `writer`'s request: logged at most once a member every [`REFUSAL_LOG_SECS`], with how many more
    /// were refused since its last line. Bounded: past a lobby's worth of members, only the recent ones are kept, and
    /// with every one of them recent a new writer's refusal is counted nowhere.
    fn log_refusal(&mut self, writer: Option<u32>, mono: f64, line: impl FnOnce() -> String) {
        if !self.refusals.contains_key(&writer) && self.refusals.len() >= MAX_RACE_PLAYERS * 4 {
            self.refusals.retain(|_, (t, _)| mono - *t < REFUSAL_LOG_SECS);
            if self.refusals.len() >= MAX_RACE_PLAYERS * 4 {
                return;
            }
        }
        let (at, more) = self.refusals.entry(writer).or_insert((f64::NEG_INFINITY, 0));
        if mono - *at < REFUSAL_LOG_SECS {
            *more = more.saturating_add(1);
            return;
        }
        let since = std::mem::take(more);
        *at = mono;
        if since > 0 {
            eprintln!("{} ({since} more refused since this member's last line)", line());
        } else {
            eprintln!("{}", line());
        }
    }

    /// `writer` wrote a request of `tour`. A tour seen for the first time opens now (`mono`); a later request of a tour
    /// the lobby no longer remembers notes nothing (it must not pass for a newer tour than the ones open).
    fn note_tour(&mut self, tour: &str, writer: Option<u32>, members: &[u32], mono: f64, opening: bool) {
        if !self.tours.contains_key(tour) {
            if !opening {
                return;
            }
            if self.tours.len() >= MAX_TOURS {
                // keep the tours of open matches, forget the rest
                let open: HashSet<&str> = self.matches.values().filter(|m| !m.final_).map(|m| m.tour.as_str()).collect();
                self.tours.retain(|t, _| open.contains(t.as_str()));
                if self.tours.len() >= MAX_TOURS {
                    return;
                }
            }
            self.tours.insert(tour.to_owned(), (mono, BTreeSet::new()));
        }
        if let (Some(w), Some((_, writers))) = (writer, self.tours.get_mut(tour)) {
            if (members.is_empty() || members.contains(&w)) && writers.len() < MAX_RACE_PLAYERS * 4 {
                writers.insert(w);
            }
        }
    }

    /// A newer tour closes the open matches of every tour before it once more than half of a match's racers still here
    /// (its request writers who did not leave; at least two while two of its roster are still in the lobby) wrote one of
    /// the newer tour's requests: they left that match for the new one. Each member writes only its own request, so one
    /// device alone never closes a match others play, and only a match open [`SETTLED_SECS`] (every racer wrote by
    /// then). Only forward: a late request of an older tour closes nothing opened after it. The floor counts the roster
    /// still here (`members`): a match of two whose other member left the lobby is closed by the one who stayed.
    fn supersede(&mut self, tour: &str, members: &[u32]) {
        let Some((first, writers)) = self.tours.get(tour) else { return };
        for m in self.matches.values_mut() {
            if m.final_ || m.superseded.is_some() || m.tour == tour || *first - m.opened_at < SETTLED_SECS {
                continue;
            }
            let here: Vec<u32> = m.racers_here().copied().collect();
            let roster_here = m
                .roster
                .iter()
                .filter(|u| (members.is_empty() || members.contains(u)) && !m.retired.contains(u) && !m.left.contains(u))
                .count();
            let racers = here.len().max(roster_here.min(2));
            let moved = here.iter().filter(|u| writers.contains(u)).count();
            if moved * 2 > racers {
                eprintln!("referee: match {}: tour {tour} began with {moved} of its {racers} racer(s): closed", m.key);
                m.superseded = Some("a newer tour began");
            }
        }
    }

    /// Open matches (neither final nor closed).
    fn open_matches(&self) -> impl Iterator<Item = (&String, &Match)> + '_ {
        self.matches.iter().filter(|(_, m)| !m.final_ && m.superseded.is_none())
    }

    /// Room for a match `writer` opens of tour `incoming`, when a cap is reached. Never a match another racer still here
    /// wrote in time ([`Match::racers_here`]): past [`MAX_OPEN_PER_WRITER`], `writer`'s own oldest that no other such
    /// racer wrote (a racer who never writes, room 4728d678's second device, does not hold it); past
    /// [`MAX_OPEN_MATCHES`], the oldest whose writers all left, or whose opener left and whose in-time racers still here
    /// all wrote a newer tour (they play on elsewhere: [`Referee::moved_on`]). Either only once open [`SETTLED_SECS`] (so
    /// a flood churns at most a cap's worth that often), never of `incoming`'s tour. Every match to close is chosen
    /// before any is closed: a refusal closes nothing. `Err` with the cap that refuses.
    fn make_room(&mut self, incoming: &str, writer: Option<u32>, members: &[u32], mono: f64) -> Result<(), &'static str> {
        let closable = |r: &Self, m: &Match, own: bool| {
            m.tour != incoming && mono - m.opened_at >= SETTLED_SECS
                && if own {
                    m.racers_here().all(|u| Some(*u) == writer)
                } else {
                    m.writers_here().next().is_none() || r.moved_on(m, members)
                }
        };
        let oldest = |r: &Self, own: bool, skip: Option<&String>| {
            r.open_matches()
                .filter(|(name, m)| Some(*name) != skip && (!own || m.opener == writer) && closable(r, m, own))
                .min_by(|(_, a), (_, b)| a.opened_at.total_cmp(&b.opened_at).then_with(|| a.key.cmp(&b.key)))
                .map(|(name, _)| name.clone())
        };
        let open = self.open_matches().count();
        let mut close: Vec<(String, &'static str)> = Vec::new();
        if self.open_matches().filter(|(_, m)| m.opener == writer).count() >= MAX_OPEN_PER_WRITER {
            let why = "its writer's open matches at the cap";
            close.push((oldest(self, true, None).ok_or(why)?, why));
        }
        // the writer's own close already makes a place in the lobby
        if open - close.len() >= MAX_OPEN_MATCHES {
            let why = "the lobby's open matches at the cap";
            close.push((oldest(self, false, close.first().map(|(n, _)| n)).ok_or(why)?, why));
        }
        for (name, why) in close {
            let m = self.matches.get_mut(&name).expect("listed");
            eprintln!("referee: match {}: {why}, closed to open one of tour {incoming}", m.key);
            m.superseded = Some(why);
        }
        Ok(())
    }

    /// `m`'s opener left the lobby (`members`, or retired or left from `m`), and every racer of `m` still here who wrote
    /// in time ([`Match::racers_here`]) wrote a request of a tour that began after `m` opened: nobody plays `m` any
    /// more, though its writers are still in the lobby (the long tail a newer tour's majority rule leaves: a match two
    /// racers wrote whose opener went). Each member writes only its own requests, so nobody moves another racer on.
    fn moved_on(&self, m: &Match, members: &[u32]) -> bool {
        let gone = |u: &u32| (!members.is_empty() && !members.contains(u)) || m.retired.contains(u) || m.left.contains(u);
        let Some(opener) = m.opener else { return false };
        gone(&opener)
            && m.racers_here().all(|u| {
                self.tours.iter().any(|(t, (first, writers))| *t != m.tour && *first > m.opened_at && writers.contains(u))
            })
    }

    /// Any result not final yet.
    pub fn in_event(&self) -> bool {
        self.matches.values().any(|m| !m.final_)
    }

    /// The course of the match being played: the last opened of those not final yet.
    pub fn course(&self) -> Option<u32> {
        self.matches.values().filter(|m| !m.final_).max_by(|a, b| a.opened_at.total_cmp(&b.opened_at))?.course
    }

    /// A member wrote `name` with `fields`. `members` are the lobby's ussids (fallback for the
    /// player list). Returns the result document to publish, if any.
    pub fn on_write(&mut self, name: &str, fields: &Fields, members: &[u32], now: u64, mono: f64) -> Option<Verdict> {
        if let Some(rest) = name.strip_prefix(REQUEST) {
            return self.open(rest, fields, members, now, mono);
        }
        if let Some(rest) = name.strip_prefix(REPORT) {
            return self.report(rest, fields, now, mono);
        }
        None
    }

    fn open(&mut self, rest: &str, fields: &Fields, members: &[u32], now: u64, mono: f64) -> Option<Verdict> {
        let session_count = self.session_count;
        let parts: Vec<&str> = rest.split('/').collect();
        let [writer, "Request", key] = parts[..] else { return None };
        if key.len() > 128 {
            let len = key.len();
            self.log_refusal(writer.parse::<u32>().ok(), mono, || format!("referee: a request key of {len} bytes: refused"));
            return None;
        }
        let tour = tour_of(key);
        let answered = self.answered.contains(key);
        self.note_tour(&tour, writer.parse::<u32>().ok(), members, mono, !answered);
        self.supersede(&tour, members);
        if answered {
            // Every member writes the match's request; the first opened it. A later one may map racers the first left
            // out (live 2026-12-15: 2-5 map entries in races of 7-12): its new entries join the map.
            let id = Uuid::new_v5(&Uuid::NAMESPACE_URL, format!("mkwmp-referee/{}/{key}", self.salt).as_bytes());
            if let Some(m) = self.matches.get_mut(&format!("{RESULT}{id}")).filter(|m| !m.final_) {
                m.merge_map(fields, members, writer.parse::<u32>().ok(), mono);
                if let Ok(w) = writer.parse::<u32>() {
                    m.vote_mode(w, scope_of(fields));
                }
                Self::settle(m, mono, false, !self.rated);   // never final here: only a report, a leave or the tick publish one
            }
            return None;
        }
        // a key answered before `answered` was cleared: its match stays as it is (never reopened over its reports)
        let id = Uuid::new_v5(&Uuid::NAMESPACE_URL, format!("mkwmp-referee/{}/{key}", self.salt).as_bytes());
        if self.matches.contains_key(&format!("{RESULT}{id}")) {
            self.answered.insert(key.to_owned());
            return None;
        }
        // Bounded: open matches per member and per lobby, and the keys answered (a lobby lives for hours, not thousands
        // of races). A match closed meanwhile (final at the next tick) no longer counts.
        let opener = writer.parse::<u32>().ok().filter(|w| members.is_empty() || members.contains(w));
        if let Err(why) = self.make_room(&tour, opener, members, mono) {
            self.log_refusal(opener, mono, || format!("referee: match {}: {why}, none closable: refused", short_key(key)));
            if !self.matches.values().any(|m| m.tour == tour && !m.final_) {
                self.tours.remove(&tour);   // a refused tour registers nothing
            }
            return None;
        }
        if self.answered.len() >= 4096 {
            self.answered.clear();
        }
        if self.matches.len() >= MAX_OPEN_MATCHES * 2 {
            self.matches.retain(|_, m| !m.final_);
        }
        if !self.answered.insert(key.to_owned()) {
            return None;
        }
        let option = fields.get("option").and_then(Value::entries);
        let total = option
            .and_then(|o| o.get("total_player_count"))
            .and_then(Value::as_int)
            .and_then(|n| usize::try_from(n).ok())
            .filter(|&n| n > 0)
            .unwrap_or(members.len().max(2));
        let mut seat_of = BTreeMap::new();
        let mut players: BTreeSet<u32> = fields.get("users").map(Value::int_list).unwrap_or_default()
            .into_iter().filter_map(|u| u32::try_from(u).ok()).collect();
        // Only the lobby's members are a match's players, at most a full race of them (2026-12-14: a member listed
        // strangers to move their VR, and hundreds of indices held the lobby lock for seconds).
        let member = |u: &u32| members.is_empty() || members.contains(u);
        players.retain(member);
        let mut map_sent = 0;
        if let Some(map) = fields.get("ussid_map").and_then(Value::entries) {
            map_sent = map.0.len();
            for (index, ussid) in &map.0 {
                if seat_of.len() >= MAX_RACE_PLAYERS {
                    break;
                }
                if let (Ok(i), Some(u)) = (index.parse::<i64>(), ussid.as_int().and_then(|u| u32::try_from(u).ok())) {
                    if (0..MAX_RACE_PLAYERS as i64).contains(&i) && member(&u) {
                        seat_of.insert(i, u);
                        players.insert(u);
                    }
                }
            }
        }
        while players.len() > MAX_RACE_PLAYERS {
            let last = *players.iter().next_back().expect("not empty");
            players.remove(&last);
        }
        if players.is_empty() {
            players.extend(members.iter().copied().take(MAX_RACE_PLAYERS));
        }
        let total = total.min(MAX_RACE_PLAYERS);
        let asked = scope_of(fields);
        if let Some(lobby) = self.lobby_scope.filter(|l| asked != Some(*l)) {
            let said: String = fields.get("mode").and_then(Value::as_str).unwrap_or("-").chars().take(16).collect();
            eprintln!("referee: match {}: the request says mode {said:?}, the lobby {lobby}: the lobby's counts", short_key(key));
        }
        let course = match fields.get("course_id") {
            None => "none".to_owned(),
            Some(v) => v.as_int().map_or("not a number".to_owned(), |c| c.to_string()),
        };
        eprintln!("referee: match {key}: opened: users {}, ussid_map {map_sent} ({} kept), {} member(s), total_player_count {total}, \
                   course_id {course}",
                  fields.get("users").map(Value::int_list).map_or(0, |l| l.len()), seat_of.len(), members.len());
        if !seat_of.is_empty() && seat_of.len() != total {
            eprintln!("referee: match {key}: total_player_count {total}, {} mapped; the mapped players are the match", seat_of.len());
        }
        let id = Uuid::new_v5(&Uuid::NAMESPACE_URL, format!("mkwmp-referee/{}/{key}", self.salt).as_bytes());
        let name = format!("{RESULT}{id}");
        let m = Match {
            key: key.to_owned(),
            tour,
            superseded: None,
            opener,
            total,
            order: Vec::new(),
            published: Vec::new(),
            reporters: HashSet::new(),
            reports: BTreeMap::new(),
            contested: false,
            players,
            seat_of,
            map_sent,
            roster: members.iter().copied().take(MAX_RACE_PLAYERS * 4).collect(),
            merged: BTreeSet::new(),
            merged_players: BTreeSet::new(),
            unseated: BTreeSet::new(),
            unseated_players: BTreeSet::new(),
            writers: BTreeSet::new(),
            settled_writers: BTreeSet::new(),
            left: BTreeSet::new(),
            opened_at: mono,
            vouched: BTreeMap::new(),
            first_moved_at: None,
            retired: BTreeSet::new(),
            complete_at: None,
            old_complete_at: None,
            placed_last: Vec::new(),
            placed_moved_at: None,
            first_placed_at: None,
            old_final_at: None,
            quiet_logged: false,
            unplaced_logged: false,
            cpus_logged: false,
            mode: self.mode,
            early_secs: self.early_secs,
            moved_at: None,
            final_: false,
            create_time: now,
            mode_votes: BTreeMap::new(),
            lobby_scope: self.lobby_scope,
            scope: self.lobby_scope.or(asked),
            rating_enabled: fields.get("rating_enabled") == Some(&Value::Bool(true)),
            course: course_of(key, fields),
            ratings: None,
        };
        let mut m = m;
        if let Ok(w) = writer.parse::<u32>() {
            m.note_writer(w, members, mono);
            m.vote_mode(w, asked);
        }
        let doc = m.document(&name, now, session_count);
        self.matches.insert(name, m);
        Some(Verdict { doc, opened: true, final_: false })
    }

    fn report(&mut self, rest: &str, fields: &Fields, now: u64, mono: f64) -> Option<Verdict> {
        let session_count = self.session_count;
        let parts: Vec<&str> = rest.split('/').collect();
        let [uuid, "User", ussid] = parts[..] else { return None };
        let name = format!("{RESULT}{uuid}");
        let m = self.matches.get_mut(&name).filter(|m| !m.final_)?;
        let Ok(u) = ussid.parse::<u32>() else { return None };
        if !m.players.contains(&u) {
            if !m.writers.contains(&u) || m.reporters.contains(&u) {
                return None;   // joined after the match started: not one of its players
            }
            // a racer no map seats: its report counts as reported (no vote: its index is unknown)
            m.reporters.insert(u);
            Self::settle(m, mono, true, !self.rated);
            m.conclude(self.store.as_deref(), self.rated, now, mono);
            return Some(Verdict { doc: m.document(&name, now, session_count), opened: false, final_: m.final_ });
        }
        let mut list: Vec<i64> = Vec::new();
        for index in fields.get("result").map(Value::int_list).unwrap_or_default() {
            if m.is_index(index) && !list.contains(&index) {
                list.push(index);
            }
        }
        let turn = m.reports.len();
        let entry = m.reports.entry(u).or_insert((turn, Vec::new()));
        if list.len() >= entry.1.len() {
            entry.1 = list;   // cumulative: the longest list a device sent is its latest
        }
        m.reporters.insert(u);
        let (order, contested) = consensus(&m.reports);
        if contested && !m.contested {
            eprintln!("referee: match {}: reports disagree, split pairs are ties ({})", m.key, m.reports_line());
        }
        if order != m.order {
            m.moved_at = Some(mono);
            m.first_moved_at.get_or_insert(mono);
        }
        (m.order, m.contested) = (order, contested);
        m.publish(mono);
        Self::settle(m, mono, true, !self.rated);
        m.conclude(self.store.as_deref(), self.rated, now, mono);
        Some(Verdict { doc: m.document(&name, now, session_count), opened: false, final_: m.final_ })
    }

    /// `room`: the lobby is a room (not [`Referee::rated`]), where a race may have CPUs.
    fn settle(m: &mut Match, mono: f64, finalize: bool, room: bool) {
        m.note_placed(mono);
        let majority = m.by_majority();
        if majority && m.early(mono) {
            // the roster is still coming in: nothing complete, nothing final (see [`EARLY_SECS`]); the tick looks again
        } else if m.complete() {
            m.complete_at.get_or_insert(mono);
            if finalize {
                // majority placing: a device still short of a placed racer gets the grace instead of a verdict now
                let verdict = m.reported_by_all() && (!majority || m.seen_by_all(&m.placed()));
                // a room's CPUs still unplaced: the grace too (#45)
                let cpus = verdict && m.waits_for_cpus(room);
                if cpus && !m.cpus_logged {
                    m.cpus_logged = true;
                    eprintln!("referee: match {}: the seats are placed, {} of {} unmapped racer(s) not yet: final when \
                               they are or after the grace ({GRACE_SECS} s)",
                              m.key, m.unmapped_racers() - m.unmapped_placed(), m.unmapped_racers());
                }
                m.final_ = verdict && !cpus;
            }
        } else {
            m.complete_at = None;
        }
        // the rules before majority placing, for the log
        if m.complete_old() {
            m.old_complete_at.get_or_insert(mono);
            if finalize && m.reported_by_all() {
                m.old_would(mono, "every racer listed and reported");
            }
        } else {
            m.old_complete_at = None;
        }
    }

    /// A member left the lobby: retire them from every open match.
    pub fn retire(&mut self, ussid: u32, now: u64, mono: f64) -> Vec<Verdict> {
        let session_count = self.session_count;
        let mut out = Vec::new();
        for (name, m) in &mut self.matches {
            if m.final_ || !(m.players.contains(&ussid) || m.writers.contains(&ussid)) {
                continue;
            }
            if m.players.contains(&ussid) { m.retired.insert(ussid); } else { m.left.insert(ussid); }
            m.publish(mono);
            Self::settle(m, mono, true, !self.rated);
            m.conclude(self.store.as_deref(), self.rated, now, mono);
            out.push(Verdict { doc: m.document(name, now, session_count), opened: false, final_: m.final_ });
        }
        out
    }

    /// Finalize complete results whose grace has passed, and results whose order stood still past [`idle_secs`].
    pub fn tick(&mut self, now: u64, mono: f64) -> Vec<Verdict> {
        let session_count = self.session_count;
        let mut out = Vec::new();
        for (name, m) in &mut self.matches {
            if m.final_ {
                continue;
            }
            if let Some(why) = m.superseded {
                // nobody plays it any more: final with what it has (every unlisted racer after the listed ones), and
                // well-formed like any final (`result` of every slot, `ratings`; the 1.8.0 fields when the lobby wants)
                eprintln!("referee: match {}: {why}, final with {} of {} listed ({})", m.key, m.order.len(), m.total,
                          m.reports_line());
                m.final_ = true;
                m.conclude(self.store.as_deref(), self.rated, now, mono);
                out.push(Verdict { doc: m.document(name, now, session_count), opened: false, final_: true });
                continue;
            }
            if m.tracked() && !m.early(mono) {
                // past the early seconds: what the reports placed meanwhile counts now (in shadow too, for its line)
                m.note_placed(mono);
                if m.by_majority() && m.complete_at.is_none() && m.complete() {
                    m.complete_at = Some(mono);
                }
            }
            // the old race's deadline from the first listing passed, and still nobody placed by a majority: a race
            // whose players' games time out before a verdict (any size: half of the devices or more quiet). Logged
            // before any verdict of this tick, so shadow (whose old deadline falls on this very moment) logs it too.
            if m.tracked() && !m.unplaced_logged && m.placed_by_majority().is_empty()
                && m.first_moved_at.is_some_and(|t| mono - t >= FINAL_SECS_RACE)
            {
                m.unplaced_logged = true;
                eprintln!("referee: match {}: {FINAL_SECS_RACE} s since the first listing and a majority placed nobody \
                           ({} of {} active reported: {})",
                          m.key, m.reports.keys().filter(|u| !m.retired.contains(u)).count(), m.active(), m.reports_line());
            }
            // the tail's word: a majority's placed racers, or (battle, knockout, old and shadow) every listed one
            let word = if m.by_majority() { "placed" } else { "listed" };
            let graced = m.complete_at.is_some_and(|t| mono - t >= GRACE_SECS);
            // a race goes by its placed racers ([`Match::placed`]); battle and knockout by every listed one, as before
            let (moved, first) = if m.by_majority() { (m.placed_moved_at, m.first_placed_at) } else { (m.moved_at, m.first_moved_at) };
            let idle = moved.is_some_and(|t| mono - t >= idle_secs(m));
            let capped = final_secs(m).is_some_and(|cap| first.is_some_and(|t| mono - t >= cap));
            // only while nobody is placed: a placed race has its own deadline 60 s on, however long it ran
            let absolute = m.by_majority() && m.first_placed_at.is_none() && mono - m.opened_at >= ABSOLUTE_SECS_RACE;
            if idle && !graced {
                eprintln!("referee: match {}: the order stood still {} s, final with {} of {} {word} ({}); unplaced: {}",
                          m.key, idle_secs(m), m.placed().len(), m.total, m.reports_line(), m.unplaced_line());
            } else if capped && !graced {
                eprintln!("referee: match {}: {} s since the first finish, final with {} of {} {word} ({}); unplaced: {}",
                          m.key, FINAL_SECS_RACE, m.placed().len(), m.total, m.reports_line(), m.unplaced_line());
            } else if absolute && !graced {
                eprintln!("referee: match {}: {} s since it opened, final with {} of {} {word} ({}); unplaced: {}",
                          m.key, ABSOLUTE_SECS_RACE, m.placed().len(), m.total, m.reports_line(), m.unplaced_line());
            }
            if !(graced || idle || capped || absolute) && m.by_majority() {
                // the rules before majority placing, for the log
                if m.old_complete_at.is_some_and(|t| mono - t >= GRACE_SECS) {
                    m.old_would(mono, "a complete order past the grace");
                } else if m.first_moved_at.is_some_and(|t| mono - t >= FINAL_SECS_RACE) {
                    m.old_would(mono, "the race's deadline from the first listing");
                } else if m.moved_at.is_some_and(|t| mono - t >= idle_secs(m)) {
                    m.old_would(mono, "the order stood still");
                }
                // what an honest player in a small race would meet: lists that together name everyone, nobody placed
                if !m.quiet_logged && m.placed().is_empty() && m.old_complete_at.is_some_and(|t| mono - t >= QUIET_SECS) {
                    m.quiet_logged = true;
                    eprintln!("referee: match {}: the lists named every racer {QUIET_SECS} s ago and a majority placed nobody \
                               ({} of {} active reported: {})",
                              m.key, m.reports.keys().filter(|u| !m.retired.contains(u)).count(), m.active(), m.reports_line());
                }
            }
            if graced || idle || capped || absolute {
                m.final_ = true;
                m.conclude(self.store.as_deref(), self.rated, now, mono);
                out.push(Verdict { doc: m.document(name, now, session_count), opened: false, final_: true });
            }
        }
        out
    }
}

#[cfg(test)]
#[path = "referee_shadow_tests.rs"]
mod shadow_tests;

#[cfg(test)]
mod tests {
    use super::*;

    /// A referee that closes races by majority placing, with no early seconds (each test that wants them sets them).
    fn majority(lobby: &str) -> Referee {
        let mut r = Referee::new(lobby);
        r.mode = Mode::Majority;
        r
    }

    fn request(total: i64, map: &[(i64, i64)]) -> Fields {
        Fields::new()
            .with("users", Value::List(map.iter().map(|(_, u)| Value::Int(*u)).collect()))
            .with("ussid_map", Value::Map(map.iter().fold(Fields::new(), |f, (i, u)| f.with(&i.to_string(), Value::Int(*u)))))
            .with("mode", Value::str("battle"))
            .with("option", Value::Map(Fields::new().with("total_player_count", Value::Int(total)).with("dropout_rank", Value::Int(-1))))
    }

    fn report(order: &[i64]) -> Fields {
        Fields::new().with("result", Value::List(order.iter().map(|i| Value::Int(*i)).collect()))
    }

    fn status(v: &Verdict) -> i64 {
        v.doc.fields.get("status").and_then(Value::as_int).unwrap()
    }

    fn open(r: &mut Referee) -> String {
        let v = r.on_write("docs/@@RefereeRequest/1/Request/k1", &request(2, &[(0, 1), (1, 2)]), &[1, 2], 0, 0.0).unwrap();
        assert!(v.opened);
        assert_eq!(status(&v), 0);
        assert_eq!(v.doc.fields.get("result"), Some(&Value::List(vec![])));
        // the second member's identical request is not answered again
        assert!(r.on_write("docs/@@RefereeRequest/2/Request/k1", &request(2, &[(0, 1), (1, 2)]), &[1, 2], 0, 0.0).is_none());
        v.doc.name.rsplit('/').next().unwrap().to_owned()
    }

    #[test]
    fn final_only_after_every_player_reported() {
        let mut r = majority("lobby-a");
        let id = open(&mut r);
        // the faster device lists everyone first: still open, and one of two is no majority yet
        let v = r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[1, 0]), &[], 1, 1.0).unwrap();
        assert_eq!(status(&v), 0);
        assert_eq!(v.doc.fields.get("result"), Some(&Value::List(vec![])));
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[1]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[1, 0]));
        // no store, a battle, no rating_enabled: everyone keeps a new player's rating
        let ratings = v.doc.fields.get("ratings").and_then(Value::entries).unwrap();
        assert_eq!(ratings.get("1"), Some(&Value::Double(vr::START)));
        assert_eq!(ratings.get("2"), Some(&Value::Double(vr::START)));
        // final results take no more reports
        assert!(r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[1, 0]), &[], 3, 3.0).is_none());
    }

    #[test]
    fn the_course_comes_from_the_request_or_its_key() {
        let with = |c: i64| Fields::new().with("course_id", Value::Int(c));
        let key = "226602232_1_0_1_bdd82";
        assert_eq!(course_of(key, &with(2876346275)), Some(2876346275));
        assert_eq!(course_of(key, &with(2876346275 - (1 << 32))), Some(2876346275), "a signed number");
        for none in [with(0), with(1 << 40), Fields::new(), Fields::new().with("course_id", Value::str("x"))] {
            assert_eq!(course_of(key, &none), Some(226602232), "the key's");
        }
        for key in ["k1", "", "x_1", "0_1", "99999999999_1", "12"] {
            assert_eq!(course_of(key, &Fields::new()), None, "{key}");
        }
    }

    /// The last opened match's course while it is played; a final one's never.
    #[test]
    fn the_course_is_the_open_matchs() {
        let mut r = majority("lobby-a");
        assert_eq!(r.course(), None);
        let mut ids = Vec::new();
        for (t, key) in [(0.0, "11_a"), (5.0, "22_b")] {
            let req = request(2, &[(0, 1), (1, 2)]);
            let v = r.on_write(&format!("docs/@@RefereeRequest/1/Request/{key}"), &req, &[1, 2], 0, t).unwrap();
            ids.push(v.doc.name.rsplit('/').next().unwrap().to_owned());
        }
        for (id, before, after) in [(&ids[1], Some(22), Some(11)), (&ids[0], Some(11), None)] {
            assert_eq!(r.course(), before);
            for u in 1..=2 {
                r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[1, 0]), &[], 9, 9.0);
            }
            assert_eq!(r.course(), after);
        }
        assert!(!r.in_event());
    }

    #[test]
    fn grace_finalizes_when_a_reporter_is_gone() {
        let mut r = majority("lobby-a");
        let id = open(&mut r);
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[1, 0]), &[], 1, 100.0).unwrap();
        assert!(r.tick(2, 105.0).is_empty());
        let v = r.tick(3, 110.5);
        assert_eq!(v.len(), 1);
        assert_eq!(status(&v[0]), 1);
        assert!(!r.in_event());
    }

    #[test]
    fn a_leaver_is_retired_and_placed_last() {
        let mut r = majority("lobby-a");
        let id = open(&mut r);
        // player index 1 (ussid 2) leaves mid-race; ussid 1 finished first
        let v = r.retire(2, 1, 1.0);
        assert_eq!(status(&v[0]), 0);
        let v = r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[0, 1]));
    }

    /// Live 2026-12-14, match 3770564897_1_0_1_ba570: ussid 8 left in the intermission, the request still said 7
    /// players, 6 mapped. All six reported the same full list: in a public lobby final at once (the count is never
    /// waited for), every unlisted slot last. A room cannot tell that seat from a CPU (#45): final at the grace.
    #[test]
    fn a_seat_counted_but_not_mapped_is_not_waited_for() {
        for public in [true, false] {
            let mut r = majority("lobby-a");
            r.rated = public;
            let map = [(0, 3), (1, 6), (3, 9), (5, 10), (6, 11), (7, 12)];
            let req = request(7, &map).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/3/Request/k", &req, &[3, 6, 9, 10, 11, 12], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            let list = [7, 1, 5, 3, 6, 0];
            let mut last = None;
            for (k, u) in [3, 6, 9, 10, 11, 12].into_iter().enumerate() {
                last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&list), &[], k as u64 + 1, k as f64 + 1.0);
            }
            let v = last.unwrap();
            let v = if public {
                v
            } else {
                assert_eq!(status(&v), 0, "a room: the grace");
                r.tick(20, 20.0).remove(0)
            };
            assert_eq!(status(&v), 1, "public {public}");
            assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[7, 1, 5, 3, 6, 0]));
        }
    }

    /// A split-screen seat: one ussid, two race players. Both indices are listed, waited for and placed; when the seat
    /// leaves, both go last.
    #[test]
    fn a_split_screen_seat_has_two_indices() {
        let map = [(0, 1), (1, 2), (2, 2)];
        let mut r = majority("lobby-a");
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &request(3, &map), &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        // index 1 still racing: not complete, even though both seats reported
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[2, 0]), &[], 1, 1.0).unwrap();
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 0);
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0, 1]), &[], 3, 3.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1]));

        let mut r = majority("lobby-a");
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &request(3, &map), &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.retire(2, 1, 1.0);
        let v = r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[0, 1, 2]));
    }

    #[test]
    fn result_ids_differ_per_lobby() {
        let (mut a, mut b) = (majority("a"), majority("b"));
        let f = request(2, &[(0, 1), (1, 2)]);
        let na = a.on_write("docs/@@RefereeRequest/1/Request/k", &f, &[], 0, 0.0).unwrap().doc.name;
        let nb = b.on_write("docs/@@RefereeRequest/1/Request/k", &f, &[], 0, 0.0).unwrap().doc.name;
        assert_ne!(na, nb);
    }

    #[test]
    fn game_180_final_results_count_user_sessions() {
        for on in [false, true] {
            let mut r = majority("lobby-a");
            r.session_count = on;
            let id = open(&mut r);
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[1, 0]), &[], 1, 1.0).unwrap();
            let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[1, 0]), &[], 2, 2.0).unwrap();
            assert_eq!(status(&v), 1);
            assert_eq!(v.doc.fields.get("user_session_count"), on.then_some(&Value::Int(2)), "on = {on}");
            let coefficients = v.doc.fields.get("coefficients").and_then(Value::entries);
            assert_eq!(coefficients.map(|c| c.get("2")), on.then_some(Some(&Value::Double(1.0))), "on = {on}");
        }
    }

    /// A race of three in a public lobby: ussid 10 (index 0) first, 30 (index 2) second, 20 (index 1) retired.
    fn race(store: &Arc<Store>, rated: bool, mode: &str, rating_enabled: bool) -> Fields {
        for (u, user) in [(10, "ua"), (20, "ub"), (30, "uc")] {
            store.note_member(u, user);
        }
        let mut r = majority("lobby-r");
        r.rated = rated;
        r.store = Some(store.clone());
        let req = request(3, &[(0, 10), (1, 20), (2, 30)]).with("mode", Value::str(mode)).with("rating_enabled", Value::Bool(rating_enabled));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[10, 20, 30], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap();
        r.retire(20, 5, 1.0);
        r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0]), &[], 6, 2.0).unwrap();
        let mut v = r.on_write(&format!("{REPORT}{id}/User/30"), &report(&[0, 2]), &[], 7, 3.0).unwrap();
        if mode == "normal" {
            // a race: index 2 is placed once both of the two left list it
            assert_eq!(status(&v), 0);
            v = r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0, 2]), &[], 7, 4.0).unwrap();
        }
        assert_eq!(status(&v), 1);
        // no second change from anything after the verdict
        assert!(r.tick(9, 100.0).is_empty() && r.retire(10, 9, 100.0).is_empty());
        v.doc.fields.get("ratings").and_then(Value::entries).unwrap().clone()
    }

    fn rating(f: &Fields, ussid: &str) -> f64 {
        match f.get(ussid) {
            Some(Value::Double(d)) => *d,
            other => panic!("{ussid}: {other:?}"),
        }
    }

    #[test]
    fn a_rated_race_moves_and_keeps_ratings() {
        let store = Arc::new(Store::memory());
        store.set("uc", "normal", vr::Rating { rating: 1600.0, races: 4, updated: 1 });
        let got = race(&store, true, "normal", true);
        let want = vr::elo(&[(1500.0, 0), (1500.0, 2), (1600.0, 1)]);
        for (ussid, user, w) in [("10", "ua", want[0]), ("20", "ub", want[1]), ("30", "uc", want[2])] {
            assert_eq!(rating(&got, ussid), w, "{ussid}");
            assert_eq!(store.get(user, "normal").rating, w, "{user}");
            assert_eq!(store.get(user, "normal").updated, 7);
        }
        assert!(want[0] > 1500.0 && want[1] < 1500.0, "the winner gains, the one who left loses: {want:?}");
        assert_eq!((store.get("ua", "normal").races, store.get("uc", "normal").races), (1, 5));
        // the next race starts from there
        let again = race(&store, true, "normal", true);
        assert!(rating(&again, "10") > want[0]);
        assert_eq!(store.get("ua", "normal").races, 2);
    }

    #[test]
    fn rooms_and_unrated_matches_change_nothing() {
        for (rated, mode, enabled) in [(false, "normal", true), (true, "normal", false), (true, "battle", true), (true, "survival", true)] {
            let store = Arc::new(Store::memory());
            store.set("uc", mode, vr::Rating { rating: 1600.0, races: 4, updated: 1 });
            let got = race(&store, rated, mode, enabled);
            assert_eq!((rating(&got, "10"), rating(&got, "30")), (vr::START, 1600.0), "{rated} {mode} {enabled}");
            assert_eq!(store.get("ua", mode), vr::Rating::default(), "{rated} {mode} {enabled}");
            assert_eq!(store.get("uc", mode).races, 4);
        }
    }

    /// A rated race of `n` players (ussid 10, 20, ... at index 0, 1, ...), everyone at 1500, each reporting its list.
    fn rated_race(store: &Arc<Store>, reports: &[(u32, &[i64])]) -> (Fields, Vec<i64>) {
        let n = reports.len() as i64;
        let map: Vec<(i64, i64)> = (0..n).map(|i| (i, (i + 1) * 10)).collect();
        for (i, u) in &map {
            store.note_member(*u as u32, &format!("u{i}"));
        }
        let mut r = majority("lobby-t");
        r.rated = true;
        r.store = Some(store.clone());
        let req = request(n, &map).with("mode", Value::str("normal")).with("rating_enabled", Value::Bool(true));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap();
        let mut last = None;
        for (t, (u, list)) in reports.iter().enumerate() {
            last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(list), &[], t as u64 + 1, t as f64 + 1.0);
        }
        let v = last.unwrap();
        assert_eq!(status(&v), 1);
        let order = v.doc.fields.get("result").map(Value::int_list).unwrap();
        (v.doc.fields.get("ratings").and_then(Value::entries).unwrap().clone(), order)
    }

    /// The first to report used to decide: a device that lists itself first, before the others report, is outvoted.
    #[test]
    fn a_device_that_lies_about_the_order_is_outvoted() {
        let store = Arc::new(Store::memory());
        // ussid 30 (index 2) came last, reports itself first, and reports before anyone else
        let (got, order) = rated_race(&store, &[(30, &[2, 0, 1]), (10, &[0, 1, 2]), (20, &[0, 1, 2])]);
        assert_eq!(order, tail(&[0, 1, 2]));
        let want = vr::elo(&[(1500.0, 0), (1500.0, 1), (1500.0, 2)]);
        assert_eq!((rating(&got, "10"), rating(&got, "20"), rating(&got, "30")), (want[0], want[1], want[2]));
        assert!(rating(&got, "30") < 1500.0, "the liar loses VR");
    }

    /// Live 2026-12-14 (match 2202790597): six players at indices {0,1,2,4,5,6} (a hole at 3). Index 6 is the
    /// popcount or above, and a 0..total check dropped it from every report, so the list never completed and the
    /// deadline put it last. It counts now, at the place it finished.
    #[test]
    fn an_index_past_the_player_count_counts() {
        let map: Vec<(i64, i64)> = [0, 1, 2, 4, 5, 6].iter().map(|&i| (i, (i + 1) * 10)).collect();
        let mut r = majority("lobby-g");
        let req = request(6, &map).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let list = [2, 6, 0, 1, 5, 4];
        let mut last = None;
        for (t, (_, u)) in map.iter().enumerate() {
            last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&list), &[], t as u64 + 1, t as f64 + 1.0);
        }
        let v = last.unwrap();
        assert_eq!(status(&v), 1, "complete without the deadline");
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 6, 0, 1, 5, 4, 3]), "the hole 3 last");
        // indices the request does not name: listed where reported (3, a hole: the games skip it; 7), never waited for
        let mut r = majority("lobby-g");
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        // four of six devices list them (a majority places them); the race's deadline ends it
        for (t, u) in [10, 20, 30, 50].into_iter().enumerate() {
            r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[3, 2, 7]), &[], 1, 1.0 + t as f64).unwrap();
        }
        assert!(r.tick(2, 63.5).is_empty());
        let v = r.tick(2, 64.0);
        assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[3, 2, 7]));
    }

    /// An open referee of `n` players (ussid 10, 20, ... at index 0, 1, ...) and its result id.
    fn open_n(n: i64) -> (Referee, String) {
        let map: Vec<(i64, i64)> = (0..n).map(|i| (i, (i + 1) * 10)).collect();
        let mut r = majority("lobby-p");
        let req = request(n, &map).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        (r, id)
    }

    fn result(v: &Verdict) -> Vec<i64> {
        v.doc.fields.get("result").map(Value::int_list).unwrap()
    }

    /// The game keeps the first place a result gives a player, so a place is published only once more than half of
    /// the active players' reports put that player there; one device never fixes places for everyone.
    #[test]
    fn a_place_is_published_once_a_majority_agrees() {
        let (mut r, id) = open_n(4);
        let mut put = |u: u32, l: &[i64], t: u64| r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(l), &[], t, t as f64).unwrap();
        // one device saw 1 ahead of 0, two saw 0 ahead of 1: no majority of four for either yet
        assert_eq!(result(&put(10, &[1, 0], 1)), Vec::<i64>::new());
        assert_eq!(result(&put(20, &[0, 1, 2], 2)), Vec::<i64>::new());
        assert_eq!(result(&put(30, &[0, 1, 2, 3], 3)), Vec::<i64>::new());
        // three of four: 0, 1 and 2 are settled; 3 is listed by two of four, half: no majority yet
        let v = put(40, &[0, 1, 2, 3], 4);
        assert_eq!((status(&v), result(&v)), (0, vec![0, 1, 2]));
        // a third device lists 3: complete, but device 10 is still short of 2 and 3, so the grace decides
        assert_eq!(status(&put(20, &[0, 1, 2, 3], 5)), 0);
        assert!(r.tick(14, 14.9).is_empty());
        let v = r.tick(15, 15.0);
        assert_eq!(status(&v[0]), 1);
        assert_eq!(result(&v[0]), tail(&[0, 1, 2, 3]));
    }

    /// A published place stays while the rest wait for their majority; a leaver shrinks the majority.
    #[test]
    fn published_places_stay_and_a_leaver_shrinks_the_majority() {
        let (mut r, id) = open_n(3);
        let v = r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0]), &[], 1, 1.0).unwrap();
        assert_eq!(result(&v), Vec::<i64>::new());
        let v = r.on_write(&format!("{REPORT}{id}/User/20"), &report(&[0, 1]), &[], 2, 2.0).unwrap();
        assert_eq!(result(&v), vec![0], "two of three list 0; only one lists 1");
        // ussid 30 leaves: the majority of the two left needs both, and only 20 lists 1; once 10 does, the verdict
        // comes with the rest of the consensus, then the leaver
        let v = r.retire(30, 3, 3.0);
        assert_eq!((status(&v[0]), result(&v[0])), (0, vec![0]));
        let v = r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0, 1]), &[], 4, 4.0).unwrap();
        assert_eq!((status(&v), result(&v)), (1, tail(&[0, 1, 2])));
        // the last active player decides alone
        let (mut r, id) = open_n(3);
        r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0]), &[], 1, 1.0).unwrap();
        r.retire(20, 2, 2.0);
        let v = r.retire(30, 3, 3.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[0, 1, 2])));
    }

    /// Two players who disagree: nobody can tell who lies, so it is a tie (equal ratings: nobody moves); never a win.
    #[test]
    fn two_players_who_disagree_tie() {
        let store = Arc::new(Store::memory());
        let (got, order) = rated_race(&store, &[(20, &[1, 0]), (10, &[0, 1])]);
        assert_eq!((rating(&got, "10"), rating(&got, "20")), (vr::START, vr::START));
        // the screen too: by index, not by who reported first
        assert_eq!(order, tail(&[0, 1]));
        // agreeing devices, one still a place short (cumulative lists), agree: final after the grace
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 3);
        for (u, l) in [(10, &[1, 0, 2][..]), (20, &[1, 0]), (30, &[1, 0, 2])] {
            assert_eq!(status(&put(&mut r, &id, u, l, 1.0).unwrap()), 0);
        }
        let v = r.tick(11, 11.0);
        assert_eq!(result(&v[0]), tail(&[1, 0, 2]));
        assert!(rating(&ratings_of(&v[0]), "20") > vr::START);
        // two players, one a place short: 1 is placed (both list it), 0 is one device's word; the race's deadline
        // ends it, 0 after 1 by index
        let (mut r, id) = rated_open(&store, 2);
        put(&mut r, &id, 10, &[1, 0], 1.0).unwrap();
        assert_eq!(status(&put(&mut r, &id, 20, &[1], 2.0).unwrap()), 0);
        assert!(r.tick(61, 61.9).is_empty());
        let v = r.tick(62, 62.0);
        assert_eq!(result(&v[0]), tail(&[1, 0]));
        assert!(rating(&ratings_of(&v[0]), "20") > rating(&ratings_of(&v[0]), "10"));
    }

    /// Live 2026-12-13 (a knockout tour): devices agree on the long prefix, two players out at almost the same moment
    /// are listed either way, and the lists differ in length. The match still rates: the split pair is a tie.
    #[test]
    fn a_split_pair_near_the_end_is_a_tie_and_the_rest_rates() {
        let store = Arc::new(Store::memory());
        // a race (the majority places): half the devices saw 5 out before 11, half the other way
        let a: &[i64] = &[0, 3, 7, 4, 6, 8, 1, 2, 10, 9, 5, 11, 13, 12];
        let b: &[i64] = &[0, 3, 7, 4, 6, 8, 1, 2, 10, 9, 11, 5, 13, 12];
        let ussids: Vec<u32> = (0..14).map(|i| (i + 1) * 10).collect();
        let reports: Vec<(u32, &[i64])> = ussids.iter().enumerate().map(|(k, &u)| (u, if k % 2 == 0 { a } else { b })).collect();
        let (got, order) = rated_race(&store, &reports);
        assert_eq!(&order[..10], &a[..10]);
        assert_eq!(order[12], 13);
        // index 0 won: up; 5 and 11 tie each other
        assert!(rating(&got, "10") > vr::START);
        let (r5, r11) = (rating(&got, "60"), rating(&got, "120"));
        assert!((r5 - r11).abs() < 1e-9, "{r5} {r11}");
    }

    /// Live 2026-12-13, race 225285611 (2.0.7): 14 racers, every device listing only the first few finishers, and six
    /// seats that joined during the race reporting and then leaving. The joiners neither vote nor close the match; the
    /// race's deadline does, 60 s after the order first moved, with the unlisted racers placed last.
    #[test]
    fn late_joiners_are_ignored_and_short_lists_end_at_the_race_deadline() {
        let store = Arc::new(Store::memory());
        let map: Vec<(i64, i64)> = (0..14).map(|i| (i, i + 1)).collect();   // ussids 1..=14 at index 0..=13
        for (i, u) in &map {
            store.note_member(*u as u32, &format!("racer{i}"));
        }
        let mut r = majority("lobby-8a153a60");
        r.rated = true;
        r.store = Some(store.clone());
        let req = request(14, &map).with("mode", Value::str("normal")).with("rating_enabled", Value::Bool(true));
        let members: Vec<u32> = (1..=14).collect();
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let at = |t: f64| (t as u64, t);
        // racers list the first finishers only: eight of 14 (a majority) list 9 and 7, one of them 8 as well
        for u in 1..=8u32 {
            let (now, mono) = at(100.0);
            let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[9, 7]), &[], now, mono).unwrap();
            assert_eq!(status(&v), 0);
        }
        let (now, mono) = at(102.0);
        assert_eq!(status(&r.on_write(&format!("{REPORT}{id}/User/3"), &report(&[9, 7, 8]), &[], now, mono).unwrap()), 0);
        // six joiners (ussids 19..=24, in no ussid_map) report a longer list: ignored, no vote for index 4
        for u in 19..=24u32 {
            let (now, mono) = at(103.0);
            assert!(r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[9, 7, 8, 4]), &[], now, mono).is_none(), "{u}");
        }
        // ...then leave in a burst: nobody of the match is retired, nothing is published, the match stays open
        for u in 19..=24u32 {
            assert!(r.retire(u, 140, 140.0).is_empty(), "{u}");
        }
        assert!(r.in_event());
        // a racer who leaves still retires (index 13, ussid 14)
        let v = r.retire(14, 150, 150.0);
        assert_eq!((v.len(), status(&v[0])), (1, 0));
        // the first racers were placed at 100: open until 160 (the race's deadline)
        assert!(r.tick(159, 159.9).is_empty());
        let v = r.tick(160, 160.0);
        assert_eq!((v.len(), status(&v[0])), (1, 1));
        assert!(!r.in_event());
        let order = v[0].doc.fields.get("result").map(Value::int_list).unwrap();
        assert_eq!(order, tail(&[9, 7, 13]), "placed, the one who left, then the rest by index (8: one device's word)");
        let ratings = v[0].doc.fields.get("ratings").and_then(Value::entries).unwrap();
        assert_eq!(ratings.0.len(), 14, "only the racers are rated: {ratings:?}");
        assert!(ratings.get("19").is_none());
        assert!(rating(ratings, "10") > vr::START, "index 9 won");
        assert!(rating(ratings, "5") < vr::START, "index 4, listed only by joiners, is not placed by them");
        // final: later reports and leavers change nothing
        assert!(r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[9, 7, 8, 0]), &[], 170, 170.0).is_none());
        assert!(r.tick(300, 300.0).is_empty());
    }

    /// The idle clock starts at the first listed player: empty reports at the start never end a match, and every new
    /// finisher pushes the deadline back. Knockout and battle wait longer.
    #[test]
    fn the_idle_deadline_counts_from_the_last_move_of_the_order() {
        // a race: 60 s after its first placed racer (330: two of three list 2), before 350 + 60; the others: 150 s
        // after the last move
        for (mode, deadline) in [("normal", 330.0 + FINAL_SECS_RACE), ("survival", 330.0 + IDLE_SECS_OTHER),
                                 ("battle", 330.0 + IDLE_SECS_OTHER)] {
            let mut r = majority("lobby-i");
            let req = request(3, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str(mode));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[]), &[], 1, 1.0).unwrap();
            assert!(r.tick(200, 200.0).is_empty(), "{mode}: nobody listed yet");
            r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2]), &[], 300, 300.0).unwrap();
            r.on_write(&format!("{REPORT}{id}/User/3"), &report(&[2, 0]), &[], 330, 330.0).unwrap();
            // the same list again moves nothing
            r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0]), &[], 350, 350.0).unwrap();
            assert!(r.tick(329, deadline - 0.5).is_empty(), "{mode}");
            let v = r.tick(700, deadline);
            assert_eq!(status(&v[0]), 1, "{mode}");
            assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1]), "{mode}");
        }
    }

    /// The line of a result published final: counts only, and whether the lists were complete or a deadline ended it.
    #[test]
    fn a_final_result_is_logged_with_its_counts() {
        let mut r = majority("lobby-l");
        // three entries sent, one of them no member of the lobby (dropped)
        let req = request(2, &[(0, 1), (1, 2), (2, 99)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[1, 0]), &[], 1, 1.0).unwrap();
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[1, 0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 1);
        let m = r.matches.values().next().unwrap();
        assert_eq!(m.final_line(), "referee: match k: final (normal), 24 listed, total_player_count 2, mapped 2 of 3 sent, \
                                    2 reporter(s), 0 retired, full list, unmapped placed 0 of 0");
        // a short list ended by the race's deadline: every index below the count listed
        let mut r = majority("lobby-l2");
        let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k2", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[2]), &[], 1, 1.0).unwrap();
        r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2]), &[], 1, 1.0).unwrap();
        assert_eq!(r.tick(61, 61.0).len(), 1);
        let m = r.matches.values().next().unwrap();
        assert!(m.final_line().ends_with("24 listed, total_player_count 24, mapped 3 of 3 sent, 2 reporter(s), 0 retired, deadline, \
                                          unmapped placed 0 of 21"),
                "{}", m.final_line());
    }

    /// The tail of every final: each slot of the game's 24 nobody listed, by index.
    fn tail(listed: &[i64]) -> Vec<i64> {
        let mut want = listed.to_vec();
        want.extend((0..24).filter(|i| !listed.contains(i)));
        want
    }

    /// Live 2026-12-15: the game's `users` and `ussid_map` come from the same table, so a short map has short users
    /// too. A later request maps its writer (a racer of the lobby when the match opened), or another racer once two
    /// writers agree on the pair; that racer is then listed and rated, but never waited for. Never a late joiner, a
    /// moved index, a second index, or one writer's word for another racer.
    #[test]
    fn a_racer_mapped_by_a_later_request_is_listed() {
        let mut r = majority("lobby-m");
        let first = request(4, &[(0, 1), (1, 2)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &first, &[1, 2, 3, 4], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let later = |r: &mut Referee, writer: u32, map: &[(i64, i64)], members: &[u32]| {
            assert!(r.on_write(&format!("docs/@@RefereeRequest/{writer}/Request/k"), &request(4, map), members, 6, 6.0).is_none());
        };
        let now = [1, 2, 3, 4, 9];
        later(&mut r, 9, &[(3, 9)], &now);                     // a late joiner (6 s after the start): not in the roster
        later(&mut r, 2, &[(0, 2), (4, 2)], &now);             // a moved index, a second index
        later(&mut r, 1, &[(3, 4)], &now);                     // one writer's word for racer 4: not yet
        let seats = |r: &Referee| r.matches.values().next().unwrap().seat_of.iter().map(|(&i, &u)| (i, u)).collect::<Vec<_>>();
        assert_eq!(seats(&r), vec![(0, 1), (1, 2)]);
        later(&mut r, 3, &[(0, 1), (1, 2), (2, 3)], &now);     // racer 3's own entry
        later(&mut r, 1, &[(3, 4)], &now);                     // the same writer again: still one word
        assert_eq!(seats(&r), vec![(0, 1), (1, 2), (2, 3)]);
        later(&mut r, 2, &[(3, 4)], &now);                     // a second writer: taken
        assert_eq!(seats(&r), vec![(0, 1), (1, 2), (2, 3), (3, 4)]);
        assert!(!r.matches.values().next().unwrap().final_, "a merge never makes a result final");
        // every racer who wrote the request reports (racer 4 wrote none: listed and rated, not waited for)
        for (u, t) in [(1u32, 10.0), (2, 11.0)] {
            let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[2, 0, 1, 3]), &[], t as u64, t).unwrap();
            assert_eq!(status(&v), 0, "{u}");
        }
        let v = r.on_write(&format!("{REPORT}{id}/User/3"), &report(&[2, 0, 1, 3]), &[], 12, 12.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1, 3]));
        let ratings = v.doc.fields.get("ratings").and_then(Value::entries).unwrap();
        assert!(ratings.get("3").is_some() && ratings.get("4").is_some() && ratings.get("9").is_none());
        // a late report of the joiner: none of the match
        assert!(r.on_write(&format!("{REPORT}{id}/User/9"), &report(&[0]), &[], 14, 14.0).is_none());
    }

    /// An index claimed by a later request for two racers (each claiming it, or two writers for another racer) is
    /// nobody's: no seat, no rating, its holder takes no later seat; it is still listed by the votes.
    #[test]
    fn a_later_seat_claimed_twice_is_unseated() {
        for second in ["own", "vouched"] {
            let mut r = majority("lobby-c");
            let first = request(3, &[(0, 1)]).with("mode", Value::str("normal"));
            r.on_write("docs/@@RefereeRequest/1/Request/k", &first, &[1, 2, 3], 0, 0.0).unwrap();
            let later = |r: &mut Referee, writer: u32, map: &[(i64, i64)]| {
                r.on_write(&format!("docs/@@RefereeRequest/{writer}/Request/k"), &request(3, map), &[1, 2, 3], 1, 1.0);
            };
            later(&mut r, 2, &[(1, 2)]);
            assert_eq!(r.matches.values().next().unwrap().seat_of.get(&1), Some(&2));
            if second == "own" {
                later(&mut r, 3, &[(1, 3)]);
            } else {
                later(&mut r, 1, &[(1, 3)]);
                later(&mut r, 3, &[(1, 3)]);   // its own claim, and the second word
            }
            let m = r.matches.values().next().unwrap();
            assert_eq!(m.seat_of.get(&1), None, "{second}");
            assert!(!m.players.contains(&2), "{second}");
            later(&mut r, 2, &[(2, 2)]);
            assert_eq!(r.matches.values().next().unwrap().seat_of.len(), 1, "{second}: no seat again");
        }
    }

    /// A racer the map leaves out (a CPU, or a seat no request mapped) is listed where the votes put it once a report
    /// names it, without a seat (no rating, no vote). A public lobby never waits for one; a room waits for the grace
    /// at most ([`Match::waits_for_cpus`]).
    #[test]
    fn an_unmapped_reported_racer_is_listed() {
        for public in [true, false] {
            let mut r = majority("lobby-u2");
            r.rated = public;
            let req = request(5, &[(0, 1), (1, 2)]).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            let v = r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[3, 0, 4, 1]), &[], 10, 10.0).unwrap();
            assert_eq!(status(&v), 0);
            let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[3, 0, 4, 1]), &[], 11, 11.0).unwrap();
            let v = if public {
                assert_eq!(status(&v), 1, "both seats listed and reported");
                v
            } else {
                assert_eq!(status(&v), 0, "a room: racer 2 unplaced, the grace");
                assert!(r.tick(20, 20.9).is_empty());
                r.tick(21, 21.0).remove(0)
            };
            assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[3, 0, 4, 1]), "public {public}");
            assert_eq!(v.doc.fields.get("ratings").and_then(Value::entries).unwrap().0.len(), 2);
        }
    }

    /// #45: a room filled with CPUs, its humans first over the line. The seats are placed, but the CPUs still driving
    /// are not: the result waits for the lists that place them, in the order the devices give, never by grid slot; and
    /// for the grace at most.
    #[test]
    fn a_room_race_waits_for_its_cpus() {
        let cpus: Vec<i64> = vec![14, 3, 22, 7, 5, 9, 11, 4, 20, 6, 8, 10, 12, 13, 15, 16, 17, 18, 19, 21, 23];
        let humans = [2, 0, 1];
        for cpus_listed in [true, false] {
            let mut r = majority("room-cpus");
            let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            for u in 1..=3u32 {
                let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&humans), &[], 1, 1.0 + f64::from(u)).unwrap();
                assert_eq!(status(&v), 0, "the humans are placed, no CPU yet");
            }
            let m = r.matches.values().next().unwrap();
            assert!(m.cpus_logged && m.complete_at == Some(3.0));
            if cpus_listed {
                // each device's list goes on with the CPUs in the order they end the race
                let full: Vec<i64> = humans.iter().chain(&cpus).copied().collect();
                let mut last = None;
                for u in 1..=3u32 {
                    last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&full), &[], 5, 5.0 + f64::from(u));
                }
                let v = last.unwrap();
                assert_eq!(status(&v), 1, "every racer placed and reported");
                assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), full);
                assert_eq!(v.doc.fields.get("ratings").and_then(Value::entries).unwrap().0.len(), 3);
                assert!(r.matches.values().next().unwrap().final_line().ends_with("unmapped placed 21 of 21"));
            } else {
                // no device lists them: final at the grace, the CPUs by index as before
                assert!(r.tick(12, 12.9).is_empty());
                let v = r.tick(13, 13.0);
                assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&humans));
            }
        }
    }

    /// Every final lists all 24 slots, public or room: an index left out holds every device whose race-player mask has
    /// it until the game's error, an index that is not one of its racers is harmless.
    #[test]
    fn every_final_lists_all_24() {
        let members: Vec<u32> = (1..=11).collect();
        let map: Vec<(i64, i64)> = (0..11).map(|i| (i, i + 1)).collect();
        for public in [true, false] {
            let mut r = majority("lobby-p");
            r.rated = public;
            let req = request(24, &map[..4]).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            for u in 1..=3u32 {   // three of the four seats: a majority
                r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[2, 0]), &[], 1, 1.0).unwrap();
            }
            assert!(r.tick(60, 60.0).is_empty(), "seats 1 and 3 unlisted");
            let v = r.tick(61, 61.0);
            assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1, 3]), "public {public}");
        }
        // a room of 3 humans: final once they are listed and the grace for its CPUs passed (#45), the CPUs reported in
        // vote order, the rest by index
        let mut r = majority("room-3");
        let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let mut last = None;
        for u in 1..=3u32 {
            last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[5, 1, 0, 9, 2]), &[], 1, 1.0 + f64::from(u));
        }
        assert_eq!(status(&last.unwrap()), 0, "19 CPUs unplaced: the grace");
        let v = r.tick(13, 13.0).remove(0);
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[5, 1, 0, 9, 2]));
        assert_eq!(v.doc.fields.get("ratings").and_then(Value::entries).unwrap().0.len(), 3);
    }

    /// A public match waits only on its seats: a member of the lobby who is not racing, `total_player_count` past
    /// the map, or a full map change nothing; and a battle with a short map ends as soon as its seats reported.
    #[test]
    fn a_public_race_waits_only_on_its_seats() {
        for (mode, total, members, seats) in [("normal", 24, 4u32, 3i64), ("normal", 12, 12, 12), ("battle", 24, 2, 2)] {
            let mut r = majority("lobby-f");
            r.rated = true;
            let map: Vec<(i64, i64)> = (0..seats).map(|i| (i, i + 1)).collect();
            let members: Vec<u32> = (1..=members).collect();
            let req = request(total, &map).with("mode", Value::str(mode));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            let order: Vec<i64> = (0..seats).rev().collect();
            for u in 1..=seats as u32 {
                let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&order), &[], 1, 1.0 + f64::from(u)).unwrap();
                assert_eq!(status(&v), i64::from(u == seats as u32), "{mode} {total} {seats}: {u}");
                if u == seats as u32 {
                    assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&order));
                }
            }
        }
    }

    /// A public race of 11 whose first map has 3 seats: every racer writes the request, so the result waits until 11
    /// are listed and every writer reported, or the race's deadline; a member who is not racing writes nothing and
    /// delays nothing.
    #[test]
    fn a_race_waits_for_every_racer_that_wrote_the_request() {
        for full in [true, false] {
            let mut r = majority("lobby-w");
            r.rated = true;
            let members: Vec<u32> = (1..=12).collect();   // 12 is in the lobby, not racing
            let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            for w in 2..=11u32 {
                assert!(r.on_write(&format!("docs/@@RefereeRequest/{w}/Request/k"), &req, &members, 0, 0.5).is_none());
            }
            // the three seats finish first: 3 listed of 11 racers, still open
            for u in 1..=3u32 {
                let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[0, 1, 2]), &[], 10, 10.0).unwrap();
                assert_eq!(status(&v), 0, "{full}: {u}");
            }
            assert!(r.tick(20, 20.0).is_empty(), "{full}: past the grace, 8 racers unlisted");
            if full {
                let all: Vec<i64> = (0..11).collect();
                for u in 1..=11u32 {
                    let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&all), &[], 30, 30.0).unwrap();
                    assert_eq!(status(&v), i64::from(u == 11), "{full}: {u}");
                    if u == 11 {
                        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&all));
                    }
                }
            } else {
                assert!(r.tick(69, 69.9).is_empty());
                let v = r.tick(70, 70.0);
                assert_eq!(status(&v[0]), 1, "the race's deadline");
            }
        }
    }

    /// A member seated at the race's start whose own request comes within seconds of the first is one of the race.
    #[test]
    fn a_racer_seated_at_the_start_joins_the_roster() {
        let mut r = majority("lobby-s");
        r.rated = true;
        let req = request(24, &[(0, 1), (1, 2)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let own = request(24, &[(0, 1), (1, 2), (2, 3)]);
        assert!(r.on_write("docs/@@RefereeRequest/3/Request/k", &own, &[1, 2, 3], 1, 1.0).is_none());
        let m = r.matches.values().next().unwrap();
        assert_eq!((m.seat_of.len(), m.players.len()), (3, 3));
        for u in 1..=3u32 {
            r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[2, 1, 0]), &[], 2, 2.0);
        }
        let m = r.matches.values().next().unwrap();
        assert!(m.final_ && m.ratings.as_ref().unwrap().contains_key(&3));
    }
    #[test]
    fn consensus_by_pairs() {
        let r = |lists: &[(u32, usize, &[i64])]| {
            consensus(&lists.iter().map(|(u, t, l)| (*u, (*t, l.to_vec()))).collect())
        };
        assert_eq!(r(&[]), (vec![], false));
        assert_eq!(r(&[(1, 0, &[2, 0, 1])]), (vec![2, 0, 1], false));
        // 2 against 1: the majority wins every pair
        assert_eq!(r(&[(1, 0, &[1, 0, 2]), (2, 1, &[0, 1, 2]), (3, 2, &[0, 1, 2])]), (vec![0, 1, 2], true));
        // 1 against 1: a tie, by race-player index whoever reported first
        assert_eq!(r(&[(1, 0, &[1, 0]), (2, 1, &[0, 1])]), (vec![0, 1], true));
        assert_eq!(r(&[(1, 1, &[1, 0]), (2, 0, &[0, 1])]), (vec![0, 1], true));
        // one inserted earlier on one device (live): everyone else keeps the agreed order around it
        let (order, _) = r(&[(1, 0, &[0, 3, 7, 1, 4, 6, 10]), (2, 1, &[0, 3, 7, 11, 1, 4, 6, 10, 2, 5])]);
        assert_eq!(&order[..3], &[0, 3, 7]);
        assert_eq!(&order[order.len() - 2..], &[2, 5]);
    }

    /// A rated public race of `n` (ussid 10, 20, ... at index 0, 1, ...), everyone at 1500, opened at 0.
    fn rated_open(store: &Arc<Store>, n: i64) -> (Referee, String) {
        let map: Vec<(i64, i64)> = (0..n).map(|i| (i, (i + 1) * 10)).collect();
        for (i, u) in &map {
            store.note_member(*u as u32, &format!("u{i}"));
        }
        let mut r = majority("lobby-x");
        r.rated = true;
        r.store = Some(store.clone());
        let req = request(n, &map).with("mode", Value::str("normal")).with("rating_enabled", Value::Bool(true));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        (r, id.rsplit('/').next().unwrap().to_owned())
    }

    fn put(r: &mut Referee, id: &str, u: u32, list: &[i64], t: f64) -> Option<Verdict> {
        r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(list), &[], t as u64, t)
    }

    fn ratings_of(v: &Verdict) -> Fields {
        v.doc.fields.get("ratings").and_then(Value::entries).unwrap().clone()
    }

    /// The runtime's finish key (2026-12-30): one device lists every racer at once while the others still race. Its
    /// list places nobody: no verdict, no grace, no race deadline from it, no place; the honest lists then decide.
    #[test]
    fn one_device_alone_never_closes_a_race() {
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 6);
        for u in [10, 20, 30, 40, 50] {
            put(&mut r, &id, u, &[], 5.0).unwrap();   // racing: nothing seen yet
        }
        let v = put(&mut r, &id, 60, &[5, 0, 1, 2, 3, 4], 10.0).unwrap();
        assert_eq!((status(&v), result(&v)), (0, vec![]), "every racer listed and reported, by one device");
        assert!(r.tick(21, 21.0).is_empty(), "no grace from one list");
        assert!(r.tick(71, 71.0).is_empty(), "no race deadline from one list");
        assert!(r.matches.values().next().unwrap().old_final_at.is_some(), "the old rules would have closed it at 10");
        // the others finish: once three more list everyone (four of six) it is complete; the verdict comes when the last
        // two devices have every racer too (else after the grace), the honest order, 5 last
        let honest = [0, 1, 2, 3, 4, 5];
        let mut fin = None;
        for (k, u) in [10, 20, 30, 40, 50].into_iter().enumerate() {
            let v = put(&mut r, &id, u, &honest, 150.0 + k as f64).unwrap();
            if status(&v) == 1 {
                fin = Some((k, v));
                break;
            }
        }
        let (k, v) = fin.expect("final");
        assert_eq!((k, result(&v)), (4, tail(&honest)));
        let got = ratings_of(&v);
        assert!(rating(&got, "60") < vr::START && rating(&got, "10") > vr::START, "{got:?}");
    }

    /// Two devices of six that agree on a made-up order: no majority, nothing placed, no VR (not even between unequal
    /// ratings); the race ends at the absolute deadline with everyone by index.
    #[test]
    fn two_colluders_of_six_place_nobody() {
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 6);
        store.set("u0", "normal", vr::Rating { rating: 1800.0, races: 9, updated: 1 });
        store.set("u5", "normal", vr::Rating { rating: 1200.0, races: 9, updated: 1 });
        for u in [10, 20, 30, 40] {
            put(&mut r, &id, u, &[], 5.0).unwrap();
        }
        for u in [50, 60] {
            assert_eq!(status(&put(&mut r, &id, u, &[5, 4, 0, 1, 2, 3], 10.0).unwrap()), 0);
        }
        assert!(r.tick(21, 21.0).is_empty() && r.tick(71, 71.0).is_empty() && r.tick(479, 479.9).is_empty());
        let v = r.tick(480, ABSOLUTE_SECS_RACE);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[])), "nobody placed: everyone by index");
        let got = ratings_of(&v[0]);
        assert_eq!((rating(&got, "10"), rating(&got, "50"), rating(&got, "60")), (1800.0, vr::START, 1200.0), "nobody placed: no VR");
        assert_eq!((store.get("u0", "normal").races, store.get("u5", "normal").races), (9, 9));
    }

    /// One device of three or four reports, the others stay quiet: nobody placed, logged at the old deadline and after
    /// 90 s, final at the absolute deadline by index, no VR.
    #[test]
    fn one_reporting_device_of_three_or_four_waits_for_the_absolute_deadline() {
        for n in [3, 4] {
            let store = Arc::new(Store::memory());
            let (mut r, id) = rated_open(&store, n);
            let all: Vec<i64> = (0..n).rev().collect();
            assert_eq!(status(&put(&mut r, &id, 10, &all, 10.0).unwrap()), 0, "{n}");
            assert!(r.tick(70, 70.0).is_empty(), "{n}");
            assert!(r.matches.values().next().unwrap().unplaced_logged, "{n}: 60 s since the first listing, nobody placed");
            assert!(r.tick(100, 100.0).is_empty() && r.matches.values().next().unwrap().quiet_logged, "{n}");
            assert!(r.tick(479, 479.9).is_empty(), "{n}");
            let v = r.tick(480, 480.0);
            assert_eq!(result(&v[0]), tail(&[]), "{n}");
            assert_eq!(rating(&ratings_of(&v[0]), "10"), vr::START, "{n}");
        }
    }

    /// The absolute deadline ends only a race nobody was placed in: a slow race placed late has its own deadline.
    #[test]
    fn a_long_race_placed_late_is_not_cut_at_the_absolute_deadline() {
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 3);
        for u in [10, 20] {
            put(&mut r, &id, u, &[2], 450.0).unwrap();
        }
        assert!(r.tick(480, 480.0).is_empty() && r.tick(509, 509.9).is_empty());
        let v = r.tick(510, 510.0);
        assert_eq!(result(&v[0]), tail(&[2]));
    }

    /// A first request that maps only its writer makes it the whole majority: on the server nothing is placed in the
    /// race's first [`EARLY_SECS`], and the others' requests make them players meanwhile.
    #[test]
    fn a_first_writer_alone_places_nobody_in_the_early_seconds() {
        let mut r = majority("lobby-e");
        r.early_secs = EARLY_SECS;
        let req = |map: &[(i64, i64)]| request(3, map).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req(&[(0, 1)]), &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let v = put(&mut r, &id, 1, &[0, 1, 2], 1.0).unwrap();
        assert_eq!((status(&v), result(&v)), (0, vec![]), "early: nothing placed, nothing final");
        for w in [2u32, 3] {
            r.on_write(&format!("docs/@@RefereeRequest/{w}/Request/k"), &req(&[(i64::from(w) - 1, i64::from(w))]), &[1, 2, 3], 1, 1.5);
        }
        assert!(r.tick(31, 31.0).is_empty() && r.tick(100, 100.0).is_empty(), "one list of three players places nobody");
        assert!(r.in_event());
    }

    /// [`Mode::Shadow`] (the server's default) closes races as before; [`Mode::parse`] reads the setting.
    #[test]
    fn shadow_mode_closes_races_as_before() {
        let mut r = majority("lobby-s");
        r.mode = Mode::Shadow;
        let req = request(2, &[(0, 1), (1, 2)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        put(&mut r, &id, 2, &[], 1.0).unwrap();
        let v = put(&mut r, &id, 1, &[0, 1], 2.0).unwrap();
        assert_eq!((status(&v), result(&v)), (1, tail(&[0, 1])), "one complete list closes it, as before");
        assert_eq!(Mode::parse(None), Mode::Shadow);
        assert_eq!(Mode::parse(Some("majority")), Mode::Majority);
        assert_eq!(Mode::parse(Some(" old ")), Mode::Old);
        assert_eq!(Mode::parse(Some("enforce")), Mode::Shadow);
        assert_eq!(Mode::parse(Some("Majority")), Mode::Majority, "any case");
        assert_eq!(Mode::parse(Some("OLD")), Mode::Old);
        assert_eq!((Mode::known(Some("enforce")), Mode::known(Some(" Shadow")), Mode::known(None)), (None, Some(Mode::Shadow), Some(Mode::Shadow)));
    }

    /// Shadow (the default) counts the races majority placing would leave unplaced: the line comes at the old
    /// deadline from the first listing, the same tick that closes the race as before.
    #[test]
    fn shadow_logs_a_race_a_majority_placed_nobody_in() {
        let mut r = Referee::new("lobby-q");
        assert_eq!((r.mode, r.early_secs), (Mode::Shadow, 0.0));
        let req = request(3, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        put(&mut r, &id, 1, &[2], 1.0).unwrap();
        assert!(r.tick(60, 60.9).is_empty());
        let v = r.tick(61, 61.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[2])), "closed as before: one device's list");
        let m = r.matches.values().next().unwrap();
        assert!(m.unplaced_logged && m.placed_by_majority().is_empty());
    }

    /// Kept: three honest devices of four list everyone and the fourth stays quiet: final after the grace. And when
    /// every other racer left, the last one decides alone, as before.
    #[test]
    fn a_majority_still_closes_after_the_grace_and_leavers_still_shrink_it() {
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 4);
        for u in [10, 20, 30] {
            assert_eq!(status(&put(&mut r, &id, u, &[2, 0, 1, 3], 10.0).unwrap()), 0);
        }
        assert!(r.tick(19, 19.9).is_empty());
        let v = r.tick(20, 20.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[2, 0, 1, 3])));
        assert!(rating(&ratings_of(&v[0]), "30") > vr::START);

        let (mut r, id) = rated_open(&store, 3);
        r.retire(20, 1, 1.0);
        r.retire(30, 2, 2.0);
        let v = put(&mut r, &id, 10, &[0], 5.0).unwrap();
        assert_eq!((status(&v), result(&v)), (1, tail(&[0, 1, 2])));
    }

    /// The price of a quiet device: a race of two whose other device never reports places nobody, so it waits for the
    /// absolute deadline (or that device's leave); the log counts such races once the lists stood 90 s.
    #[test]
    fn a_race_of_two_with_a_quiet_device_waits_for_the_absolute_deadline() {
        let store = Arc::new(Store::memory());
        let (mut r, id) = rated_open(&store, 2);
        assert_eq!(status(&put(&mut r, &id, 10, &[0, 1], 10.0).unwrap()), 0);
        assert!(r.tick(20, 20.0).is_empty() && r.tick(70, 70.0).is_empty());
        assert!(r.tick(100, 100.0).is_empty());
        assert!(r.matches.values().next().unwrap().quiet_logged, "logged once the lists stood 90 s");
        assert!(r.tick(479, 479.9).is_empty());
        let v = r.tick(480, 480.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[])));
        assert_eq!(rating(&ratings_of(&v[0]), "10"), vr::START, "one device moves no VR");
        // its leave instead: the one left decides alone, at once
        let (mut r, id) = rated_open(&store, 2);
        put(&mut r, &id, 10, &[0, 1], 10.0).unwrap();
        let v = r.retire(20, 30, 30.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[0, 1])));
    }

    /// Battle and knockout (not rated) keep the order of every report: one device's complete list still ends one
    /// after the grace, as before.
    #[test]
    fn battle_and_knockout_keep_every_reports_order() {
        for mode in ["battle", "survival"] {
            let mut r = majority("lobby-b");
            let req = request(3, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str(mode));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            put(&mut r, &id, 1, &[2, 0, 1], 1.0).unwrap();
            let v = r.tick(11, 11.0);
            assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[2, 0, 1])), "{mode}");
        }
    }

    #[test]
    fn unknown_players_keep_their_rating() {
        let store = Arc::new(Store::memory());
        let mut r = majority("lobby-u");
        r.rated = true;
        r.store = Some(store.clone());
        store.note_member(1, "known");
        // ussid 2 never wrote (no user), so only one player is known: nothing changes
        let req = request(2, &[(0, 1), (1, 2)]).with("mode", Value::str("normal")).with("rating_enabled", Value::Bool(true));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap();
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[0, 1]), &[], 1, 1.0).unwrap();
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[0, 1]), &[], 2, 2.0).unwrap();
        let got = v.doc.fields.get("ratings").and_then(Value::entries).unwrap();
        assert_eq!((rating(got, "1"), rating(got, "2")), (vr::START, vr::START));
        assert_eq!(store.get("known", "normal"), vr::Rating::default());
    }

    /// A knockout request of section `s` of tour `x` (two racers, 22 CPUs: 24 counted), as a 1.8.0 room writes it.
    fn surv(x: &str, s: u32) -> (String, Fields) {
        let req = Fields::new()
            .with("users", Value::List(vec![Value::Int(1), Value::Int(2)]))
            .with("ussid_map", Value::Map(Fields::new().with("0", Value::Int(1)).with("1", Value::Int(2))))
            .with("mode", Value::str("survival"))
            .with("option", Value::Map(Fields::new().with("total_player_count", Value::Int(24))));
        (format!("Surv_3584779936_1_0_{s}_{x}"), req)
    }

    /// `writer`'s requests for sections `sections` of tour `x`: the results it opened (status 0 each), by section.
    fn write_tour(r: &mut Referee, writer: u32, x: &str, sections: std::ops::RangeInclusive<u32>, mono: f64) -> Vec<(u32, Verdict)> {
        sections
            .filter_map(|s| {
                let (key, req) = surv(x, s);
                r.on_write(&format!("{REQUEST}{writer}/Request/{key}"), &req, &[1, 2, 3, 4], mono as u64, mono).map(|v| (s, v))
            })
            .collect()
    }

    fn uuid_of(v: &Verdict) -> String {
        v.doc.name.rsplit('/').next().unwrap().to_owned()
    }

    /// A final result the 1.8.0 reader takes: every slot listed once, a rating per player, its session fields.
    fn well_formed_final(v: &Verdict) {
        assert_eq!(status(v), 1, "{}", v.doc.name);
        let mut listed = v.doc.fields.get("result").map(Value::int_list).unwrap();
        listed.sort_unstable();
        assert_eq!(listed, (0..24).collect::<Vec<i64>>());
        let ratings = v.doc.fields.get("ratings").and_then(Value::entries).unwrap();
        assert!(ratings.get("1").is_some() && ratings.get("2").is_some());
        assert_eq!(v.doc.fields.get("user_session_count"), Some(&Value::Int(2)));
        assert!(v.doc.fields.get("coefficients").and_then(Value::entries).is_some_and(|c| c.get("1").is_some()));
    }

    #[test]
    fn a_key_names_its_tour_without_the_section() {
        assert_eq!(tour_of("Surv_3584779936_1_0_4_6696e"), "Surv_3584779936_1_0_6696e");
        assert_eq!(tour_of("Surv_3584779936_1_0_1_6696e"), tour_of("Surv_3584779936_1_0_6_6696e"));
        assert_ne!(tour_of("Surv_3584779936_1_0_1_6696e"), tour_of("Surv_3584779936_1_0_1_23ece"));
        assert_eq!(tour_of("226602232_1_0_1_bdd82"), "226602232_1_0_bdd82");
        assert_eq!(tour_of("k1"), "k1");
    }

    /// Live 2026-12-30, room 0b1f5d24: tour 1 played to its end, tour 2 left after a minute with its six sections open,
    /// then tour 3: only two of its six opened (the cap of 8), and both devices failed 36 s later (0x606314c9). Every
    /// section of tour 3 opens now, and tour 2's close once both racers wrote tour 3.
    #[test]
    fn a_tour_left_early_never_keeps_the_next_from_opening() {
        let mut r = Referee::new("room-0b1f5d24");
        r.session_count = true;
        // tour 1: both write all six, both report every section complete
        let t1 = write_tour(&mut r, 1, "817ae", 1..=6, 0.0);
        assert!(write_tour(&mut r, 2, "817ae", 1..=6, 0.5).is_empty(), "opened once");
        let all: Vec<i64> = (0..24).collect();
        for (k, (_, v)) in t1.iter().enumerate() {
            let id = uuid_of(v);
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&all), &[], 0, 10.0 + k as f64).unwrap();
            let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&all), &[], 0, 10.5 + k as f64).unwrap();
            assert_eq!(status(&v), 1);
        }
        assert!(!r.in_event());
        // tour 2: six open, a few eliminations reported, then everyone back to the menu
        let t2 = write_tour(&mut r, 1, "6696e", 1..=6, 100.0);
        assert_eq!(t2.len(), 6);
        assert!(write_tour(&mut r, 2, "6696e", 1..=6, 100.5).is_empty());
        let id = uuid_of(&t2[0].1);
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[23, 22]), &[], 0, 130.0).unwrap();
        r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[23]), &[], 0, 131.0).unwrap();
        assert!(r.tick(150, 150.0).is_empty(), "tour 2 is still open");
        // tour 3: the first racer's six requests open all six (status 0), tour 2 still open (one of two moved on)
        let t3 = write_tour(&mut r, 1, "23ece", 1..=6, 173.0);
        assert_eq!(t3.iter().map(|(s, _)| *s).collect::<Vec<_>>(), vec![1, 2, 3, 4, 5, 6]);
        for (_, v) in &t3 {
            assert!(v.opened);
            assert_eq!((status(v), v.doc.fields.get("result")), (0, Some(&Value::List(vec![]))));
        }
        assert!(r.tick(173, 173.2).is_empty());
        // the second racer's: tour 2 closes at the next tick, every section a well-formed final; tour 3 stays open
        assert!(write_tour(&mut r, 2, "23ece", 1..=6, 173.5).is_empty());
        let closed = r.tick(174, 174.0);
        assert_eq!(closed.len(), 6);
        let t2_ids: HashSet<String> = t2.iter().map(|(_, v)| uuid_of(v)).collect();
        for v in &closed {
            assert!(t2_ids.contains(&uuid_of(v)), "only tour 2 closes");
            well_formed_final(v);
        }
        assert!(r.in_event());
        let open: Vec<&Match> = r.matches.values().filter(|m| !m.final_).collect();
        assert_eq!(open.len(), 6);
        assert!(open.iter().all(|m| m.tour == tour_of("Surv_3584779936_1_0_1_23ece")));
    }

    /// Live 2026-12-30, room 4728d678: tour 1's first three sections final, the last three never played; tour 2 opened
    /// five of six. All six open now, with only one racer writing (the other never did in that room).
    #[test]
    fn sections_nobody_played_never_block_the_next_tour() {
        let mut r = Referee::new("room-4728d678");
        r.session_count = true;
        let t1 = write_tour(&mut r, 2, "cb3c3", 1..=6, 0.0);
        write_tour(&mut r, 1, "cb3c3", 1..=6, 0.4);
        let all: Vec<i64> = (0..24).collect();
        for (k, (_, v)) in t1.iter().take(3).enumerate() {
            let id = uuid_of(v);
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&all), &[], 0, 100.0 * (k + 1) as f64).unwrap();
            let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&all), &[], 0, 100.0 * (k + 1) as f64 + 1.0).unwrap();
            assert_eq!(status(&v), 1);
        }
        let t2 = write_tour(&mut r, 2, "bd576", 1..=6, 397.0);
        assert_eq!(t2.len(), 6);
        assert!(t2.iter().all(|(_, v)| v.opened && status(v) == 0));
        // one racer of two moved on: tour 1's sections stay open (one device never closes what others may play)
        assert!(r.tick(398, 398.0).is_empty());
        // the room empties: everything still open is final and well-formed, as live
        let mut finals = r.retire(1, 440, 440.0);
        finals.extend(r.retire(2, 440, 440.0));
        let last: HashMap<String, Verdict> = finals.into_iter().map(|v| (uuid_of(&v), v)).collect();
        assert_eq!(last.len(), 9);
        last.values().for_each(well_formed_final);
    }

    fn open_of(r: &Referee, x: &str) -> usize {
        let t = tour_of(&format!("Surv_3584779936_1_0_1_{x}"));
        r.matches.values().filter(|m| m.tour == t && !m.final_ && m.superseded.is_none()).count()
    }

    /// The first writers of a match are alone among its writers for a second: a fake key of another tour then must not
    /// close it, not even two colluders of three racers; nor one device once everyone wrote.
    #[test]
    fn the_first_writers_never_close_a_fresh_match() {
        let mut r = Referee::new("lobby-first");
        write_tour(&mut r, 1, "kkkkk", 1..=1, 0.0);
        write_tour(&mut r, 2, "kkkkk", 1..=1, 0.2);
        write_tour(&mut r, 1, "fake1", 1..=1, 0.5);
        write_tour(&mut r, 2, "fake1", 1..=1, 0.5);
        write_tour(&mut r, 3, "kkkkk", 1..=1, 0.6);
        assert!(r.tick(1, 1.0).is_empty());
        write_tour(&mut r, 1, "fake2", 1..=1, 31.0);
        assert!(r.tick(32, 32.0).is_empty());
        assert_eq!(open_of(&r, "kkkkk"), 1);
        // by design, two racers of three moving on later is a majority: the match closes
        write_tour(&mut r, 2, "fake2", 1..=1, 31.5);
        assert_eq!(r.tick(33, 33.0).len(), 2, "the match and the first fake");
        assert_eq!(open_of(&r, "kkkkk"), 0);
    }

    /// A member who writes old keys late, to hold them open, counts for nothing: the room's one writer still rolls its
    /// own stale sections, and a late writer is no racer for a newer tour's majority either.
    #[test]
    fn a_late_writer_holds_nothing_open() {
        let mut r = Referee::new("room-late");
        for (k, x) in ["t0000", "t1111"].iter().enumerate() {
            write_tour(&mut r, 2, x, 1..=6, 40.0 * k as f64);
        }
        // member 3 writes every open key a minute on
        write_tour(&mut r, 3, "t0000", 1..=6, 100.0);
        write_tour(&mut r, 3, "t1111", 1..=6, 100.0);
        let mut opened = 0;
        for (k, x) in ["t2222", "t3333"].iter().enumerate() {
            opened += write_tour(&mut r, 2, x, 1..=6, 110.0 + 40.0 * k as f64).len();
        }
        assert_eq!(opened, 12, "every section of both tours opened");
        assert_eq!(open_of(&r, "t3333"), 6);
    }

    /// A writer who leaves without a map entry is no longer waited for, and never counted among the retired players.
    #[test]
    fn a_writer_without_a_seat_who_leaves_is_not_a_retired_player() {
        let mut r = Referee::new("room-left");
        write_tour(&mut r, 1, "aaaaa", 1..=1, 0.0);
        write_tour(&mut r, 3, "aaaaa", 1..=1, 0.5);
        r.retire(3, 1, 1.0);
        let m = r.matches.values().next().unwrap();
        assert!(m.retired.is_empty() && m.left.contains(&3));
        assert_eq!(m.writers_here().copied().collect::<Vec<_>>(), vec![1]);
    }

    /// A room where one racer writes every request (room 4728d678's pattern) and leaves tour after tour early: past its
    /// cap its own oldest sections make room, so every section of every tour opens.
    #[test]
    fn tours_left_early_by_one_writer_always_open() {
        let mut r = Referee::new("room-one-writer");
        r.session_count = true;
        let mut opened = 0;
        let mut closed = Vec::new();
        for (k, x) in ["t0000", "t1111", "t2222", "t3333", "t4444"].iter().enumerate() {
            let mono = 40.0 * k as f64;
            let v = write_tour(&mut r, 2, x, 1..=6, mono);
            assert!(v.iter().all(|(_, v)| v.opened && status(v) == 0));
            opened += v.len();
            closed.extend(r.tick(mono as u64 + 1, mono + 1.0));
        }
        assert_eq!(opened, 30);
        assert_eq!(r.open_matches().count(), MAX_OPEN_PER_WRITER);
        assert_eq!(closed.len(), 30 - MAX_OPEN_PER_WRITER);
        closed.iter().for_each(well_formed_final);
        assert_eq!(open_of(&r, "t4444"), 6);
    }

    /// One device floods keys, of one tour or many: it meets its own cap, never takes another player's match (here a
    /// tour one racer wrote), and blocks nobody else; once its own are old it churns only those.
    #[test]
    fn a_flood_takes_nothing_from_anyone_else() {
        let mut r = Referee::new("lobby-flood");
        write_tour(&mut r, 3, "plyed", 1..=6, 0.0);
        let one: usize = (1..=20).map(|s| write_tour(&mut r, 1, "fffff", s..=s, 40.0).len()).sum();
        assert_eq!(one, MAX_OPEN_PER_WRITER, "its own cap, then refused: its own are too new to close");
        let many: usize = (0..10).map(|k| write_tour(&mut r, 1, &format!("g{k}"), 1..=1, 40.0).len()).sum();
        assert_eq!(many, 0);
        assert!(r.tick(41, 41.0).is_empty());
        // another member's tour still opens whole
        assert_eq!(write_tour(&mut r, 4, "honst", 1..=6, 50.0).len(), 6);
        // later the flood churns its own oldest, one per write
        assert_eq!(write_tour(&mut r, 1, "g99", 1..=1, 100.0).len(), 1);
        assert_eq!(r.tick(101, 101.0).len(), 1);
        assert_eq!((open_of(&r, "plyed"), open_of(&r, "honst"), open_of(&r, "fffff")), (6, 6, MAX_OPEN_PER_WRITER - 1));
    }

    /// Two colluders back each other's fake keys (never closable: two racers wrote them). Each still meets its own cap,
    /// and the honest players' tour opens whole.
    #[test]
    fn colluders_never_block_the_lobby() {
        let mut r = Referee::new("lobby-collude");
        for s in 1..=20 {
            write_tour(&mut r, 1, "xxxxx", s..=s, 0.0);
            write_tour(&mut r, 2, "xxxxx", s..=s, 0.0);
            write_tour(&mut r, 2, "yyyyy", s..=s, 0.0);
            write_tour(&mut r, 1, "yyyyy", s..=s, 0.0);
        }
        assert_eq!((open_of(&r, "xxxxx"), open_of(&r, "yyyyy")), (MAX_OPEN_PER_WRITER, MAX_OPEN_PER_WRITER));
        assert_eq!(write_tour(&mut r, 3, "honst", 1..=6, 5.0).len(), 6);
        write_tour(&mut r, 4, "honst", 1..=6, 5.5);
        assert_eq!(open_of(&r, "honst"), 6);
    }


    /// Only forward: a late request of an older tour closes nothing opened after it.
    #[test]
    fn a_late_request_of_an_older_tour_closes_nothing_newer() {
        let mut r = Referee::new("room-forward");
        let a = write_tour(&mut r, 1, "aaaaa", 1..=6, 0.0);
        write_tour(&mut r, 2, "aaaaa", 1..=6, 0.5);
        write_tour(&mut r, 1, "bbbbb", 1..=6, 40.0);
        write_tour(&mut r, 2, "bbbbb", 1..=6, 40.5);
        assert_eq!(r.tick(41, 41.0).len(), 6, "tour a closed by tour b");
        // late requests of tour a: one answered before, one of a section never opened
        assert!(write_tour(&mut r, 2, "aaaaa", 6..=6, 80.0).is_empty());
        assert_eq!(write_tour(&mut r, 2, "aaaaa", 7..=7, 80.0).len(), 1);
        write_tour(&mut r, 1, "aaaaa", 7..=7, 80.5);
        assert!(r.tick(81, 81.0).is_empty());
        assert_eq!(open_of(&r, "bbbbb"), 6);
        assert_eq!(a.len(), 6);
    }

    /// `writer`'s request for section 1 of tour `x`, with the lobby's `members`: whether it opened a match.
    fn write_one(r: &mut Referee, writer: u32, x: &str, members: &[u32], mono: f64) -> bool {
        let (key, req) = surv(x, 1);
        r.on_write(&format!("{REQUEST}{writer}/Request/{key}"), &req, members, mono as u64, mono).is_some()
    }

    /// The floor of two counts the roster still in the lobby: a room of two whose silent second device stays keeps the
    /// match open when the one writer moves on (one device never closes what another may play), and closes it once that
    /// device left the room (the long tail it used to leave open for good).
    #[test]
    fn a_match_of_two_is_closed_by_the_one_who_stayed() {
        for stays in [true, false] {
            let mut r = Referee::new("room-floor");
            r.session_count = true;
            assert!(write_one(&mut r, 1, "aaaaa", &[1, 2], 0.0));
            let members: &[u32] = if stays {
                &[1, 2]
            } else {
                r.retire(2, 10, 10.0);
                &[1]
            };
            assert!(write_one(&mut r, 1, "bbbbb", members, 40.0));
            let closed = r.tick(41, 41.0);
            assert_eq!((closed.len(), open_of(&r, "aaaaa")), if stays { (0, 1) } else { (1, 0) }, "stays: {stays}");
            closed.iter().for_each(well_formed_final);
        }
    }

    /// The lobby cap's long tail: a match whose opener left and whose one racer still here plays a newer tour is
    /// closable at the cap, though that racer is still in the lobby (a newer tour's majority never closes it: one of a
    /// roster of many). A match whose racer still here wrote nothing newer is not: the next request is refused instead,
    /// and that refusal closes nothing.
    #[test]
    fn the_lobby_cap_closes_a_match_its_racers_moved_on_from() {
        let mut r = Referee::new("lobby-tail");
        r.session_count = true;
        let all: Vec<u32> = (1..=30).collect();
        assert!(write_one(&mut r, 1, "mmmmm", &all, 0.0));
        assert!(!write_one(&mut r, 2, "mmmmm", &all, 0.5));
        assert!(write_one(&mut r, 1, "nnnnn", &all, 0.0));
        assert!(!write_one(&mut r, 28, "nnnnn", &all, 0.5));
        r.retire(1, 10, 10.0);
        let here: Vec<u32> = (2..=30).collect();
        // member 2 plays on: a newer tour, which closes nothing (one of the match's 29 still here)
        assert!(write_one(&mut r, 2, "ppppp", &here, 40.0));
        assert!(r.tick(41, 41.0).is_empty());
        let mut opened = 0;
        for w in 3..=27u32 {
            for k in 0..MAX_OPEN_PER_WRITER {
                opened += usize::from(write_one(&mut r, w, &format!("f{w}x{k}"), &here, 50.0));
            }
        }
        assert_eq!(opened, MAX_OPEN_MATCHES - 3 + 1, "the cap reached, one more by closing the match moved on from");
        assert_eq!((open_of(&r, "mmmmm"), open_of(&r, "nnnnn"), open_of(&r, "ppppp")), (0, 1, 1));
        assert_eq!(r.open_matches().count(), MAX_OPEN_MATCHES);
        let closed = r.tick(51, 51.0);
        assert_eq!(closed.len(), 1);
        well_formed_final(&closed[0]);
    }

    /// A public lobby's mode fixes its matches' scope: a first writer that names its race a battle (where every
    /// listed racer counts) changes nothing.
    #[test]
    fn a_public_lobby_fixes_the_mode_whatever_the_first_writer_says() {
        let mut r = majority("lobby-normal");
        r.lobby_scope = scope_of_lobby("Normal24");
        let req = request(3, &[(0, 1), (1, 2), (2, 3)]);   // says "battle"
        r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap();
        let m = r.matches.values().next().unwrap();
        assert_eq!((m.scope, m.is_race()), (Some("normal"), true));
        assert_eq!((scope_of_lobby("Battle24"), scope_of_lobby("Survival24"), scope_of_lobby("Private24")),
                   (Some("battle"), Some("survival"), None));
    }

    /// In a room (no lobby scope) the in-time writers decide: one first writer's "battle" against two "normal" is a
    /// race; a writer past [`SETTLED_SECS`] has no vote; a writer votes once.
    #[test]
    fn a_room_goes_by_what_most_in_time_writers_say() {
        let mut r = majority("room-mode");
        let req = |mode: &str| request(3, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str(mode));
        r.on_write("docs/@@RefereeRequest/1/Request/k", &req("battle"), &[1, 2, 3, 4], 0, 0.0).unwrap();
        let scope = |r: &Referee| r.matches.values().next().unwrap().scope;
        assert_eq!(scope(&r), Some("battle"), "the first writer alone");
        r.on_write("docs/@@RefereeRequest/2/Request/k", &req("normal"), &[1, 2, 3, 4], 0, 0.5);
        assert_eq!(scope(&r), Some("normal"), "a tie goes to normal");
        r.on_write("docs/@@RefereeRequest/1/Request/k", &req("battle"), &[1, 2, 3, 4], 0, 0.6);
        assert_eq!(scope(&r), Some("normal"), "one vote a writer");
        r.on_write("docs/@@RefereeRequest/4/Request/k", &req("battle"), &[1, 2, 3, 4], 40, 40.0);
        assert_eq!(scope(&r), Some("normal"), "too late to vote");
        r.on_write("docs/@@RefereeRequest/3/Request/k", &req("battle"), &[1, 2, 3, 4], 1, 1.0);
        assert_eq!(scope(&r), Some("battle"), "two of three in-time writers");
    }

    /// A member's refusals: one line a minute, the count of the rest on the next; other members have their own.
    #[test]
    fn refusals_are_logged_once_a_minute_a_member() {
        let mut r = Referee::new("lobby-log");
        let mut lines = 0;
        for t in [0.0, 1.0, 2.0, 59.0] {
            r.log_refusal(Some(7), t, || { lines += 1; String::new() });
        }
        assert_eq!((lines, r.refusals[&Some(7)]), (1, (0.0, 3)));
        r.log_refusal(Some(8), 3.0, || { lines += 1; String::new() });
        r.log_refusal(Some(7), 60.0, || { lines += 1; String::new() });
        assert_eq!((lines, r.refusals[&Some(7)]), (3, (60.0, 0)));
        assert_eq!(short_key(&"k".repeat(128)).chars().count(), LOGGED_KEY + 1);
        assert_eq!(short_key("226602232_1_0_1_bdd82"), "226602232_1_0_1_bdd82");
    }
}
