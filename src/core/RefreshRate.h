#pragma once

#include <QList>
#include <QString>
#include <optional>

// Picking the TV mode for a video's frame rate ("match frame rate"): pure
// logic, separate from talking to the compositor so it can be tested.
namespace RefreshRate {

struct Mode
{
    int width = 0;
    int height = 0;
    int mHz = 0;            // refresh in millihertz, as Wayland reports it
    bool current = false;
    bool preferred = false;
    bool operator==(const Mode &o) const
    { return width == o.width && height == o.height && mHz == o.mHz; }
    QString toString() const;  // "3840x2160@23.976Hz", as wlr-randr takes it
};

struct Output
{
    QString name;           // "HDMI-A-1"
    bool enabled = false;
    QList<Mode> modes;
    std::optional<Mode> current() const;
};

// Parses `wlr-randr` text output.
QList<Output> parseWlrRandr(const QString &text);

// The mode to switch to for a video at `fps`, or nothing to stay as is:
// same resolution as now, a refresh that is a whole multiple of the frame
// rate (23.976 fps -> 23.976 Hz; 25 -> 50; 29.97 -> 59.94). Among those,
// the highest up to 60 Hz. If the TV has no exact match, a near one (24 Hz
// for 23.976 fps: one repeated frame every 40 s instead of steady judder).
// Nothing when the current mode already fits, or the frame rate is unknown.
std::optional<Mode> choose(const QList<Mode> &modes, const Mode &current, double fps);

// The mode for reely's own screen, or nothing to stay as is. `setting`
// (display/mode in reely.conf):
//   "auto" (default): the current mode, unless it refreshes below 50 Hz.
//       That's a 4K TV on a box whose HDMI does 4K at 30 Hz at most (HDMI
//       1.4, older Intel): a sluggish screen, and more pixels than such a
//       chip can draw for a film. Then the largest mode at 50 Hz or more
//       (1920x1080 at 60 Hz, usually).
//   "keep": never switch.
//   "1920x1080" or "1920x1080@60": that size, at the refresh nearest the
//       one given (60 Hz if none).
std::optional<Mode> uiMode(const QList<Mode> &modes, const Mode &current, const QString &setting);

} // namespace RefreshRate
