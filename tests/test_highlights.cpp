// Highlights: title cleaning (no scores), yt-dlp line parsing, the 3-day
// window, sport keyword filtering, and the provider against a stand-in
// yt-dlp (like the wlr-randr stand-in in test_refreshrate).
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTest>

#include "highlights/HighlightCore.h"
#include "highlights/HighlightsProvider.h"

using Highlights::Entry;

namespace {

QString jsonLine(const QString &id, const QString &title, const QDate &date,
                 const QString &url = {}, int durationSec = 600)
{
    const QString u = url.isEmpty() ? "https://www.youtube.com/watch?v=" + id : url;
    return QStringLiteral(R"({"id": "%1", "title": "%2", "upload_date": "%3", "webpage_url": "%4", "duration": %5})")
        .arg(id, title, date.toString("yyyyMMdd"), u).arg(durationSec);
}

Entry parse(const QString &line)
{
    const auto e = Highlights::parseEntry(line);
    Q_ASSERT(e);
    return *e;
}

// Where reely's own yt-dlp copy lives (see HighlightsProvider::userCopyPath).
QString userCopyPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/yt-dlp");
}

// A fake yt-dlp that prints a canned feed to stdout (the listing tests'
// stand-in; installFakeYtdlp only logs arguments, for the updater tests).
bool installFeedYtdlp(const QString &path, const QString &cannedFile)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QStringLiteral("#!/bin/sh\ncat '%1'\n").arg(cannedFile).toUtf8());
    f.close();
    f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    return true;
}

// Writes a fake yt-dlp shell script at `path` that appends its arguments to
// `logPath`, so tests can see exactly how it was invoked.
bool installFakeYtdlp(const QString &path, const QString &logPath)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QStringLiteral("#!/bin/sh\necho \"%1 $@\" >> \"%2\"\n")
                .arg(QFileInfo(path).fileName(), logPath).toUtf8());
    f.close();
    f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup
                     | QFileDevice::ExeOther);
    return true;
}

} // namespace

// The highlight lists reely keeps on disk between runs.
void clearKeptLists()
{
    QStandardPaths::setTestModeEnabled(true);
    for (const char *key : {"nba", "mlb"})
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
                      + QStringLiteral("/reely/highlights-%1.json").arg(QLatin1String(key)));
}

// A fake yt-dlp that prints a canned feed and logs how far it was asked to
// list (--playlist-end) to a file, one line per run.
bool installLoggingFeedYtdlp(const QString &path, const QString &cannedFile, const QString &logPath)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QStringLiteral("#!/bin/sh\n"
                           "end=; prev=\n"
                           "for a; do [ \"$prev\" = --playlist-end ] && end=$a; prev=$a; done\n"
                           "echo \"$end\" >> '%2'\n"
                           "cat '%1'\n").arg(cannedFile, logPath).toUtf8());
    f.close();
    f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    return true;
}

class TestHighlights : public QObject
{
    Q_OBJECT
private slots:
    // Every test starts without lists kept from another.
    void init() { clearKeptLists(); }

    // ---- cleanTitle -------------------------------------------------------

    void cleansGameTimeTitles()
    {
        QCOMPARE(Highlights::cleanTitle(
                     "Boston Celtics vs Oklahoma City Thunder Full Game HIGHLIGHTS | October 12, 2026 | NBA"),
                 QStringLiteral("Boston Celtics vs Oklahoma City Thunder"));
        // A final score disappears; short date after the pipe too.
        QCOMPARE(Highlights::cleanTitle("Miami Heat vs Chicago Bulls 118-112 | 10/12/26 | NBA Highlights"),
                 QStringLiteral("Miami Heat vs Chicago Bulls"));
        QCOMPARE(Highlights::cleanTitle("New York Knicks vs Brooklyn Nets 98\u2013104 Full Game Highlights"),
                 QStringLiteral("New York Knicks vs Brooklyn Nets"));
        // The MLB channel's style: date glued to the boilerplate.
        QCOMPARE(Highlights::cleanTitle("San Diego Padres vs. Los Angeles Dodgers Game Highlights 10/11/26 | MLB"),
                 QStringLiteral("San Diego Padres vs. Los Angeles Dodgers"));
    }

    void cleanTitleHidesEveryScore()
    {
        // One-digit scores (baseball), overtime, extra innings, dates in
        // brackets: none of it may give the result away.
        QCOMPARE(Highlights::cleanTitle("Dodgers vs. Padres 5-3 Game Highlights"),
                 QStringLiteral("Dodgers vs. Padres"));
        QCOMPARE(Highlights::cleanTitle("Celtics vs Knicks (120-115 OT) Full Game Highlights"),
                 QStringLiteral("Celtics vs Knicks"));
        QCOMPARE(Highlights::cleanTitle("Cubs vs. Cardinals 4-3 F/10 Highlights"),
                 QStringLiteral("Cubs vs. Cardinals"));
        QCOMPARE(Highlights::cleanTitle("Yankees vs. Red Sox Game Highlights (10/12/26) | MLB"),
                 QStringLiteral("Yankees vs. Red Sox"));
        QCOMPARE(Highlights::cleanTitle("Heat vs Magic [2OT] 131-128"), QStringLiteral("Heat vs Magic"));
        // A season isn't a score, a date isn't a score, Game 7 stays.
        QCOMPARE(Highlights::cleanTitle("Lakers vs Suns 2025-26 Season Opener"),
                 QStringLiteral("Lakers vs Suns 2025-26 Season Opener"));
        QCOMPARE(Highlights::cleanTitle("Thunder vs Pacers Game 7 Highlights 06-22-2025"),
                 QStringLiteral("Thunder vs Pacers Game 7"));
    }

    void cleanTitleWithoutVersus()
    {
        // No "vs": the first segment still comes through tidy.
        QCOMPARE(Highlights::cleanTitle("NBA Highlights: Top 10 Plays of the Night | October 12, 2026"),
                 QStringLiteral("Top 10 Plays of the Night"));
    }

    // ---- parseEntry -------------------------------------------------------

    void parsesFlatPlaylistLines()
    {
        const QDate today = QDate::currentDate();
        const Entry e = parse(jsonLine("abc123", "Lakers vs Nuggets Full Game Highlights", today));
        QCOMPARE(e.videoId, QStringLiteral("abc123"));
        QCOMPARE(e.title, QStringLiteral("Lakers vs Nuggets"));
        QCOMPARE(e.date, today);
        QCOMPARE(e.watchUrl, QStringLiteral("https://www.youtube.com/watch?v=abc123"));
        QCOMPARE(e.durationSec, 600);
    }

    void parseSkipsUnusableLines()
    {
        const QDate today = QDate::currentDate();
        QVERIFY(!Highlights::parseEntry("this is not json"));
        QVERIFY(!Highlights::parseEntry("{}"));
        // No date at all: the 3-day filter can't judge it.
        QVERIFY(!Highlights::parseEntry(R"({"id": "x", "title": "Mystery Game"})"));
        QVERIFY(!Highlights::parseEntry(
            jsonLine("y", "NA", today))); // yt-dlp prints "NA" for missing titles
        // A cleaned-empty title is skipped too.
        QVERIFY(!Highlights::parseEntry(jsonLine("z", "NBA Highlights | 2026", today)));
    }

    void parseFallsBackToTimestamp()
    {
        // No upload_date: the unix timestamp is used instead. Plain string,
        // no raw literal: moc's lexer mishandles "//" inside R"(...)".
        const auto e = Highlights::parseEntry(QStringLiteral(
            "{\"id\": \"t1\", \"title\": \"A vs B Full Game Highlights\", "
            "\"timestamp\": 1760000000}"));
        QVERIFY(e);
        // 2025-10-09 08:53 UTC is 04:53 in New York; 6 hours back: the 8th.
        QCOMPARE(e->date, QDate(2025, 10, 8));
        QCOMPARE(e->watchUrl, QStringLiteral("https://www.youtube.com/watch?v=t1"));
    }

    // ---- the 3-day window and keywords -------------------------------------

    void recentWindow()
    {
        const QDate today(2026, 10, 12);
        QVERIFY(Highlights::isRecent(today, 3, today));
        QVERIFY(Highlights::isRecent(today.addDays(-2), 3, today));
        QVERIFY(!Highlights::isRecent(today.addDays(-3), 3, today));
        QVERIFY(!Highlights::isRecent(today.addDays(1), 3, today)); // future: no
        QVERIFY(!Highlights::isRecent(QDate(), 3, today));
        // European morning: the US game day is the 12th, the calendar here
        // says the 13th; an upload dated the 13th is in, the 14th isn't.
        QVERIFY(Highlights::isRecent(today.addDays(1), 3, today, today.addDays(1)));
        QVERIFY(!Highlights::isRecent(today.addDays(2), 3, today, today.addDays(1)));
        QVERIFY(!Highlights::isRecent(today.addDays(-3), 3, today, today.addDays(1)));
    }

    void keywordFilterReal()
    {
        const QStringList nba = {"NBA", "Lakers", "Celtics", "Bulls", "Hawks", "Kings", "Spurs", "Heat"};
        QVERIFY(Highlights::matchesKeywords("Boston Celtics vs Chicago Bulls", nba));
        // The league tag alone settles it.
        QVERIFY(Highlights::matchesKeywords("Denver Nuggets vs Minnesota Timberwolves NBA Highlights", nba));
        QVERIFY(Highlights::matchesKeywords("Nuggets vs Wolves | 2025-26 NBA Season", nba));
        QVERIFY(!Highlights::matchesKeywords("New York Rangers vs Boston Bruins NHL Highlights", nba));
        // Whole words: a Seahawks game is not a Hawks game.
        QVERIFY(!Highlights::matchesKeywords("Seahawks vs 49ers Full Game Highlights", nba));
        // Both sides of a matchup must be teams of this league.
        QVERIFY(!Highlights::matchesKeywords("Los Angeles Kings vs San Jose Sharks Highlights", nba));
        QVERIFY(!Highlights::matchesKeywords("Spurs vs Wolves | Premier League", nba));
        QVERIFY(Highlights::matchesKeywords("Atlanta Hawks @ Miami Heat", nba));
        // Not a matchup: one name is enough.
        QVERIFY(Highlights::matchesKeywords("Lakers: best plays of the week", nba));
        // Empty list = accept everything (the MLB channel needs no filter).
        QVERIFY(Highlights::matchesKeywords("New York Rangers vs Boston Bruins NHL Highlights", {}));
    }

    void matchupDetection()
    {
        QVERIFY(Highlights::isMatchup("San Diego Padres vs. Los Angeles Dodgers"));
        QVERIFY(Highlights::isMatchup("Lakers vs Nuggets Full Game Highlights"));
        QVERIFY(Highlights::isMatchup("Yankees @ Red Sox"));
        QVERIFY(!Highlights::isMatchup("Celtics take 3-1 series lead"));
        QVERIFY(!Highlights::isMatchup("Shohei Ohtani hits three home runs"));
        QVERIFY(!Highlights::isMatchup("MLB Tonight: the playoff picture"));
    }

    void gameDayIsTheUsDay()
    {
        // A night game in New York, uploaded after midnight there: still the
        // day it was played. A day game uploaded in the afternoon: that day.
        const qint64 nightUpload = QDateTime(QDate(2026, 10, 13), QTime(4, 30), QTimeZone::utc()).toSecsSinceEpoch();
        QCOMPARE(Highlights::gameDay(nightUpload), QDate(2026, 10, 12));
        const qint64 dayUpload = QDateTime(QDate(2026, 10, 12), QTime(21, 0), QTimeZone::utc()).toSecsSinceEpoch();
        QCOMPARE(Highlights::gameDay(dayUpload), QDate(2026, 10, 12));
    }

    void finalizeSortsAndDedups()
    {
        const QDate today = QDate::currentDate();
        QList<Entry> in = {parse(jsonLine("old", "A vs B", today.addDays(-1))),
                           parse(jsonLine("new", "C vs D", today)),
                           parse(jsonLine("new", "C vs D duplicate", today))};
        const QList<Entry> out = Highlights::finalize(in);
        QCOMPARE(out.size(), 2);
        QCOMPARE(out.at(0).videoId, QStringLiteral("new")); // newest first
        QCOMPARE(out.at(1).videoId, QStringLiteral("old"));
    }

    // ---- the provider against a stand-in yt-dlp ----------------------------

    void providerListsRecentGamesOnly()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();

        QTemporaryDir dir;
        const QString canned = dir.filePath("canned.jsonl");
        QFile out(canned);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
        const QDate today = QDate::currentDate();
        QTextStream ts(&out);
        ts << jsonLine("nba1", "Boston Celtics vs Oklahoma City Thunder Full Game HIGHLIGHTS | "
                               + today.toString("MMMM d, yyyy") + " | NBA", today)
           << "\n";
        ts << jsonLine("nba2", "Los Angeles Lakers vs Denver Nuggets Full Game Highlights", today) << "\n";
        // Wrong sport: filtered out of the NBA feed by the keywords.
        ts << jsonLine("nhl1", "New York Rangers vs Boston Bruins NHL Highlights", today) << "\n";
        // Too old for the 3-day window.
        ts << jsonLine("old1", "Miami Heat vs Chicago Bulls Full Game Highlights", today.addDays(-10)) << "\n";
        // Unusable lines are skipped, not fatal.
        ts << "not json at all\n"
           << R"({"id": "x", "title": "Mystery Game"})" << "\n";
        // Not a game at all (no "vs"): the MLB feed's matchup filter drops it.
        ts << jsonLine("ohtani", "Shohei Ohtani hits three home runs in a historic night", today) << "\n";
        // Duplicate of the first line: deduped.
        ts << jsonLine("nba1", "Boston Celtics vs Oklahoma City Thunder Full Game HIGHLIGHTS", today) << "\n";
        out.close();

        const QString tool = dir.filePath("yt-dlp");
        QFile f(tool);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\ncat '%1'\n").arg(canned).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_YTDLP", tool.toUtf8());

        HighlightsProvider provider;
        QVERIFY(provider.available());
        QVERIFY(provider.nbaEnabled());
        QVERIFY(provider.mlbEnabled());

        QSignalSpy status(&provider, &HighlightsProvider::statusChanged);
        provider.refresh(/*force=*/true);
        QTRY_VERIFY(!provider.nba()->loading());
        QTRY_VERIFY(!provider.mlb()->loading());

        // NBA feed: the two today's games, cleaned and score-free, the
        // hockey game and the old one gone.
        QCOMPARE(provider.nba()->rowCount(), 2);
        QStringList titles;
        for (int i = 0; i < provider.nba()->rowCount(); ++i)
            titles << provider.nba()->index(i).data(HighlightListModel::TitleRole).toString();
        QVERIFY(titles.contains(QStringLiteral("Boston Celtics vs Oklahoma City Thunder")));
        QVERIFY(titles.contains(QStringLiteral("Los Angeles Lakers vs Denver Nuggets")));
        const QModelIndex first = provider.nba()->index(0);
        QVERIFY(!first.data(HighlightListModel::TitleRole).toString().contains(QRegularExpression("\\d{2,3}-\\d{2,3}")));
        QCOMPARE(first.data(HighlightListModel::ThumbUrlRole).toString(),
                 QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg")
                     .arg(first.data(HighlightListModel::VideoIdRole).toString()));
        QVERIFY(first.data(HighlightListModel::WatchUrlRole).toString().startsWith("https://www.youtube.com/watch?v="));

        // MLB feed: no keyword filter on an all-MLB channel, so the hockey
        // clip of today qualifies too; the 10-day-old one still doesn't.
        QCOMPARE(provider.mlb()->rowCount(), 3);
        QCOMPARE(status.count(), 0);
        qunsetenv("REEL_YTDLP");
    }


    // ---- the yt-dlp auto-updater -------------------------------------------

    void updaterUsesAndUpdatesThereelyOwnedCopy()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        qunsetenv("REEL_YTDLP");

        // reely's own copy exists: it is used, and it is what -U runs against.
        QVERIFY(QDir().mkpath(QFileInfo(userCopyPath()).absolutePath()));
        QTemporaryDir logDir;
        const QString log = logDir.filePath("calls");
        QVERIFY(installFakeYtdlp(userCopyPath(), log));

        HighlightsProvider provider;
        QVERIFY(provider.available());
        QVERIFY(provider.updatesManaged());
        QCOMPARE(provider.statusText(), QString());

        provider.checkForUpdate();
        QTRY_VERIFY(QFile::exists(log));
        QFile calls(log);
        QVERIFY(calls.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(calls.readAll()).contains(QStringLiteral("-U")));
    }

    void overrideCopyIsNeverUpdated()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QFile::remove(userCopyPath()); // make sure the reely copy can't win

        QTemporaryDir dir;
        const QString log = dir.filePath("calls");
        const QString fake = dir.filePath("yt-dlp");
        installFakeYtdlp(fake, log);
        qputenv("REEL_YTDLP", fake.toUtf8());

        HighlightsProvider provider;
        QVERIFY(provider.available());
        QVERIFY(!provider.updatesManaged());
        provider.checkForUpdate();
        QTest::qWait(400);
        QVERIFY(!QFile::exists(log)); // the override was never invoked
        qunsetenv("REEL_YTDLP");
    }

    void bootstrapDownloadsTheUserCopy()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        // A fresh box: not even the folder exists yet.
        QDir(QFileInfo(userCopyPath()).absolutePath()).removeRecursively();

        // A "download": a local file served through QNAM's file:// support.
        QTemporaryDir src;
        const QString payload = src.filePath("yt-dlp");
        installFakeYtdlp(payload, src.filePath("calls"));
        qputenv("REEL_YTDLP_DOWNLOAD", QUrl::fromLocalFile(payload).toString().toUtf8());

        // This machine may have a system yt-dlp on PATH; hide PATH so the
        // provider has no choice but to bootstrap its own copy. (The program
        // path is resolved at construction, so restoring afterwards is safe.)
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", QByteArrayLiteral("/nonexistent"));
        HighlightsProvider provider;
        qputenv("PATH", oldPath);
        QVERIFY(!provider.available()); // still downloading at construction
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(userCopyPath()), 5000);
        QVERIFY(QFileInfo(userCopyPath()).isExecutable());
        QVERIFY(provider.available());
        QVERIFY(provider.updatesManaged());
        qunsetenv("REEL_YTDLP_DOWNLOAD");
        QTest::qWait(100); // let the -U fake finish: no "destroyed while running"
    }

    void bootstrapRefusesSomethingElse()
    {
        // A captive portal or proxy answering with a web page: not installed.
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QDir(QFileInfo(userCopyPath()).absolutePath()).removeRecursively();
        QTemporaryDir src;
        const QString page = src.filePath("yt-dlp");
        QFile f(page);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("<html><body>Please sign in to the hotel Wi-Fi</body></html>\n");
        f.close();
        qputenv("REEL_YTDLP_DOWNLOAD", QUrl::fromLocalFile(page).toString().toUtf8());
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", QByteArrayLiteral("/nonexistent"));
        HighlightsProvider provider;
        qputenv("PATH", oldPath);
        QSignalSpy status(&provider, &HighlightsProvider::statusChanged);
        QVERIFY(status.wait(5000));
        QVERIFY(!QFile::exists(userCopyPath()));
        QVERIFY(!provider.available());
        QVERIFY(provider.statusText().contains(QStringLiteral("not a program")));
        qunsetenv("REEL_YTDLP_DOWNLOAD");
    }

    void providerWithoutYtdlpIsUnavailable()
    {
        QStandardPaths::setTestModeEnabled(true);
        // Neither an override nor any copy; the bootstrap download is
        // pointed at nothing, so the provider stays unavailable. The
        // bootstrap test above leaves its copy behind — without this the
        // provider would (correctly) find it and be available.
        QFile::remove(userCopyPath());
        qputenv("REEL_YTDLP_DOWNLOAD", "http://127.0.0.1:1/yt-dlp");
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", QByteArrayLiteral("/nonexistent"));
        HighlightsProvider provider;
        qputenv("PATH", oldPath);
        QVERIFY(!provider.available());
        QVERIFY(!provider.updatesManaged());
        QSignalSpy status(&provider, &HighlightsProvider::statusChanged);
        provider.refresh(true);  // must be a harmless no-op
        provider.checkForUpdate(); // likewise
        QCOMPARE(provider.nba()->rowCount(), 0);
        qunsetenv("REEL_YTDLP_DOWNLOAD");
    }
    void shortsAndShortClipsAreExcluded()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();

        QTemporaryDir dir;
        const QString canned = dir.filePath("canned.jsonl");
        QFile out(canned);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
        const QDate today = QDate::currentDate();
        QTextStream ts(&out);
        // A real game: matchup title, ten minutes.
        ts << jsonLine("game1", "Boston Red Sox vs New York Yankees Game Highlights", today) << "\n";
        // A Short with a matchup-shaped title: the /shorts/ URL outs it.
        ts << jsonLine("short1", "Dodgers vs Giants playoff moments", today,
                       "https://www.youtube.com/shorts/short1", 45)
           << "\n";
        // A short clip on a normal URL: under minDurationSec.
        ts << jsonLine("clip1", "Chicago Cubs vs St. Louis Cardinals quick hits", today, {}, 40) << "\n";
        // Unknown duration is kept (can't judge).
        ts << jsonLine("mystery", "Cleveland Guardians vs Detroit Tigers", today, {}, 0) << "\n";
        out.close();

        const QString tool = dir.filePath("yt-dlp");
        QVERIFY(installFeedYtdlp(tool, canned));
        qputenv("REEL_YTDLP", tool.toUtf8());

        HighlightsProvider provider;
        provider.refresh(true);
        QTRY_VERIFY(!provider.mlb()->loading());

        // Only the real game and the unknown-duration entry survive.
        QCOMPARE(provider.mlb()->rowCount(), 2);
        QStringList ids;
        for (int i = 0; i < provider.mlb()->rowCount(); ++i)
            ids << provider.mlb()->index(i).data(HighlightListModel::VideoIdRole).toString();
        QVERIFY(ids.contains("game1"));
        QVERIFY(ids.contains("mystery"));
        QVERIFY(!ids.contains("short1"));
        QVERIFY(!ids.contains("clip1"));

        // minDurationSec=0 disables the duration filter (the clip returns).
        QSettings().setValue("highlights/minDurationSec", 0);
        HighlightsProvider again;
        again.refresh(true);
        QTRY_VERIFY(!again.mlb()->loading());
        bool clipBack = false;
        for (int i = 0; i < again.mlb()->rowCount(); ++i)
            if (again.mlb()->index(i).data(HighlightListModel::VideoIdRole).toString() == "clip1")
                clipBack = true;
        QVERIFY(clipBack);

        qunsetenv("REEL_YTDLP");
    }

    void bootstrapRetriesUntilItWorks()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QFile::remove(userCopyPath());

        // No system copy (PATH hidden), no network (dead download URL):
        // the provider must keep retrying on its own.
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", QByteArrayLiteral("/nonexistent"));
        qputenv("REEL_YTDLP_DOWNLOAD", "http://127.0.0.1:1/yt-dlp");
        qputenv("REEL_YTDLP_RETRY_MS", "200");

        HighlightsProvider provider;
        QVERIFY(!provider.available());

        // The network (a local file served as the "download") comes up.
        QTemporaryDir src;
        const QString payload = src.filePath("yt-dlp");
        installFeedYtdlp(payload, src.filePath("unused"));
        qputenv("REEL_YTDLP_DOWNLOAD", QUrl::fromLocalFile(payload).toString().toUtf8());

        QTRY_VERIFY(provider.available());
        QVERIFY(QFile::exists(userCopyPath()));
        QVERIFY(QFileInfo(userCopyPath()).isExecutable());

        qunsetenv("REEL_YTDLP_DOWNLOAD");
        qunsetenv("REEL_YTDLP_RETRY_MS");
        qputenv("PATH", oldPath);
    }

    void resolveBuildsStreamUrls()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir dir;
        const QString fake = dir.filePath("yt-dlp");
        QFile f(fake);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArrayLiteral(
            "#!/bin/sh\n"
            "case \" $* \" in\n"
            "  *b[[]vcodec*--dump-json*) echo '{\"url\":\"https://googlevideo.example/one.mp4\"}' ;;\n"
            "  *--dump-json*) echo '{\"id\":\"abc\",\"requested_formats\":["
            "{\"url\":\"https://googlevideo.example/v.mp4\",\"http_headers\":{\"User-Agent\":\"com.google.ios.youtube/20 (visionOS)\",\"Accept\":\"*/*\",\"Bad Name\":\"x\"}},"
            "{\"url\":\"https://googlevideo.example/a.m4a\"}]}' ;;\n"
            "  *) exit 1 ;;\n"
            "esac\n"));
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_YTDLP", fake.toUtf8());

        HighlightsProvider provider;
        QSignalSpy ok(&provider, &HighlightsProvider::streamResolved);
        QSignalSpy bad(&provider, &HighlightsProvider::streamResolveFailed);
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=abc"));
        QVERIFY(ok.wait(5000));
        QCOMPARE(bad.count(), 0);
        const QVariantMap streams = ok.at(0).at(1).toMap();
        QCOMPARE(streams.value("url").toString(), QStringLiteral("https://googlevideo.example/v.mp4"));
        QCOMPARE(streams.value("audioUrl").toString(), QStringLiteral("https://googlevideo.example/a.m4a"));
        // The headers YouTube wants with these URLs (else 403), one per line,
        // and nothing that isn't a proper header name.
        QCOMPARE(streams.value("headers").toString(),
                 QStringLiteral("Accept: */*\nUser-Agent: com.google.ios.youtube/20 (visionOS)"));

        // The second try: one stream with its sound.
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=abc"), true);
        QVERIFY(ok.wait(5000));
        QCOMPARE(ok.at(1).at(1).toMap().value("url").toString(), QStringLiteral("https://googlevideo.example/one.mp4"));
        QVERIFY(ok.at(1).at(1).toMap().value("audioUrl").toString().isEmpty());
        qunsetenv("REEL_YTDLP");
    }

    // yt-dlp that echoes a stream URL named after the video; "slow" videos
    // take two seconds.
    static QString installEchoYtdlp(const QTemporaryDir &dir)
    {
        const QString fake = dir.filePath("yt-dlp");
        QFile f(fake);
        if (!f.open(QIODevice::WriteOnly))
            return {};
        f.write(QByteArrayLiteral(
            "#!/bin/sh\n"
            "for a; do url=$a; done\n"
            "case \"$url\" in *slow*) sleep 2 ;; esac\n"
            "echo \"{\\\"url\\\":\\\"https://v.example/${url##*=}.mp4\\\"}\"\n"));
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        return fake;
    }

    void resolveOnlyTheLatestChoicePlays()
    {
        // Select a slow game, change your mind, select another: the first
        // answer must never arrive (it would play the wrong game).
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir dir;
        qputenv("REEL_YTDLP", installEchoYtdlp(dir).toUtf8());
        HighlightsProvider provider;
        QSignalSpy ok(&provider, &HighlightsProvider::streamResolved);
        QSignalSpy bad(&provider, &HighlightsProvider::streamResolveFailed);
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=slow"));
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=fast"));
        QVERIFY(ok.wait(5000));
        QTest::qWait(2500); // long enough for the slow one, had it lived
        QCOMPARE(ok.count(), 1);
        QCOMPARE(ok.at(0).at(0).toString(), QStringLiteral("https://www.youtube.com/watch?v=fast"));
        QCOMPARE(ok.at(0).at(1).toMap().value("url").toString(), QStringLiteral("https://v.example/fast.mp4"));
        QCOMPARE(bad.count(), 0);

        // Back before it opened: nothing arrives at all.
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=slow"));
        provider.cancelResolve();
        QTest::qWait(2500);
        QCOMPARE(ok.count(), 1);
        QCOMPARE(bad.count(), 0);

        // Nothing to look up: an answer straight away, not silence.
        provider.resolve(QString());
        QCOMPARE(bad.count(), 1);
        qunsetenv("REEL_YTDLP");
    }

    void keywordsWrittenAsAList()
    {
        // nbaKeywords=Lakers, Celtics (unquoted, as the docs show) comes back
        // from QSettings as a list, not text: it must still filter.
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QSettings().setValue("highlights/nbaKeywords", QStringList{"Lakers", " Celtics"});
        QTemporaryDir dir;
        const QString canned = dir.filePath("canned.jsonl");
        QFile out(canned);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
        const QDate today = Highlights::gameDay(QDateTime::currentSecsSinceEpoch());
        out.write(jsonLine("g1", "Celtics vs Lakers Full Game Highlights", today).toUtf8() + "\n");
        out.write(jsonLine("g2", "Rangers vs Bruins Full Game Highlights", today).toUtf8() + "\n");
        out.close();
        const QString tool = dir.filePath("yt-dlp");
        QFile f(tool);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\ncat '%1'\n").arg(canned).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_YTDLP", tool.toUtf8());
        HighlightsProvider provider;
        provider.refresh(true);
        QTRY_VERIFY(!provider.nba()->loading());
        QCOMPARE(provider.nba()->rowCount(), 1);
        QSettings().clear();
        qunsetenv("REEL_YTDLP");
    }

    void failedRefreshKeepsTheList()
    {
        // Listed once, then yt-dlp fails (offline for a moment): the games
        // stay, the reason is shown, and the next visit tries again.
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        QTemporaryDir dir;
        const QString canned = dir.filePath("canned.jsonl");
        QFile out(canned);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
        out.write(jsonLine("g1", "Los Angeles Lakers vs Denver Nuggets Full Game Highlights",
                           QDate::currentDate()).toUtf8() + "\n");
        out.close();
        const QString broken = dir.filePath("broken");
        const QString tool = dir.filePath("yt-dlp");
        QFile f(tool);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\n[ -e '%1' ] && { echo 'network down' >&2; exit 1; }\ncat '%2'\n")
                    .arg(broken, canned).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_YTDLP", tool.toUtf8());

        HighlightsProvider provider;
        provider.refresh(true);
        QTRY_VERIFY(!provider.nba()->loading() && !provider.mlb()->loading());
        QCOMPARE(provider.nba()->rowCount(), 1);

        QFile flag(broken);
        QVERIFY(flag.open(QIODevice::WriteOnly));
        flag.close();
        provider.refresh(true);
        QTRY_VERIFY(provider.statusText().contains(QStringLiteral("network down")));
        QCOMPARE(provider.nba()->rowCount(), 1);          // still listed

        // Not counted as asked: the next ordinary visit refreshes, and recovers.
        QFile::remove(broken);
        provider.refresh();
        QTRY_VERIFY(!provider.nba()->loading() && !provider.mlb()->loading());
        QTRY_VERIFY(provider.statusText().isEmpty());
        qunsetenv("REEL_YTDLP");
    }

    void listsAreKeptAndOnlyTheNewestAreAsked()
    {
        QSettings().clear();
        QTemporaryDir dir;
        const QString canned = dir.filePath("canned.jsonl"), log = dir.filePath("ends.log");
        const QDate today = QDate::currentDate();
        auto writeFeed = [&](const QStringList &lines) {
            QFile out(canned);
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
            out.write(lines.join('\n').toUtf8() + "\n");
        };
        auto runs = [&] {
            QFile in(log);
            if (!in.open(QIODevice::ReadOnly)) return QStringList();
            return QString::fromUtf8(in.readAll()).split('\n', Qt::SkipEmptyParts);
        };
        const QString g1 = jsonLine("g1", "Los Angeles Lakers vs Denver Nuggets Full Game Highlights", today);
        const QString g2 = jsonLine("g2", "Boston Celtics vs Miami Heat Full Game Highlights", today.addDays(-1));
        writeFeed({g1, g2});
        QVERIFY(installLoggingFeedYtdlp(dir.filePath("yt-dlp"), canned, log));
        qputenv("REEL_YTDLP", dir.filePath("yt-dlp").toUtf8());

        // First time: nothing kept, the whole listing (both feeds).
        {
            HighlightsProvider provider;
            QCOMPARE(provider.nba()->rowCount(), 0);
            provider.refresh();
            QTRY_VERIFY(!provider.nba()->loading() && !provider.mlb()->loading());
            QCOMPARE(provider.nba()->rowCount(), 2);
            QCOMPARE(runs(), (QStringList{"150", "150"}));
        }

        // reely starts again: the games are there at once, and YouTube
        // isn't asked again within 15 minutes.
        HighlightsProvider again;
        QCOMPARE(again.nba()->rowCount(), 2);
        QVERIFY(!again.nba()->loading());
        again.refresh();
        QTest::qWait(300);
        QCOMPARE(runs().size(), 2);

        // A new game: only the newest few are asked for, and it joins the
        // ones already known (the list isn't cleared meanwhile).
        writeFeed({jsonLine("g3", "Golden State Warriors vs Phoenix Suns Full Game Highlights", today), g1});
        QSignalSpy resets(again.nba(), &QAbstractItemModel::modelReset);
        again.refresh(true);
        QVERIFY(!again.nba()->loading());
        QTRY_COMPARE(again.nba()->rowCount(), 3);         // g2 is still there
        QCOMPARE(runs().mid(2), (QStringList{"30", "30"}));
        QCOMPARE(resets.count(), 1);

        // Nothing new: no reset, so the focus on the TV stays put.
        again.refresh(true);
        QTRY_COMPARE(runs().size(), 6);
        QTest::qWait(200);
        QCOMPARE(resets.count(), 1);

        // So much new that the newest few don't reach the known ones: the
        // whole listing after all.
        QStringList lots;
        for (int i = 0; i < 5; ++i)
            lots << jsonLine(QStringLiteral("n%1").arg(i), QStringLiteral("Team%1 Lakers vs Celtics Full Game Highlights").arg(i), today);
        writeFeed(lots);
        again.refresh(true);
        QTRY_COMPARE(runs().size(), 10);
        QStringList last = runs().mid(6);
        last.sort();
        QCOMPARE(last, (QStringList{"150", "150", "30", "30"}));

        // Another channel in reely.conf: what was kept for the old one is dropped.
        QSettings().setValue("highlights/nbaUrl", "https://www.youtube.com/@SomeoneElse/videos");
        HighlightsProvider other;
        QCOMPARE(other.nba()->rowCount(), 0);
        QVERIFY(other.mlb()->rowCount() > 0);

        // MLB removed completely, while it was looking for new videos: its
        // list is gone from the screen and the disk, and stays gone.
        const QString kept = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/highlights-%1.json");
        QVERIFY(QFile::exists(kept.arg("mlb")));
        other.refresh(true);
        other.setFeedOn("mlb", false);
        other.forget("mlb");
        QCOMPARE(other.mlb()->rowCount(), 0);
        QTRY_VERIFY(other.nba()->rowCount() > 0);          // that one was finished
        QTest::qWait(300);
        QCOMPARE(other.mlb()->rowCount(), 0);
        QVERIFY(!QFile::exists(kept.arg("mlb")));
        QVERIFY(QFile::exists(kept.arg("nba")));
        other.setFeedOn("mlb", true);                      // added again: looks again
        other.refresh();
        QTRY_VERIFY(other.mlb()->rowCount() > 0);
        qunsetenv("REEL_YTDLP");
    }

    void parseStreamsRejectsJunk()
    {
        QVERIFY(Highlights::parseStreams("").isEmpty());
        QVERIFY(Highlights::parseStreams("not json").isEmpty());
        QVERIFY(Highlights::parseStreams("{\"url\":\"file:\x2f\x2f/etc/passwd\"}").isEmpty());
        const QVariantMap m = Highlights::parseStreams(
            "{\"url\":\"https:\x2f\x2fx.example/v\",\"http_headers\":{\"User-Agent\":\"a\\r\\nX-Evil: 1\"}}");
        QCOMPARE(m.value("headers").toString(), QStringLiteral("User-Agent: aX-Evil: 1"));
    }

    void resolveReportsFailure()
    {
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir dir;
        const QString fake = dir.filePath("yt-dlp");
        QFile f(fake);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArrayLiteral("#!/bin/sh\necho broken 1>&2\nexit 1\n"));
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_YTDLP", fake.toUtf8());

        HighlightsProvider provider;
        QSignalSpy ok(&provider, &HighlightsProvider::streamResolved);
        QSignalSpy bad(&provider, &HighlightsProvider::streamResolveFailed);
        provider.resolve(QStringLiteral("https://www.youtube.com/watch?v=abc"));
        QVERIFY(bad.wait(5000));
        QCOMPARE(ok.count(), 0);
        QVERIFY(bad.at(0).at(1).toString().contains(QStringLiteral("broken")));
        qunsetenv("REEL_YTDLP");
    }

};

QTEST_GUILESS_MAIN(TestHighlights)
#include "test_highlights.moc"
