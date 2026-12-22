#pragma once

#include <QJsonObject>
#include <QStringList>

#include "core/HardwareCaps.h"

// The Jellyfin "DeviceProfile": what reely can play as-is. Jellyfin compares
// each file against it and either lets reely play the original (direct play)
// or transcodes it on the server. Built from the hardware check, so a box
// without AV1 decode gets AV1 files transcoded instead of stuttering.
struct PlaybackSettings
{
    bool directPlayEverything = false; // REEL_DIRECTPLAY=all: trust software decoding
    QStringList passthrough;           // audio sent untouched to the receiver: ac3, eac3, dts, truehd
    int maxAudioChannels = 8;
    int maxBitrate = 120'000'000;      // bits per second
};

namespace DeviceProfile {

// Video codecs reely plays directly with these capabilities.
QStringList directPlayVideoCodecs(const HardwareCaps &caps, const PlaybackSettings &settings);
QJsonObject build(const HardwareCaps &caps, const PlaybackSettings &settings);

} // namespace DeviceProfile
