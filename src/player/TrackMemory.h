#pragma once

#include "Tracks.h"

// Remembers the audio/subtitle picks per film or series (keys "series:<id>"
// for episodes, "item:<id>" otherwise; see PlayerView.qml) in reely's settings, so resuming, or the next episode, plays
// with the same tracks. Keeps the most recently used few hundred.
namespace TrackMemory {

RememberedTracks load(const QString &key);
void save(const QString &key, const RememberedTracks &tracks);

constexpr int kMaxEntries = 300;

} // namespace TrackMemory
