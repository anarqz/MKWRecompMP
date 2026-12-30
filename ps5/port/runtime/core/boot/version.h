// The fixed addresses of each game version the port knows: one row per executable, chosen by RtGame.version (the
// number recomp/versions.py gives the dump the game code was generated from). Every guest address the runtime reads
// or calls by number lives here, so a new version is one more row and the code that uses them stays the same.
// A field at 0 is not known for that version: the feature that needs it is off, with a log line, never a guess.
#pragma once
#include <stdint.h>

#include "gamelib.h"

typedef struct { const char *name; uint64_t entries; } RtInitCount;

// A sequence node class whose start tells race_scene.c where the game is: its name getter's vtable slot (main offset,
// build/seq_nodes*.tsv) and what its start means; (MKWMP, mkw-recomp ab16be09, 6acaaa6d) RT_RACE_TT_* over it: time
// trial begins or ends there; RT_RACE_TITLE: the title menu, whose next node of these is IntoRace2 only in free roam
enum { RT_RACE_ARM = 1, RT_RACE_START, RT_RACE_LEAVE, RT_RACE_FREE_ARM, RT_RACE_CHAT, RT_RACE_INTO, RT_RACE_ROLE = 0xf };
enum { RT_RACE_TT_ON = 0x10, RT_RACE_TT_OFF = 0x20, RT_RACE_TITLE = 0x40 };
typedef struct { const char *name; uint64_t name_slot; int role; } RtRaceEvent;
#define RT_RACE_EVENTS 16
#define RT_FINISH_SLOTS 4   // (MKWMP, mkw-recomp e51b0c90) core/hacks/race.c
#define RT_RACE_HOST 0xe00   // patch page offset of race_scene.c's first host function, one every 0x10 (patches.c)

typedef struct {
    int number;                // RtGame.version: 100, 180, 190
    const char *display;       // as the game shows it (nn::oe::GetDisplayVersion): "1.0.0"
    int output_lines;          // the output height GraphicsSystem fixes in code at 16:9 (set output): 1440, 2160
    int final_at_screen;       // 1: the last pass draws the picture at the screen render's size into the window
                               // texture's corner and the window crop says that size (1.8.0: 2560x1440 in a 3840x2160
                               // output, the console's display scales the crop); 0: scaled to the whole output (1.0.0)
    // main offsets
    uint64_t nvn_ret;          // return address of the first nvnBootstrapLoader call (boot.c checkpoint)
    uint64_t frame_update;     // the frame object's per-frame virtual (game.c, MKWMP_FPS)
    uint64_t frame_slot;       // its vtable slot (main's data segment, writable)
    uint64_t game_clock;       // u32, += the present interval every frame
    uint64_t zstd_multiframe;  // ZSTD_decompressMultiFrame (ov_zstd.c, patch set zstd)
    uint64_t zstd_stream;      // the loads' stream function (stream, src, size, ddict)
    uint64_t rb_create;        // gsys RenderBuffer creation (patches.c, set shadow)
    uint64_t rb_alloc_init;    // render-buffer allocator setup
    uint64_t rb_pool_new;      // operator new(size, heap, alignment), as the allocator calls it
    uint64_t rb_pool_init;     // one pool of that allocator
    uint64_t expheap_create;   // pead::ExpHeap::create(void *start, size_t size, const char **name, int lock, 0)
    uint64_t random_ctor_lr;   // sead::Random::Random, after its GetSystemTick call (set seed)
    uint64_t random_ctor2_lr;  // another Random constructor, the same
    uint64_t ui_text_lr;       // return address of the 2D text setup's projection getter call (set aspect)
    uint64_t fx_group_lr;      // the effect group draw's return from its call to the view copy's caller (set aspect,
                               // issue #425); 0: the screen effects keep the widened view
    uint8_t fx_group_frame;    // the frame record holding the draw group: 1 the view copy's, 2 its caller's
    uint8_t fx_group_word;     // the group's 8-byte word in that frame record (x29-relative)
    uint64_t fx_screen_group;  // the screen effects' value there (Knockout Tour's checkpoint rainbow)
    uint64_t ui_focus_fn;      // a menu button taking the cursor (seqwatch.c, MKWMP_UI_FOCUS)
    uint64_t path_score, path_lists;   // the score of a segment against the course's paths, and the global holding the
                                       // object with their list (path_score.c, set paths; none in 1.0.0)
    uint64_t curves[3];              // the thinning of a recorded curve of rotations, values and points (curve_thin.c, set
    uint64_t sin_table, atan_table;  // curves), and the first one's two tables; none in 1.0.0
    uint64_t camera_service;   // the global holding the camera service object (patches.c, set camera; 1.8.0)
    uint64_t aspect_first_lr;  // return of the camera aspect's first fdiv (set aspect): its projection stays 16:9 when
                               // tall; 0: tall Window is not offered (set vertplus)
    uint8_t fov_entry_x, fov_half_v;   // at set vertplus's site: the x register of the camera entry being written and
                                       // the v register of the replaced fmul's second operand
    // scene_order.c: the vtable slot of the haze density map's draw and the method in it; the global holding the object
    // with the views' scene blocks, and in it the mask of the blocks ready this frame and last frame's; 0: no wait
    uint64_t haze_map_slot, haze_map_fn, scene_blocks;
    uint16_t scene_ready, scene_ready_last;
    // lod_distance.c: the vtable slot of the levels of detail's preparation, once a frame, and the method in it; 0: the
    // detail distance is only what the RomFS overlay says at start
    uint64_t lod_prepare_slot, lod_prepare_fn;
    // (MKWMP, mkw-recomp 0609eaba) core/hacks/keep_players.c (MKWMP_KEEP_PLAYERS): the global holding the object with the
    // local players' settings, the offset in it of their 8 bytes each, the setters (value, &player) of Smart Steering,
    // Auto-Accelerate and Tilt Controls, and the message handlers of the two node classes with the page (vtable slot,
    // method); 0: none
    uint64_t players;
    uint16_t players_at;
    uint64_t players_set[3];
    uint64_t setting_view_slot, setting_view_fn, parts_select_slot, parts_select_fn;
    // (MKWMP, mkw-recomp e51b0c90) core/hacks/race.c: the vtables of the racers' finish strategies (two of the knockout,
    // two of laps), the method each has in slot 25, the draw of a box's item, what starts its roulette, and the pointer
    // to the race's object (its laps at +0x128); 0: none of those hacks
    uint64_t finish_vtables[RT_FINISH_SLOTS], finished_fn[RT_FINISH_SLOTS];
    uint64_t item_draw_fn, item_give_fn, race_object;
    RtRaceEvent race_events[RT_RACE_EVENTS];   // race_scene.c; none: 20 and 15 fps apply everywhere
    // sdk offsets: the NVN2 driver's proc table (tools/gpu/nvn2_procs.py TABLES, the same rows)
    uint64_t sdk_name_pool, sdk_name_offsets, sdk_pointers;
    int sdk_last_index;
    // DT_INIT_ARRAYSZ / 8 of each module, in load order (boot.c): a different count is a different build
    RtInitCount inits[RT_MAX_MODULES];
} RtVersion;

const RtVersion *rt_version(void);                 // the row of the game code in use; fatal for a version not listed
uint64_t rt_main_addr(uint64_t main_offset);       // main's base + offset, 0 for an offset of 0
