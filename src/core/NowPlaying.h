#pragma once

#include <QObject>
#include <QPointer>

// Which player is showing a film or highlight right now, for the phone
// remote's "now playing" strip. The player registers itself when it starts
// something with sound (never the silent screensaver); readers use its
// properties: active, title, position, duration, paused.
namespace NowPlaying {
inline QPointer<QObject> &player()
{
    static QPointer<QObject> p;
    return p;
}
} // namespace NowPlaying
