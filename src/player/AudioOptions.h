#pragma once

struct mpv_handle;

// Where the sound goes and in what form, from reely.conf's [audio]: the same
// for films (MpvItem) and music. Before mpv_initialize.
void applyAudioOptions(mpv_handle *mpv);
