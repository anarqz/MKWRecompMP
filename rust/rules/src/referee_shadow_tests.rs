// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
//! The referee's tests from before majority placing (5bf6932d~1), run with [`Referee::new`]'s default
//! [`Mode::Shadow`]: shadow closes races exactly as the old rules did. Changed since only where a room's race waits for
//! its CPUs (#45, [`Match::waits_for_cpus`]) and for the final line's last field.

    use super::*;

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
        let mut r = Referee::new("lobby-a");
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
        let mut r = Referee::new("lobby-a");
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
        let mut r = Referee::new("lobby-a");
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
        let mut r = Referee::new("lobby-a");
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
    /// waited for), every unlisted slot last; a room, which cannot tell that seat from a CPU, at the grace (#45).
    #[test]
    fn a_seat_counted_but_not_mapped_is_not_waited_for() {
        for public in [true, false] {
            let mut r = Referee::new("lobby-a");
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
            let v = if public { v } else { r.tick(11, 11.0).remove(0) };
            assert_eq!(status(&v), 1, "public {public}");
            assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[7, 1, 5, 3, 6, 0]));
        }
    }

    /// A split-screen seat: one ussid, two race players. Both indices are listed, waited for and placed; when the seat
    /// leaves, both go last.
    #[test]
    fn a_split_screen_seat_has_two_indices() {
        let map = [(0, 1), (1, 2), (2, 2)];
        let mut r = Referee::new("lobby-a");
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &request(3, &map), &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        // index 1 still racing: not complete, even though both seats reported
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[2, 0]), &[], 1, 1.0).unwrap();
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 0);
        let v = r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0, 1]), &[], 3, 3.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1]));

        let mut r = Referee::new("lobby-a");
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &request(3, &map), &[1, 2], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.retire(2, 1, 1.0);
        let v = r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[0]), &[], 2, 2.0).unwrap();
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[0, 1, 2]));
    }

    #[test]
    fn result_ids_differ_per_lobby() {
        let (mut a, mut b) = (Referee::new("a"), Referee::new("b"));
        let f = request(2, &[(0, 1), (1, 2)]);
        let na = a.on_write("docs/@@RefereeRequest/1/Request/k", &f, &[], 0, 0.0).unwrap().doc.name;
        let nb = b.on_write("docs/@@RefereeRequest/1/Request/k", &f, &[], 0, 0.0).unwrap().doc.name;
        assert_ne!(na, nb);
    }

    #[test]
    fn game_180_final_results_count_user_sessions() {
        for on in [false, true] {
            let mut r = Referee::new("lobby-a");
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
        let mut r = Referee::new("lobby-r");
        r.rated = rated;
        r.store = Some(store.clone());
        let req = request(3, &[(0, 10), (1, 20), (2, 30)]).with("mode", Value::str(mode)).with("rating_enabled", Value::Bool(rating_enabled));
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[10, 20, 30], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap();
        r.retire(20, 5, 1.0);
        r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0]), &[], 6, 2.0).unwrap();
        let v = r.on_write(&format!("{REPORT}{id}/User/30"), &report(&[0, 2]), &[], 7, 3.0).unwrap();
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
        let mut r = Referee::new("lobby-t");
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
        let mut r = Referee::new("lobby-g");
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
        let mut r = Referee::new("lobby-g");
        let id = r.on_write("docs/@@RefereeRequest/10/Request/k", &req, &[], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[3, 2, 7]), &[], 1, 1.0).unwrap();
        let v = r.tick(2, 62.0);
        assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[3, 2, 7]));
    }

    /// An open referee of `n` players (ussid 10, 20, ... at index 0, 1, ...) and its result id.
    fn open_n(n: i64) -> (Referee, String) {
        let map: Vec<(i64, i64)> = (0..n).map(|i| (i, (i + 1) * 10)).collect();
        let mut r = Referee::new("lobby-p");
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
        // three of four: 0, 1 and 2 are settled; the last device makes it final, and 3 follows
        let v = put(40, &[0, 1, 2, 3], 4);
        assert_eq!(status(&v), 1);
        assert_eq!(result(&v), tail(&[0, 1, 2, 3]));
    }

    /// A published place stays while the rest wait for their majority; a leaver shrinks the majority.
    #[test]
    fn published_places_stay_and_a_leaver_shrinks_the_majority() {
        let (mut r, id) = open_n(3);
        let v = r.on_write(&format!("{REPORT}{id}/User/10"), &report(&[0]), &[], 1, 1.0).unwrap();
        assert_eq!(result(&v), Vec::<i64>::new());
        let v = r.on_write(&format!("{REPORT}{id}/User/20"), &report(&[0, 1]), &[], 2, 2.0).unwrap();
        assert_eq!(result(&v), vec![0], "two of three list 0; only one lists 1");
        // ussid 30 leaves: everyone is listed or retired and the rest reported, so the verdict comes with the rest of
        // the consensus, then the leaver
        let v = r.retire(30, 3, 3.0);
        assert_eq!((status(&v[0]), result(&v[0])), (1, tail(&[0, 1, 2])));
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
        // agreeing devices, one still a place short (cumulative lists), agree
        let (got, order) = rated_race(&Arc::new(Store::memory()), &[(10, &[1, 0]), (20, &[1])]);
        assert_eq!(order, tail(&[1, 0]));
        assert!(rating(&got, "20") > vr::START);
    }

    /// Live 2026-12-13 (a knockout tour): devices agree on the long prefix, two players out at almost the same moment
    /// are listed either way, and the lists differ in length. The match still rates: the split pair is a tie.
    #[test]
    fn a_split_pair_near_the_end_is_a_tie_and_the_rest_rates() {
        let store = Arc::new(Store::memory());
        let a: &[i64] = &[0, 3, 7, 4, 6, 8, 1, 2, 10, 9, 5, 11];
        let b: &[i64] = &[0, 3, 7, 4, 6, 8, 1, 2, 10, 9, 11, 5, 13, 12];
        let mut reports: Vec<(u32, &[i64])> = vec![(10, a), (20, b)];
        let rest: Vec<u32> = (2..14).map(|i| (i + 1) * 10).collect();
        reports.extend(rest.iter().map(|&u| (u, &[][..])));   // the others report nothing (knocked out early, say)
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
        let mut r = Referee::new("lobby-8a153a60");
        r.rated = true;
        r.store = Some(store.clone());
        let req = request(14, &map).with("mode", Value::str("normal")).with("rating_enabled", Value::Bool(true));
        let members: Vec<u32> = (1..=14).collect();
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let at = |t: f64| (t as u64, t);
        // racers list the first finishers only
        for (u, list, t) in [(3u32, &[9i64, 7][..], 100.0), (9, &[9, 7][..], 101.0), (12, &[9, 7, 8][..], 102.0)] {
            let (now, mono) = at(t);
            let v = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(list), &[], now, mono).unwrap();
            assert_eq!(status(&v), 0);
        }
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
        // the order first moved at 100: open until 160 (the race's deadline, before the idle one at 102 + 60)
        assert!(r.tick(159, 159.9).is_empty());
        let v = r.tick(160, 160.0);
        assert_eq!((v.len(), status(&v[0])), (1, 1));
        assert!(!r.in_event());
        let order = v[0].doc.fields.get("result").map(Value::int_list).unwrap();
        assert_eq!(order, tail(&[9, 7, 8, 13]), "listed, the one who left, then the unlisted by index");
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
        // a race: 60 s after its first listed racer (600), before 630 + 60; the others: 150 s after the last move
        for (mode, deadline) in [("normal", 600.0 + FINAL_SECS_RACE), ("survival", 630.0 + IDLE_SECS_OTHER),
                                 ("battle", 630.0 + IDLE_SECS_OTHER)] {
            let mut r = Referee::new("lobby-i");
            let req = request(3, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str(mode));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[]), &[], 1, 1.0).unwrap();
            assert!(r.tick(500, 500.0).is_empty(), "{mode}: nobody listed yet");
            r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2]), &[], 600, 600.0).unwrap();
            r.on_write(&format!("{REPORT}{id}/User/3"), &report(&[2, 0]), &[], 630, 630.0).unwrap();
            // the same list again moves nothing
            r.on_write(&format!("{REPORT}{id}/User/2"), &report(&[2, 0]), &[], 650, 650.0).unwrap();
            assert!(r.tick(629, deadline - 0.5).is_empty(), "{mode}");
            let v = r.tick(700, deadline);
            assert_eq!(status(&v[0]), 1, "{mode}");
            assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1]), "{mode}");
        }
    }

    /// The line of a result published final: counts only, and whether the lists were complete or a deadline ended it.
    #[test]
    fn a_final_result_is_logged_with_its_counts() {
        let mut r = Referee::new("lobby-l");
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
        let mut r = Referee::new("lobby-l2");
        let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k2", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[2]), &[], 1, 1.0).unwrap();
        assert_eq!(r.tick(61, 61.0).len(), 1);
        let m = r.matches.values().next().unwrap();
        assert!(m.final_line().ends_with("24 listed, total_player_count 24, mapped 3 of 3 sent, 1 reporter(s), 0 retired, deadline, \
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
        let mut r = Referee::new("lobby-m");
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
            let mut r = Referee::new("lobby-c");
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
    /// names it, without a seat (no rating, no vote). A public lobby never waits for one; a room, for the grace at most
    /// (#45).
    #[test]
    fn an_unmapped_reported_racer_is_listed() {
        for public in [true, false] {
            let mut r = Referee::new("lobby-u2");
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
                r.tick(20, 20.0).remove(0)
            };
            assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[3, 0, 4, 1]), "public {public}");
            assert_eq!(v.doc.fields.get("ratings").and_then(Value::entries).unwrap().0.len(), 2);
        }
    }

    /// Every final lists all 24 slots, public or room: an index left out holds every device whose race-player mask has
    /// it until the game's error, an index that is not one of its racers is harmless.
    #[test]
    fn every_final_lists_all_24() {
        let members: Vec<u32> = (1..=11).collect();
        let map: Vec<(i64, i64)> = (0..11).map(|i| (i, i + 1)).collect();
        for public in [true, false] {
            let mut r = Referee::new("lobby-p");
            r.rated = public;
            let req = request(24, &map[..4]).with("mode", Value::str("normal"));
            let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &members, 0, 0.0).unwrap().doc.name;
            let id = id.rsplit('/').next().unwrap().to_owned();
            r.on_write(&format!("{REPORT}{id}/User/1"), &report(&[2, 0]), &[], 1, 1.0).unwrap();
            assert!(r.tick(60, 60.0).is_empty(), "seats 1 and 3 unlisted");
            let v = r.tick(61, 61.0);
            assert_eq!(v[0].doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[2, 0, 1, 3]), "public {public}");
        }
        // a room of 3 humans: final once they are listed and the grace for its CPUs passed (#45), the CPUs reported in
        // vote order, the rest by index
        let mut r = Referee::new("room-3");
        let req = request(24, &[(0, 1), (1, 2), (2, 3)]).with("mode", Value::str("normal"));
        let id = r.on_write("docs/@@RefereeRequest/1/Request/k", &req, &[1, 2, 3], 0, 0.0).unwrap().doc.name;
        let id = id.rsplit('/').next().unwrap().to_owned();
        let mut last = None;
        for u in 1..=3u32 {
            last = r.on_write(&format!("{REPORT}{id}/User/{u}"), &report(&[5, 1, 0, 9, 2]), &[], 1, 1.0 + f64::from(u));
        }
        assert_eq!(status(&last.unwrap()), 0, "19 CPUs unplaced: the grace");
        let v = r.tick(12, 12.0).remove(0);
        assert_eq!(status(&v), 1);
        assert_eq!(v.doc.fields.get("result").map(Value::int_list).unwrap(), tail(&[5, 1, 0, 9, 2]));
        assert_eq!(v.doc.fields.get("ratings").and_then(Value::entries).unwrap().0.len(), 3);
    }

    /// A public match waits only on its seats: a member of the lobby who is not racing, `total_player_count` past
    /// the map, or a full map change nothing; and a battle with a short map ends as soon as its seats reported.
    #[test]
    fn a_public_race_waits_only_on_its_seats() {
        for (mode, total, members, seats) in [("normal", 24, 4u32, 3i64), ("normal", 12, 12, 12), ("battle", 24, 2, 2)] {
            let mut r = Referee::new("lobby-f");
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
            let mut r = Referee::new("lobby-w");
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
        let mut r = Referee::new("lobby-s");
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

    #[test]
    fn unknown_players_keep_their_rating() {
        let store = Arc::new(Store::memory());
        let mut r = Referee::new("lobby-u");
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
