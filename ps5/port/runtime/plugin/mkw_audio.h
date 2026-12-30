// (MKWMP) mkw-recomp plugin extension "audio", version 1: the game's sounds picked by name and handed to the plugin.
// A plugin includes this header beside mkw_plugin.h and links against nothing of mkw-recomp; it gets the table with
// MkwPluginApi.extension("audio", 1) (mkw_audio_get below), NULL on a runtime without it.
//
// What it is for: a mod that plays some of the game's sounds somewhere else (a controller's speaker, a second device)
// or looks at them. The runtime knows each playing voice's sound by its asset's name (runtime/audio/audio_tags.c: the
// stream .bwav it was read from, or its asset in a .bars archive), so a "route" is a set of names, and the voices
// playing one of them are the route's. The plugin reads what they played, mono, at the renderer's rate.
//
// A route's voices are summed after the game's own processing of each voice (its volume, pitch and filters) with the
// level the game sends it at (the root of the summed squares of its mix volumes: its distance and panning, its
// sends), the player's effects volume and the master volume; the submixes' effects (reverb) are the console's and are
// not in it. Modes (route_set):
//   OFF   the voices play on the console's output as before and nothing is kept (the default);
//   COPY  they play there and the route keeps a copy;
//   MOVE  the route keeps them and the console's output does not play them.
//
// Names (route_add's patterns): a sound's name as the game's files spell it ("SE_Obj_ItemBox_Break_Human00"); a
// pattern is the name itself, or a prefix ending in '*' ("SE_Item_*"); one starting with '!' leaves names out
// ("!SE_Item_Star_BGM_*"), whatever its place in the list. Case counts. Up to 32 patterns of 63 bytes per route.
//
// Threads: route_add only from mkw_plugin_init, before the game loads its sounds (each archive is matched once, as it
// is decompressed). route_set and route_read from any thread; one reader per route. route_read does not wait.
#ifndef MKW_AUDIO_H
#define MKW_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MKW_AUDIO_EXT_NAME "audio"
#define MKW_AUDIO_VERSION 1

enum { MKW_AUDIO_ROUTE_OFF = 0, MKW_AUDIO_ROUTE_COPY = 1, MKW_AUDIO_ROUTE_MOVE = 2 };
enum { MKW_AUDIO_ROUTES = 7 };   // routes for every plugin together

typedef struct MkwAudioApi {
    uint32_t size;      // sizeof(MkwAudioApi) of the runtime: an entry is there when its offset is below size
    uint32_t version;   // MKW_AUDIO_VERSION of the runtime
    // A route of the n patterns (above); returns its id, 1..MKW_AUDIO_ROUTES, or 0 refused (logged: no route left, a
    // pattern too long or empty, too many, or called after the game started loading its sounds). It starts OFF.
    int (*route_add)(const char *const *patterns, int n);
    // MKW_AUDIO_ROUTE_*; 1 done, 0 not a route or not a mode. A route turned OFF drops what it kept.
    int (*route_set)(int route, int mode);
    // Up to max frames of what the route's voices played, oldest first, mono floats (-1..1, more when loud sounds
    // add up) into out; returns how many. Kept: about 340 ms; a reader that falls behind more than about 85 ms loses
    // the oldest so what it plays stays close to the picture. While the route is not OFF the renderer adds a block
    // every 5 ms, silence included, so the frames come at the renderer's rate as the game runs.
    int (*route_read)(int route, float *out, int max);
    // The renderer's rate in Hz (48000 in Mario Kart World), 0 before it has rendered.
    int (*rate)(void);
} MkwAudioApi;

#ifdef MKW_PLUGIN_H
// In the game: the table from the plugin API's, NULL on a runtime without the extension.
static inline const MkwAudioApi *mkw_audio_get(const MkwPluginApi *api) {
    if (!api || api->size < offsetof(MkwPluginApi, extension) + sizeof api->extension || !api->extension) return NULL;
    return (const MkwAudioApi *)api->extension(MKW_AUDIO_EXT_NAME, MKW_AUDIO_VERSION);
}
#endif

#ifdef __cplusplus
}
#endif

#endif
