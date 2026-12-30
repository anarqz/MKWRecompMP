// (MKWMP) The plugins' sound routes (plugin/mkw_audio.h, the "audio" extension): sounds picked by their asset's name,
// whose voices the mixer copies, or moves, into a ring a plugin reads.
#pragma once
#include <stddef.h>
#include <stdint.h>

// The route a sound's name (n bytes, no terminator needed) belongs to, 1..MKW_AUDIO_ROUTES, or 0. File threads
// (audio_tags.c, as each archive or stream is tagged). The first call closes route_add: archives already matched are
// not matched again.
int audio_route_of_name(const char *name, size_t n);
// The route's MKW_AUDIO_ROUTE_* now (OFF for 0 or an unknown route). Render thread.
int audio_route_mode(int route);
// One render block of the route's voices, mono, at rate Hz, already at the output's level. Render thread; dropped
// while the route is OFF or when its reader is too far behind.
void audio_route_push(int route, const float *mono, int frames, int rate);
// MkwAudioApi for extension("audio", version), NULL for a newer version than this runtime's.
const void *audio_route_api(uint32_t version);
