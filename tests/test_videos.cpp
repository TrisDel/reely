// The video apps: YouTube through a stand-in yt-dlp (what it's asked, what is
// shown and left out, complaints in plain words), and what VideoHub keeps:
// followed channels and their new videos, Watch later, positions, search.
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "videos/VideoHub.h"
#include "videos/YouTubeSource.h"

namespace {
const QString kChan = QStringLiteral("UCabcdefghijklmnopqrstuv");
const QString kChan2 = QStringLiteral("UC0123456789012345678901");

QByteArray line(const QString &id, const QString &title, qint64 at = 1000, const QJsonObject &more = {})
{
    QJsonObject o{{"id", id}, {"title", title}, {"url", "https://www.youtube.com/watch?v=" + id}, {"duration", 600.0},
                  {"timestamp", at}, {"channel", "Slow Rails"}, {"channel_id", kChan}};
    for (auto it = more.begin(); it != more.end(); ++it)
        o.insert(it.key(), it.value());
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}
QString vid(int n) { return QStringLiteral("video%1").arg(n, 6, 10, QLatin1Char('0')); }
} // namespace

class TestVideos : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString path(const char *name) const { return m_dir.filePath(QLatin1String(name)); }
    void write(const char *name, const QByteArray &data, bool exec = false)
    {
        QFile f(path(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
        if (exec)
            f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
    }
    QByteArray read(const char *name) const
    {
        QFile f(path(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    // Logs its arguments; answers by the last one (search, or a channel).
    void installYtdlp()
    {
        write("yt-dlp", QStringLiteral("#!/bin/sh\necho \"$*\" >> '%1/log'\n"
            "for last; do :; done\ncase \"$last\" in\n"
            "  *slowquery*) sleep 3; cat '%1/search' ;;\n  ytsearch*nothere*) exit 0 ;;\n"
            "  ytsearch*blocked*) echo \"ERROR: Sign in to confirm you're not a bot\" >&2; exit 1 ;;\n"
            "  ytsearch*) cat '%1/search' ;;\n  *%2/videos) cat '%1/chan2' ;;\n"
            "  *@gone/videos) echo 'ERROR: HTTP Error 404: Not Found' >&2; exit 1 ;;\n"
            "  *) cat '%1/chan' ;;\nesac\n").arg(m_dir.path(), kChan2).toUtf8(), true);
    }
    VideoHub *hub()
    {
        auto *h = new VideoHub(this);
        h->addSource(new YouTubeSource([this] { return path("yt-dlp"); }));
        return h;
    }
    static QStringList keys(const QVariantList &videos)
    {
        QStringList out;
        for (const QVariant &v : videos)
            out << v.toMap().value("id").toString();
        return out;
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("reely");
        QCoreApplication::setApplicationName("reely");
        QStandardPaths::setTestModeEnabled(true);
    }
    void init()
    {
        QFile::remove(VideoHub::storePath());
        QFile::remove(VideoHub::cachePath());
        QSettings().remove("videos");
        QFile::remove(path("log"));
        installYtdlp();
        write("search", line(vid(1), "Night train") + line(vid(2), "Bread"));
        write("chan", line(vid(1), "Night train", 3000) + line(vid(2), "Bread", 1000));
        write("chan2", line(vid(3), "Radio", 2000, {{"channel", "Bench Notes"}, {"channel_id", kChan2}}));
    }
    void cleanup() { qDeleteAll(findChildren<VideoHub *>()); }

    void parsing()
    {
        QVariantMap v = YouTubeSource::parseVideo(line(vid(1), " Night train "));
        QCOMPARE(v.value("key").toString(), "youtube:" + vid(1));
        QCOMPARE(v.value("title").toString(), QStringLiteral("Night train"));
        QCOMPARE(v.value("channelId").toString(), kChan);
        QCOMPARE(v.value("durationSec").toInt(), 600);
        // A channel's own listing: the name is on the list, not the video.
        v = YouTubeSource::parseVideo(line(vid(1), "x", 1, {{"channel", QJsonValue()}, {"channel_id", QJsonValue()},
                                                          {"playlist_channel", "Bench"}, {"playlist_channel_id", kChan2}}));
        QCOMPARE(v.value("channel").toString(), QStringLiteral("Bench"));
        QCOMPARE(v.value("channelId").toString(), kChan2);
        QVERIFY(YouTubeSource::parseVideo(line(vid(1), "x", 1, {{"live_status", "is_live"}})).value("live").toBool());
        // Left out.
        QVERIFY(YouTubeSource::parseVideo(line(vid(1), "x", 1, {{"url", "https://www.youtube.com/shorts/" + vid(1)}})).isEmpty());
        QVERIFY(YouTubeSource::parseVideo(line(vid(1), "x", 1, {{"live_status", "is_upcoming"}})).isEmpty());
        QVERIFY(YouTubeSource::parseVideo(line(vid(1), "x", 1, {{"availability", "subscriber_only"}})).isEmpty());
        QVERIFY(YouTubeSource::parseVideo(line(kChan, "a channel")).isEmpty());
        QVERIFY(YouTubeSource::parseVideo("not json").isEmpty());
    }

    void channelNames()
    {
        const YouTubeSource s({});
        QCOMPARE(s.channelFromText("@slowrails"), QStringLiteral("@slowrails"));
        QCOMPARE(s.channelFromText(" slowrails "), QStringLiteral("@slowrails"));
        QCOMPARE(s.channelFromText("https://www.youtube.com/@slowrails/videos"), QStringLiteral("@slowrails"));
        QCOMPARE(s.channelFromText("youtube.com/channel/" + kChan + "?x=1"), kChan);
        QCOMPARE(s.channelFromText(kChan), kChan);
        for (const char *bad : {"", "--exec=reboot", "two words", "https://example.com/@x", "@a/../b", "@a b"})
            QVERIFY2(s.channelFromText(bad).isEmpty(), bad);
    }

    void searching()
    {
        VideoHub *h = hub();
        QSignalSpy changed(h, &VideoHub::searchChanged);
        h->search("youtube", "--exec night  train");
        QVERIFY(h->searching());
        QTRY_VERIFY(!h->searching());
        QCOMPARE(keys(h->results()), (QStringList{vid(1), vid(2)}));
        // What was typed comes after "--": never an option.
        QVERIFY2(read("log").contains(" -- ytsearch24:--exec night train"), read("log").constData());
        h->search("youtube", "nothere");
        QTRY_VERIFY(!h->searching());
        QVERIFY(h->results().isEmpty() && h->searchError().isEmpty());
        h->search("youtube", "blocked");
        QTRY_VERIFY(!h->searching());
        QVERIFY2(h->searchError().contains("Try again later"), qPrintable(h->searchError()));
        // A newer search replaces one still running.
        h->search("youtube", "slowquery");
        h->search("youtube", "nothere");
        QTRY_VERIFY(!h->searching());
        QTest::qWait(300);
        QVERIFY(h->results().isEmpty());
        h->search("youtube", "");
        QVERIFY(!h->searching());
    }

    void withoutYtdlp()
    {
        VideoHub h;
        h.addSource(new YouTubeSource([] { return QString(); }));
        h.search("youtube", "x");
        QTRY_VERIFY(!h.searching());
        QVERIFY(!h.searchError().isEmpty());
    }

    void followingAndNew()
    {
        VideoHub *h = hub();
        QVERIFY(h->homeRows("youtube").isEmpty());
        h->setFollowed("youtube", kChan, "Slow Rails", true);
        h->setFollowed("youtube", "../../x", "Bad", true);     // not a channel
        QTRY_VERIFY(!h->refreshing());
        QString name, error;
        h->followText("youtube", kChan2, [&](const QString &n, const QString &e) { name = n; error = e; });
        QTRY_COMPARE(name, QStringLiteral("Bench Notes"));
        QCOMPARE(h->channels().size(), 2);
        // Newest first over both channels; a row per channel.
        QVariantMap row = h->homeRows("youtube").first().toMap();
        QCOMPARE(row.value("id").toString(), QStringLiteral("new"));
        QCOMPARE(keys(row.value("videos").toList()), (QStringList{vid(1), vid(3), vid(2)}));
        QCOMPARE(h->channelRows("youtube").size(), 2);
        // Asked a moment ago: not again, unless forced. Also after a restart.
        const qsizetype asked = read("log").count('\n');
        h->refresh("youtube");
        QVERIFY(!h->refreshing());
        VideoHub *again = hub();
        QCOMPARE(again->channels().size(), 2);
        QCOMPARE(again->homeRows("youtube").size(), 1);
        again->refresh("youtube");
        QVERIFY(!again->refreshing());
        QCOMPARE(read("log").count('\n'), asked);
        again->refresh("youtube", true);
        QVERIFY(again->refreshing());
        QTRY_VERIFY(!again->refreshing());
        QCOMPARE(read("log").count('\n'), asked + 2);
        // A failing channel says why.
        h->followText("youtube", "@gone", [&](const QString &, const QString &e) { error = e; });
        QTRY_VERIFY2(error.contains("doesn't know"), qPrintable(error));
        QCOMPARE(h->channels().size(), 2);
        again->setFollowed("youtube", kChan, {}, false);
        QCOMPARE(again->channelRows("youtube").size(), 1);
        QCOMPARE(hub()->channels().size(), 1);
    }

    void laterAndPositions()
    {
        VideoHub *h = hub();
        const QVariantMap v = YouTubeSource::parseVideo(line(vid(1), "Night train"));
        const QString key = v.value("key").toString();
        h->setLater(v, true);
        h->setLater(v, true);
        QCOMPARE(h->laterRows("youtube").first().toMap().value("videos").toList().size(), 1);
        h->savePosition(v, 10, 600);            // hardly begun
        QCOMPARE(h->position(key), 0);
        h->savePosition(v, 300, 600);
        QCOMPARE(h->position(key), 300);
        VideoHub *again = hub();
        QVERIFY(again->isLater(key));
        QCOMPARE(again->position(key), 300);
        QCOMPARE(again->homeRows("youtube").first().toMap().value("id").toString(), QStringLiteral("continue"));
        QCOMPARE(again->laterRows("youtube").first().toMap().value("videos").toList().first().toMap().value("progress").toDouble(), 0.5);
        again->savePosition(v, 590, 600);       // the end: done with it
        QCOMPARE(again->position(key), 0);
        again->setLater(v, false);
        QVERIFY(again->homeRows("youtube").isEmpty());
        // Not a video: nothing kept.
        again->setLater({{"key", "youtube:x"}, {"watchUrl", "file:///etc/passwd"}}, true);
        QVERIFY(again->laterRows("youtube").isEmpty());
    }

    void appsAndPhone()
    {
        VideoHub *h = hub();
        QCOMPARE(h->apps().size(), 1);
        QVERIFY(h->setAppOn("youtube", false));
        QVERIFY(!h->setAppOn("nope", false));
        QVERIFY(h->apps().isEmpty());
        QVERIFY(hub()->apps().isEmpty());
        // Only what was handed out can be played from the phone.
        QSignalSpy play(h, &VideoHub::playRequested);
        QVERIFY(!h->playOnTv("youtube:" + vid(1)));
        QVariantList got;
        h->webSearch("youtube", "train", [&](const QVariantList &videos, const QString &) { got = videos; });
        QTRY_COMPARE(got.size(), 2);
        QVERIFY(h->playOnTv("youtube:" + vid(1)));
        QCOMPARE(play.first().first().toMap().value("title").toString(), QStringLiteral("Night train"));
        h->setAppOn("youtube", true);
    }
};

QTEST_GUILESS_MAIN(TestVideos)
#include "test_videos.moc"
