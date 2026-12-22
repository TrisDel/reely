#include "HighlightCore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <algorithm>

namespace Highlights {

namespace {

// A final score embedded in the title ("118-112", "102 - 98", "5-3", en
// dash too). Removed after the dates, so "10-12-26" isn't taken for one; a
// season like "2025-26" never matches (no word boundary inside "2025").
const QRegularExpression kScore(QStringLiteral("\\b\\d{1,3}\\s*[-\u2013]\\s*\\d{1,3}\\b"));
// Overtime and extra innings give the game away too: "OT", "2OT", "F/10".
const QRegularExpression kExtraTime(QStringLiteral("(?i)\\b([2-9]?OT|F/\\d{1,2})\\b"));
// Brackets left empty by the removals: "(10/12/26)" -> "()".
const QRegularExpression kEmptyBrackets(QStringLiteral("\\(\\s*\\)|\\[\\s*\\]"));
// Numeric dates: 10/12/26, 2026.10.12, 12-10-2026.
const QRegularExpression kNumericDate(
    QStringLiteral("\\b\\d{4}[./-]\\d{1,2}[./-]\\d{1,2}\\b|\\b\\d{1,2}[./-]\\d{1,2}[./-]\\d{2,4}\\b"));
// "October 12, 2026" (case-insensitive).
const QRegularExpression kLongDate(
    QStringLiteral("(?i)\\b(january|february|march|april|may|june|july|august|september|october|november|december)"
                   "\\s+\\d{1,2}(st|nd|rd|th)?,?\\s+\\d{4}\\b"));
// "Full Game Highlights", "Game HIGHLIGHTS", "Recap", "Condensed Game".
const QRegularExpression kBoilerplate(
    QStringLiteral("(?i)\\b(full\\s+game\\s+|game\\s+|extended\\s+)?(highlights?|recap|condensed\\s+game)\\b"));
// League and format tags that carry no information on a per-game page.
const QRegularExpression kTag(QStringLiteral("(?i)\\b(nba|mlb|nhl|nfl|4k|uhd)\\b"));
// Whitespace and separator runs, tidied up after the removals above.
const QRegularExpression kSeparators(QStringLiteral("[\\s|\u2013:/\u2022\u00b7]+"));

} // namespace

QString cleanTitle(const QString &raw)
{
    QString s = raw.section(QLatin1Char('|'), 0, 0); // after a pipe: metadata
    s.replace(kLongDate, QString());
    s.replace(kNumericDate, QString());
    s.replace(kScore, QString());
    s.replace(kExtraTime, QString());
    s.replace(kEmptyBrackets, QString());
    s.replace(kBoilerplate, QString());
    s.replace(kEmptyBrackets, QString());
    s.replace(kTag, QString());
    s.replace(kSeparators, QStringLiteral(" "));
    s = s.trimmed();
    while (!s.isEmpty() && QStringLiteral("-:/\u00b7\u2022 ").contains(s.back()))
        s.chop(1);
    while (!s.isEmpty() && QStringLiteral("-:/\u00b7\u2022 ").contains(s.front()))
        s.remove(0, 1);
    return s;
}

std::optional<Entry> parseEntry(const QString &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line.toUtf8()).object();
    if (o.isEmpty())
        return std::nullopt;

    const QString id = o.value("id").toString();
    const QString title = o.value("title").toString();
    if (id.isEmpty() || title.isEmpty() || title == QLatin1String("NA"))
        return std::nullopt;

    // The game's day, as the US calls it: a night game in New York is
    // uploaded after midnight there (and after midnight UTC), so the time is
    // taken back 6 hours first. Without a timestamp, the upload date.
    QDate date;
    const QString ud = o.value("upload_date").toString(); // "20261012"
    if (const double ts = o.value("timestamp").toDouble(); ts > 0)
        date = gameDay(qint64(ts));
    else if (ud.size() == 8)
        date = QDate::fromString(ud, QStringLiteral("yyyyMMdd"));
    if (!date.isValid())
        return std::nullopt; // can't apply the recent-days filter

    Entry e;
    e.videoId = id;
    e.rawTitle = title;
    e.title = cleanTitle(title);
    if (e.title.isEmpty())
        return std::nullopt;
    e.date = date;
    QString url = o.value("webpage_url").toString();
    if (url.isEmpty())
        url = o.value("url").toString();
    e.watchUrl = url.isEmpty() ? QStringLiteral("https://www.youtube.com/watch?v=") + id : url;
    e.durationSec = int(o.value("duration").toDouble());
    return e;
}

bool isRecent(const QDate &date, int days, const QDate &today, const QDate &latest)
{
    const QDate newest = latest.isValid() && latest > today ? latest : today;
    return date.isValid() && days > 0 && date <= newest && date >= today.addDays(-(days - 1));
}

QDate gameDay(qint64 secsSinceEpoch)
{
    static const QTimeZone us(QByteArrayLiteral("America/New_York"));
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secsSinceEpoch - 6 * 3600);
    return us.isValid() ? t.toTimeZone(us).date() : t.toUTC().date();
}

namespace {

const QRegularExpression &versus()
{
    static const QRegularExpression re(QStringLiteral("\\s+(vs\\.?|@)\\s+"),
                                       QRegularExpression::CaseInsensitiveOption);
    return re;
}

bool containsWord(const QString &text, const QString &word)
{
    const QString w = word.trimmed();
    if (w.isEmpty())
        return false;
    const QRegularExpression re(QStringLiteral("(?<![\\w])") + QRegularExpression::escape(w)
                                    + QStringLiteral("(?![\\w])"),
                                QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

bool anyWord(const QString &text, const QStringList &words)
{
    return std::any_of(words.begin(), words.end(),
                       [&](const QString &w) { return containsWord(text, w); });
}

} // namespace

bool matchesKeywords(const QString &title, const QStringList &keywords)
{
    if (keywords.isEmpty())
        return true;
    // A league tag among the keywords ("NBA": short, all capitals) anywhere
    // in the title settles it.
    for (const QString &k : keywords) {
        const QString w = k.trimmed();
        if (w.size() >= 2 && w.size() <= 4 && w == w.toUpper() && w.at(0).isLetter()
            && containsWord(title, w))
            return true;
    }
    // Otherwise team names, whole words only ("Hawks" is not "Seahawks"). In
    // a matchup both sides must match, so a channel covering every sport
    // can't slip in "Kings vs Sharks" (hockey) on the strength of one name.
    const QStringList sides = title.section(QLatin1Char('|'), 0, 0).split(versus());
    if (sides.size() == 2)
        return anyWord(sides.at(0), keywords) && anyWord(sides.at(1), keywords);
    return anyWord(title, keywords);
}

bool isMatchup(const QString &title)
{
    return versus().match(title).hasMatch();
}

bool isShorts(const QString &watchUrl)
{
    return watchUrl.contains(QLatin1String("/shorts/"));
}

QList<Entry> finalize(QList<Entry> entries)
{
    // Stable: within a day the channel's own order (newest first) stays.
    std::stable_sort(entries.begin(), entries.end(),
              [](const Entry &a, const Entry &b) { return a.date > b.date; });
    QList<Entry> out;
    QSet<QString> seen;
    for (const Entry &e : std::as_const(entries)) {
        if (!seen.contains(e.videoId)) {
            seen.insert(e.videoId);
            out << e;
        }
    }
    return out;
}

} // namespace Highlights

namespace Highlights {

QVariantMap parseStreams(const QByteArray &json)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (root.isEmpty())
        return {};
    // Merged formats (video + audio) are listed under requested_formats;
    // a single stream has its URL at the top level.
    QJsonObject video = root, audio;
    const QJsonArray parts = root.value(QStringLiteral("requested_formats")).toArray();
    if (!parts.isEmpty()) {
        video = parts.at(0).toObject();
        if (parts.size() > 1)
            audio = parts.at(1).toObject();
    }
    const QString url = video.value(QStringLiteral("url")).toString();
    if (!url.startsWith(QLatin1String("https://")) && !url.startsWith(QLatin1String("http://")))
        return {};

    QJsonObject headers = video.value(QStringLiteral("http_headers")).toObject();
    if (headers.isEmpty())
        headers = root.value(QStringLiteral("http_headers")).toObject();
    QStringList lines;
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it) {
        static const QRegularExpression name(QStringLiteral("^[A-Za-z0-9-]{1,64}$"));
        QString value = it.value().toString();
        value.remove(QLatin1Char('\r'));
        value.remove(QLatin1Char('\n'));
        if (name.match(it.key()).hasMatch() && !value.isEmpty() && value.size() <= 1000)
            lines << it.key() + QStringLiteral(": ") + value;
    }
    QString audioUrl = audio.value(QStringLiteral("url")).toString();
    if (!audioUrl.startsWith(QLatin1String("http")))
        audioUrl.clear();
    return {{QStringLiteral("url"), url}, {QStringLiteral("audioUrl"), audioUrl},
            {QStringLiteral("headers"), lines.join(QLatin1Char('\n'))}};
}

} // namespace Highlights
