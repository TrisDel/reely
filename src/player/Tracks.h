#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>
#include <optional>

// Audio and subtitle tracks, independent of mpv, so the rules can be tested.

struct MediaTrack
{
    int id = 0;            // mpv track id (per type, starting at 1)
    QString type;          // "audio", "sub", "video"
    QString lang;          // as tagged in the file: "eng", "en", "nld", "dut", ...
    QString title;         // e.g. "Director's Commentary", "SDH"
    QString codec;         // "truehd", "eac3", "subrip", "hdmv_pgs_subtitle", ...
    int channels = 0;
    bool isDefault = false;
    bool forced = false;
    bool hearingImpaired = false;
    bool external = false;
    bool selected = false;

    // "English", or "Unknown" when the file doesn't say.
    QString languageName() const;
    // The second line in the track panel: "Dolby Atmos · 7.1", "Forced · SRT".
    QString detail() const;
    QVariantMap toVariantMap() const;

private:
    bool sameLanguageTitle(const QString &t) const;
};

// Jellyfin's per-user playback settings (Settings → Playback / Subtitles).
struct TrackPreferences
{
    enum class SubtitleMode { Default, Always, OnlyForced, None, Smart };

    QString audioLanguage;      // empty = no preference
    QString subtitleLanguage;   // empty = no preference
    SubtitleMode subtitleMode = SubtitleMode::Default;
    bool playDefaultAudioTrack = true;

    static TrackPreferences fromVariantMap(const QVariantMap &m);
    QVariantMap toVariantMap() const;
};

// A track the viewer picked in the track panel, described so the same kind
// of track can be found again in another file (the next episode, where the
// track numbers differ): language, forced/SDH, title.
struct TrackPick
{
    bool off = false;            // subtitles turned off
    QString lang;
    QString title;
    QString codec;
    bool forced = false;
    bool hearingImpaired = false;
    bool external = false;

    static TrackPick of(const MediaTrack &t);
    static TrackPick none();     // "subtitles off"
    QVariantMap toVariantMap() const;
    static std::optional<TrackPick> fromVariantMap(const QVariantMap &m);
};

// What was picked last time for a film, or for a series (all its episodes).
struct RememberedTracks
{
    std::optional<TrackPick> audio;
    std::optional<TrackPick> subtitle;

    bool isEmpty() const { return !audio && !subtitle; }
    QVariantMap toVariantMap() const;
    static RememberedTracks fromVariantMap(const QVariantMap &m);
};

struct TrackChoice
{
    static constexpr int Keep = -1; // leave mpv's own choice
    static constexpr int Off = 0;   // subtitles off
    int audio = Keep;
    int subtitle = Keep;
};

namespace Tracks {

// "eng", "en" and "English" all mean the same language; so do "dut"/"nld"/"nl".
bool sameLanguage(const QString &a, const QString &b);

// Chooses audio and subtitles the way Jellyfin's own clients do.
//   Audio: the preferred language (unless "play default audio track" is on).
//   Subtitles, by mode:
//     None        off
//     Always      the preferred language
//     OnlyForced  a forced track only (preferred language, or the audio's)
//     Default     tracks the file marks default or forced
//     Smart       full subtitles when the audio is in another language,
//                 otherwise only forced ones
// A remembered pick wins over the preferences, when the file has such a
// track (same language; then forced/SDH/title as close as possible).
TrackChoice choose(const QList<MediaTrack> &tracks, const TrackPreferences &prefs,
                   const RememberedTracks &remembered = {});

// The track of `type` ("audio"/"sub") that best fits `pick`: its id,
// TrackChoice::Off for "subtitles off", TrackChoice::Keep if none fits.
int find(const QList<MediaTrack> &tracks, const QString &type, const TrackPick &pick);

} // namespace Tracks
