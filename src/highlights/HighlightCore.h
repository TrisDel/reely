#pragma once

#include <QByteArray>
#include <QVariantMap>

namespace Highlights {

// The streams to play from `yt-dlp -f ... --dump-json <watch url>`:
// {url, audioUrl (empty when the stream has its own sound), headers}.
// headers is "Name: value" lines joined by "\n": what YouTube expects with
// these URLs. Some clients' URLs (iOS, visionOS) are refused with 403
// Forbidden without that client's User-Agent. Empty map when unusable.
QVariantMap parseStreams(const QByteArray &json);

} // namespace Highlights
