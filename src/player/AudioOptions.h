#pragma once

struct mpv_handle;

// Where the sound goes and in what form, from reely.conf's [audio]: the same
// for films (MpvItem) and music. Before mpv_initialize,
// and again (live) when one of them changes on the TV.
void applyAudioOptions(mpv_handle *mpv, bool live = false);
