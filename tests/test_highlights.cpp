// reely's own yt-dlp: fetching it, keeping it up to date, and finding streams.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "highlights/HighlightCore.h"
#include "highlights/HighlightsProvider.h"

namespace {

// Where reely's own yt-dlp copy lives (see HighlightsProvider::userCopyPath).
QString userCopyPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/yt-dlp");
}

// A fake yt-dlp that prints a canned feed to stdout (a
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

class TestHighlights : public QObject
{
    Q_OBJECT
private slots:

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
        provider.checkForUpdate(); // must be a harmless no-op
        qunsetenv("REEL_YTDLP_DOWNLOAD");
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
