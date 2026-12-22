#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <optional>

// A highlight video from a channel's /videos listing: pure data and pure
// functions, independent of yt-dlp and Qt GUI, so the rules are testable.
namespace Highlights {

struct Entry
{
    QString videoId;
    QString title;     // cleaned for display: "Boston Celtics vs Oklahoma City Thunder"
    QString rawTitle;  // as the channel wrote it (for the keyword filter)
    QDate date;
    QString watchUrl;  // "https://www.youtube.com/watch?v=..."
    int durationSec = 0;
};

// Parses one line of `yt-dlp --flat-playlist --dump-json` output.
// Lines without a usable date are skipped: the 3-day filter can't judge them.
std::optional<Entry> parseEntry(const QString &line);

// "Celtics vs Thunder 118-112 | October 12, 2026 | NBA" -> "Celtics vs Thunder".
// Scores, dates, and league/boilerplate words are removed; "vs" stays.
QString cleanTitle(const QString &raw);

// The day a game was played, US Eastern time, from its upload time.
QDate gameDay(qint64 secsSinceEpoch);

// True when `date` lies within the last `days` days, inclusive of today.
// `today` is the US game day (the window counts back from it); anything up
// to `latest` (the calendar date here, or in UTC, whichever is later) counts
// too: in the European morning the US day is still yesterday, while an
// upload's date is already today's.
bool isRecent(const QDate &date, int days, const QDate &today, const QDate &latest = {});

// True when the title (as the channel wrote it) is about this league: it
// has a league tag from the list ("NBA") as a word, or team names from the
// list as whole words, on both sides of "A vs B". An empty list accepts
// everything (an MLB-only channel needs no filter).
bool matchesKeywords(const QString &title, const QStringList &keywords);

// True when the title looks like a game matchup ("A vs B", "A vs. B") -
// the shape recap/highlight titles have; interviews and top-play shows don't.
bool isMatchup(const QString &title);

// True when the entry is a YouTube Shorts link.
bool isShorts(const QString &watchUrl);

// The streams to play from `yt-dlp -f ... --dump-json <watch url>`:
// {url, audioUrl (empty when the stream has its own sound), headers}.
// headers is "Name: value" lines joined by "\n": what YouTube expects with
// these URLs. Some clients' URLs (iOS, visionOS) are refused with 403
// Forbidden without that client's User-Agent. Empty map when unusable.
QVariantMap parseStreams(const QByteArray &json);

// Newest first; duplicates by video id removed (first occurrence wins).
QList<Entry> finalize(QList<Entry> entries);

} // namespace Highlights
