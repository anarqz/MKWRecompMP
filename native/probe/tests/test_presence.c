// The Discord status (presence.h, presence_feed.h): the feed from the files a session opens, the course names (online
// ids, internal names, roads), places in English, texts cut whole characters at a time, and the texts of every phase
// against a feed made by hand: the menus, an offline Grand Prix race, the queue, the lobby with its room's size, the
// vote, a race, its place, the next vote and the next race. No catalog: English. Run by build_plugin.py --test-ui.
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/presence.h"
#include "../src/presence_courses.h"
#include "../src/seatd.h"

// what presence.c's thread calls outside the native UI's sources (the tests never start it)
int probe_online(void) { return 0; }
int coursevote_raced_now(uint32_t *newest, uint32_t *pushes) { (void)newest, (void)pushes; return 0; }

enum { MOO = 2315461513u, BOWSER = 3746963031u, ACORN = 2052230544u };

static void cut(void) {
    char out[8];
    presence_cut(out, sizeof out, "abc");
    assert(!strcmp(out, "abc"));
    presence_cut(out, 6, "abcd\xc3\xa9");   // "abcdé" is 6 bytes: 5 fit, the é is not split
    assert(!strcmp(out, "abcd"));
    presence_cut(out, 7, "abcd\xc3\xa9");
    assert(!strcmp(out, "abcd\xc3\xa9"));
    presence_cut(out, sizeof out, NULL);
    assert(!out[0]);
}

static void places(void) {
    const struct { unsigned n; const char *en; } want[] = {{1, "1st"}, {2, "2nd"}, {3, "3rd"}, {4, "4th"}, {11, "11th"},
                                                          {12, "12th"}, {13, "13th"}, {21, "21st"}, {22, "22nd"},
                                                          {23, "23rd"}, {24, "24th"}, {101, "101st"}, {111, "111th"}};
    char out[32];
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        presence_place(want[i].n, "en", out, sizeof out);
        assert(!strcmp(out, want[i].en));
    }
    presence_place(3, NULL, out, sizeof out);
    assert(!strcmp(out, "3rd"));
    presence_place(3, "pt-BR", out, sizeof out);   // no catalog: the English wording of presence.place
    assert(!strcmp(out, "#3"));
}

static void courses(void) {
    char out[64];
    assert(presence_courses_count() > 300);
    presence_course_name(MOO, NULL, 0, out, sizeof out);
    assert(!strcmp(out, "Moo Moo Meadows"));
    presence_course_name(0, "MooMooFarm", 0, out, sizeof out);
    assert(!strcmp(out, "Moo Moo Meadows"));
    presence_course_name(0, "Volcano", 0, out, sizeof out);   // a battle course
    assert(!strcmp(out, "Big Donut"));
    presence_course_name(0, "ToadFactoryToChocoMountain", 1, out, sizeof out);
    assert(!strcmp(out, "Toad's Factory to Choco Mountain"));
    presence_course_name(0, "SomethingToChocoMountain", 1, out, sizeof out);   // an unknown start: where it leads
    assert(!strcmp(out, "Choco Mountain"));
    presence_course_name(1, "Unknown", 0, out, sizeof out);
    assert(!out[0]);
    presence_course_name(MOO, "Lava", 0, out, sizeof out);   // the id wins over the files
    assert(!strcmp(out, "Moo Moo Meadows"));
    char from[40], to[40];
    assert(pfeed_split_road("ToadFactoryToChocoMountain", from, sizeof from, to, sizeof to));
    assert(!strcmp(from, "ToadFactory") && !strcmp(to, "ChocoMountain"));
    assert(pfeed_split_road("DK2ToWarioStadium", from, sizeof from, to, sizeof to) && !strcmp(from, "DK2"));
    assert(!pfeed_split_road("ToadFactory", from, sizeof from, to, sizeof to));
    assert(!pfeed_split_road("MooMooFarm", from, sizeof from, to, sizeof to));
}

static void feed(void) {
    PresenceFeed f;
    pfeed_read(&f);
    assert(f.scene == PFEED_SCENE_START);
    pfeed_file_opened("content:/Env/BalloonBattle_Volcano_A_00.dlpl.zs");   // every battle opens once at start: not one
    pfeed_read(&f);
    assert(f.mode == PFEED_MODE_NONE && f.scene == PFEED_SCENE_START);
    uint32_t changes = f.changes;
    pfeed_file_opened("content:/Layout/MenuCupSelect_00.Nin_Ounce_NVN2.blarc.zs");
    pfeed_read(&f);
    assert(f.scene == PFEED_SCENE_MENUS && f.changes != changes);
    pfeed_file_opened("content:/Movie/MushroomOp.webm");
    pfeed_file_opened("content:/Env/Race_MooMooFarm_A_00[Game03].dlpl.zs");
    pfeed_read(&f);
    assert(f.scene == PFEED_SCENE_RACE && f.mode == PFEED_MODE_GRAND_PRIX && !strcmp(f.course, "MooMooFarm") && !f.road);
    pfeed_file_opened("content:/Env/InterStageEx1_ToadFactoryToChocoMountain_A_01.dlpl.zs");
    pfeed_read(&f);
    assert(!strcmp(f.course, "ToadFactoryToChocoMountain") && f.road);
    pfeed_file_opened("content:/StaffGhost/MooMooFarm.ghost.zs");
    pfeed_read(&f);
    assert(f.mode == PFEED_MODE_TIME_TRIAL);
    changes = f.changes;
    pfeed_file_opened("content:/Sound/Resource/Something.bwav");   // nothing of the above
    pfeed_read(&f);
    assert(f.changes == changes);
    pfeed_file_opened("content:/Layout/MenuCupSelect_00.Nin_Ounce_NVN2.blarc.zs");
    pfeed_read(&f);
    assert(f.mode == PFEED_MODE_NONE && f.scene == PFEED_SCENE_MENUS && !f.course[0]);
    // the vote, a race, the seat
    const uint32_t opt[4] = {MOO, BOWSER, ACORN, MOO};
    pfeed_vote(opt);
    pfeed_race(12, 3);
    pfeed_seat(SEATD_SEAT_SEATED, 0, 40, 18, 24, "race", "racing");
    pfeed_read(&f);
    assert(f.vote[1] == BOWSER && f.vote_at && f.racers == 12 && f.place == 3 && f.race_at);
    assert(f.seat == SEATD_SEAT_SEATED && f.room_players == 18 && f.capacity == 24);
    assert(!strcmp(f.kind, "race") && !strcmp(f.room_state, "racing"));
    pfeed_seat(SEATD_SEAT_QUEUED, 3, 10, 0, 0, NULL, "a word that is far too long to keep whole");
    pfeed_read(&f);
    assert(f.seat == SEATD_SEAT_QUEUED && f.position == 3 && !f.kind[0] && strlen(f.room_state) == 15);
}

static PresenceFeed base(uint32_t now) {
    PresenceFeed f;
    memset(&f, 0, sizeof f);
    f.now = now;
    return f;
}

static void phases(void) {
    PresenceMemory m = {0};
    PresenceText t;
    int64_t clock = 1767225600;   // 2026-01-01
    // offline: the start, the menus, a Grand Prix race
    PresenceFeed f = base(100000);
    presence_compose(&f, 0, 0, clock, "en", &m, &t);
    assert(t.phase == PRESENCE_START && !strcmp(t.details, "Starting the game") && !t.start);
    f.scene = PFEED_SCENE_MENUS;
    presence_compose(&f, 0, 0, clock + 5, "en", &m, &t);
    assert(t.phase == PRESENCE_MENUS && !strcmp(t.details, "In the menus") && !t.state[0] && t.start == clock + 5);
    f.scene = PFEED_SCENE_RACE, f.mode = PFEED_MODE_GRAND_PRIX;
    snprintf(f.course, sizeof f.course, "MooMooFarm");
    presence_compose(&f, 0, 0, clock + 30, "en", &m, &t);
    assert(t.phase == PRESENCE_OFFLINE_RACE && !strcmp(t.details, "Grand Prix") && !strcmp(t.state, "Moo Moo Meadows"));
    assert(t.start == clock + 30 && !t.party_max);
    presence_compose(&f, 0, 0, clock + 40, "en", &m, &t);
    assert(t.start == clock + 30);   // the same phase: the clock goes on
    // online: in line, then seated in a race lobby that waits
    f = base(200000);
    f.seat = SEATD_SEAT_QUEUED, f.position = 3, f.total = 10;
    presence_compose(&f, 1, 0, clock + 100, "en", &m, &t);
    assert(t.phase == PRESENCE_SEARCHING && !strcmp(t.details, "Looking for a lobby") && !strcmp(t.state, "Position 3 of 10"));
    assert(!t.party_max);
    f.seat = SEATD_SEAT_SEATED, f.room_players = 18, f.capacity = 24;
    snprintf(f.kind, sizeof f.kind, "race");
    snprintf(f.room_state, sizeof f.room_state, "waiting");
    presence_compose(&f, 1, 0, clock + 110, "en", &m, &t);
    assert(t.phase == PRESENCE_LOBBY && !strcmp(t.details, "Waiting for the next race") && !strcmp(t.state, "Online Race"));
    assert(t.party_size == 18 && t.party_max == 24);
    // the vote: three courses and Random (the fourth's course is never named)
    f.vote[0] = MOO, f.vote[1] = BOWSER, f.vote[2] = ACORN, f.vote[3] = MOO, f.vote_at = f.now - 500;
    presence_compose(&f, 1, 0, clock + 120, "en", &m, &t);
    assert(t.phase == PRESENCE_VOTING && !strcmp(t.details, "Voting the next course"));
    assert(!strcmp(t.state, "Moo Moo Meadows \xc2\xb7 Bowser's Castle \xc2\xb7 Acorn Heights \xc2\xb7 Random"));
    assert(t.start == clock + 120 && t.party_max == 24);
    // a race on the course the vote chose: the raced list's id names it
    f.now += 20000;   // the vote's frames are old now
    f.racers = 12, f.race_at = f.now - 100;
    snprintf(f.room_state, sizeof f.room_state, "racing");
    presence_compose(&f, 1, BOWSER, clock + 140, "en", &m, &t);
    assert(t.phase == PRESENCE_RACING && !strcmp(t.details, "Racing on Bowser's Castle") && !strcmp(t.state, "Online Race"));
    assert(!strcmp(t.image_text, "Bowser's Castle") && t.start == clock + 140);
    // the game ranked the player
    f.place = 3;
    presence_compose(&f, 1, BOWSER, clock + 200, "en", &m, &t);
    assert(t.phase == PRESENCE_FINISHED && !strcmp(t.details, "Finished 3rd on Bowser's Castle"));
    // the race's frames end; the room still says racing (the seat server's 15 s): still finished, not racing again
    f.now += 10000;
    presence_compose(&f, 1, BOWSER, clock + 210, "en", &m, &t);
    assert(t.phase == PRESENCE_FINISHED && !strcmp(t.details, "Finished 3rd on Bowser's Castle"));
    // the next vote, then the next race, unranked again
    f.vote_at = f.now - 200;
    presence_compose(&f, 1, BOWSER, clock + 230, "en", &m, &t);
    assert(t.phase == PRESENCE_VOTING);
    f.now += 20000;
    f.place = 0, f.race_at = f.now - 100;
    presence_compose(&f, 1, MOO, clock + 260, "en", &m, &t);
    assert(t.phase == PRESENCE_RACING && !strcmp(t.details, "Racing on Moo Moo Meadows"));
    // Knockout Tour: no race rule frames (raceend is for races), the room's state says it
    f = base(400000);
    f.seat = SEATD_SEAT_SEATED, f.room_players = 20, f.capacity = 24;
    snprintf(f.kind, sizeof f.kind, "survival");
    snprintf(f.room_state, sizeof f.room_state, "racing");
    presence_compose(&f, 1, 0, clock + 300, "en", &m, &t);
    assert(t.phase == PRESENCE_RACING && !strcmp(t.details, "Racing") && !strcmp(t.state, "Knockout Tour"));
    // online with no seat (the menus before Online Play): no room size
    f = base(500000);
    presence_compose(&f, 1, 0, clock + 400, "en", &m, &t);
    assert(t.phase == PRESENCE_LOBBY && !strcmp(t.state, "Online") && !t.party_max);
}

static void wanted(void) {
    assert(presence_wanted(NULL, NULL));          // no launcher: on
    assert(!presence_wanted("1", NULL));          // a launcher older than 0.4.10: no switch, no status
    assert(presence_wanted("1", "1"));            // the switch on
    assert(presence_wanted("1", "0"));            // the switch off: the SDK's to follow, the thread still runs
    assert(presence_wanted(NULL, "0"));
    assert(presence_wanted("0", NULL));           // not the launcher's "1": as with no launcher
    assert(presence_wanted("", NULL));
}

int main(void) {
    wanted();
    cut();
    places();
    courses();
    feed();
    phases();
    printf("test_presence: ok\n");
    return 0;
}
