// The video apps: YouTube through a stand-in yt-dlp (what it's asked, what is
// shown and left out, complaints in plain words), and what VideoHub keeps:
// followed channels and their new videos, Watch later, positions, search.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "videos/VideoHub.h"
#include "videos/PeerTubeSource.h"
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

    // Subscriptions brought from YouTube: many at once, in their order, the
    // ones followed already and the ones that aren't channels counted apart,
    // and no more than there's room for.
    void followMany()
    {
        VideoHub h;
        h.addSource(new YouTubeSource([] { return QString(); }));
        const auto id = [](int n) { return QStringLiteral("UC%1").arg(n, 22, 10, QLatin1Char('0')); };
        h.setFollowed("youtube", id(1), "One", true);
        QVariantList list{QVariantMap{{"id", id(2)}, {"name", "  Two  "}}, QVariantMap{{"id", id(1)}, {"name", "One"}},
                          QVariantMap{{"id", "../x"}, {"name", "Bad"}}, QVariantMap{{"id", id(3)}, {"name", ""}}};
        QVariantMap r = h.followMany("youtube", list);
        QCOMPARE(r["added"].toInt(), 2);
        QCOMPARE(r["already"].toInt(), 1);
        QCOMPARE(r["wrong"].toInt(), 1);
        const QVariantList c = h.channels("youtube");
        QCOMPARE(c.size(), 3);
        QCOMPARE(c[0].toMap()["name"].toString(), QStringLiteral("Two"));     // the file's order, first
        QCOMPARE(c[1].toMap()["name"].toString(), id(3));                    // no name: its id
        list.clear();
        for (int n = 10; n < 140; ++n)
            list << QVariantMap{{"id", id(n)}, {"name", QString::number(n)}};
        r = h.followMany("youtube", list);
        QCOMPARE(r["added"].toInt(), 97);
        QCOMPARE(r["full"].toInt(), 33);
        QCOMPARE(h.channels("youtube").size(), 100);
        QCOMPARE(h.followMany("nothing", list)["wrong"].toInt(), 130);       // an app that isn't there
        for (const QVariant &x : h.channels("youtube"))
            h.setFollowed("youtube", x.toMap()["id"].toString(), {}, false);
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
        // Removed completely: all of it goes, of this app only.
        const QVariantMap other{{"key", "peertube:p"}, {"app", "peertube"}, {"title", "P"}, {"watchUrl", "https://t/p"}};
        again->setLater(v, true);
        again->setLater(other, true);
        again->savePosition(v, 300, 600);
        again->savePosition(other, 300, 600);
        again->setFollowed("youtube", kChan, "Slow Rails", true);
        QCOMPARE(again->kept("youtube"), (QVariantMap{{"channels", 1}, {"later", 1}, {"started", 1}}));
        QVERIFY(again->setAppOn("youtube", false));
        again->forget("youtube");                          // its channel is being asked right now
        QTest::qWait(500);
        again->savePosition(v, 400, 600);                  // it was still playing
        for (VideoHub *x : {again, hub()}) {               // also after a restart
            QCOMPARE(x->kept("youtube"), (QVariantMap{{"channels", 0}, {"later", 0}, {"started", 0}}));
            QVERIFY(x->homeRows("youtube").isEmpty());
            QVERIFY(x->known(key).isEmpty());
            QVERIFY(x->isLater("peertube:p"));
            QCOMPARE(x->position("peertube:p"), 300);
        }
        QVERIFY(again->setAppOn("youtube", true));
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

    // ---- PeerTube, against tests/fake_peertube.py ---------------------------

    void peertubeNames()
    {
        const PeerTubeSource p;
        QCOMPARE(p.channelFromText("slow_rails@Tube.Example.org"), QStringLiteral("slow_rails@tube.example.org"));
        QCOMPARE(p.channelFromText(" @slow_rails@tube.example.org "), QStringLiteral("slow_rails@tube.example.org"));
        QCOMPARE(p.channelFromText("https://tube.example.org/c/slow_rails/videos?s=1"), QStringLiteral("slow_rails@tube.example.org"));
        QCOMPARE(p.channelFromText("https://tube.example.org/video-channels/bench@video.other.net"), QStringLiteral("bench@video.other.net"));
        // Nothing on the home network, no addresses, nothing odd.
        for (const char *bad : {"", "slow_rails", "a@localhost", "a@192.0.2.7", "a@box.local", "a@router.lan", "a@tube.example.org:8080",
                                "a@tube.example.org/x", "../b@tube.example.org", "a b@tube.example.org", "a@[::1]", "a@0x7f.1"})
            QVERIFY2(p.channelFromText(bad).isEmpty(), bad);
    }

    void peertubeStreams()
    {
        auto file = [](int height, const char *url, bool sound = true) {
            return QJsonObject{{"resolution", QJsonObject{{"id", height}}}, {"fileUrl", url}, {"hasAudio", sound}, {"hasVideo", height > 0}};
        };
        auto video = [](const QJsonArray &files, const QJsonArray &hls) {
            return QJsonObject{{"files", files}, {"streamingPlaylists", QJsonArray{QJsonObject{{"playlistUrl", "https://t/m.m3u8"}, {"files", hls}}}}};
        };
        auto url = [](const QVariantMap &m) { return m.value("url").toString(); };
        const QString list = QStringLiteral("https://t/m.m3u8");
        const QJsonArray all{file(2160, "https://t/2160"), file(480, "https://t/480"), file(1080, "https://t/1080")};
        // Ordinary files play as they are.
        QCOMPARE(url(PeerTubeSource::streams(video(all, {}), false)), QStringLiteral("https://t/1080"));
        QCOMPARE(url(PeerTubeSource::streams(video({file(2160, "https://t/2160"), file(1440, "https://t/1440")}, {}), false)), QStringLiteral("https://t/1440"));
        QCOMPARE(url(PeerTubeSource::streams(video(all, {}), true)), list);          // that didn't play: the playlist
        // The playlist's own files are in pieces: never by themselves (it
        // took minutes to open one), sound apart or not.
        QCOMPARE(url(PeerTubeSource::streams(video({}, all), false)), list);
        QCOMPARE(url(PeerTubeSource::streams(video({}, {file(720, "https://t/720", false), file(0, "https://t/a")}), false)), list);
        QCOMPARE(url(PeerTubeSource::streams(video({}, all), true)), list);
        QCOMPARE(url(PeerTubeSource::streams(video({}, {}), false)), list);
        // The sharper of the two.
        QCOMPARE(url(PeerTubeSource::streams(video({file(360, "https://t/360")}, all), false)), list);
        QCOMPARE(url(PeerTubeSource::streams(video({file(360, "https://t/360")}, all), true)), QStringLiteral("https://t/360"));
        QCOMPARE(url(PeerTubeSource::streams(video(all, all), false)), QStringLiteral("https://t/1080"));
        // No playlist at all: then a piece after all.
        QJsonObject bare = video({}, all);
        bare["streamingPlaylists"] = QJsonArray{QJsonObject{{"files", all}}};
        QCOMPARE(url(PeerTubeSource::streams(bare, false)), QStringLiteral("https://t/1080"));
        // Up to 1080 lines, by how many bits a second that is.
        QJsonArray sized;
        for (const auto &[height, size] : {std::pair{2160, 100e6}, {1080, 25e6}, {480, 5e6}}) {
            QJsonObject f = file(height, "https://t/x");
            f["size"] = size;
            sized.append(f);
        }
        QJsonObject timed = video({}, sized);
        timed["duration"] = 100;
        QCOMPARE(PeerTubeSource::streams(timed, false).value("bitrate").toLongLong(), 5000000LL);   // between 2 and 8 million
        sized.removeFirst();
        timed["streamingPlaylists"] = QJsonArray{QJsonObject{{"playlistUrl", list}, {"files", sized}}};
        QCOMPARE(PeerTubeSource::streams(timed, false).value("bitrate").toLongLong(), 0LL);
        QVERIFY(PeerTubeSource::streams({}, false).isEmpty());
    }

    void peertube()
    {
        QProcess sites;
        QString log;
        sites.start("python3", {QStringLiteral(REEL_TEST_DIR "/fake_peertube.py")});
        QVERIFY(sites.waitForReadyRead(5000));
        qputenv("REEL_PEERTUBE", "http://127.0.0.1:" + sites.readLine().trimmed().mid(5));
        connect(&sites, &QProcess::readyReadStandardOutput, &sites, [&] { log += QString::fromUtf8(sites.readAllStandardOutput()); });
        VideoHub h;
        h.addSource(new PeerTubeSource);
        // The first page isn't empty before you follow anyone.
        h.refresh("peertube");
        QTRY_COMPARE(h.homeRows("peertube").size(), 1);
        QCOMPARE(h.homeRows("peertube").first().toMap().value("title").toString(), QStringLiteral("New on Framatube"));
        // Searching: without sensitive ones, home addresses and nameless ones.
        h.search("peertube", "träin & co");
        QTRY_VERIFY(!h.searching());
        QCOMPARE(h.results().size(), 3);
        QVERIFY2(log.contains("träin & co") && log.contains("\"nsfw\": \"false\""), qPrintable(log));
        const QVariantMap first = h.results().first().toMap();
        QCOMPARE(first.value("channelId").toString(), QStringLiteral("slow_rails@tube.example.org"));
        QCOMPARE(first.value("thumbUrl").toString(), QStringLiteral("https://tube.example.org/lazy-static/1.jpg"));
        QCOMPARE(first.value("durationSec").toInt(), 601);
        QVERIFY(first.value("timestamp").toLongLong() > 1700000000);
        QVERIFY(h.results().at(2).toMap().value("live").toBool());
        h.search("peertube", "nothere");
        QTRY_VERIFY(!h.searching());
        QVERIFY(h.results().isEmpty() && h.searchError().isEmpty());
        h.search("peertube", "broken");
        QTRY_VERIFY(!h.searchError().isEmpty());
        // Following: from its address, then its new videos.
        QString name, error;
        h.followText("peertube", "https://tube.example.org/c/slow_rails", [&](const QString &n, const QString &e) { name = n; error = e; });
        QTRY_COMPARE(name, QStringLiteral("Slow Rails"));
        QVERIFY(h.isFollowed("peertube", "slow_rails@tube.example.org"));
        QCOMPARE(h.homeRows("peertube").first().toMap().value("videos").toList().size(), 2);
        h.followText("peertube", "nobody@tube.example.org", [&](const QString &, const QString &e) { error = e; });
        QTRY_VERIFY(error.contains("doesn't exist"));
        // Watch later keeps it; playing asks its own site.
        h.setLater(first, true);
        QVERIFY(h.isLater(first.value("key").toString()));
        QSignalSpy ok(&h, &VideoHub::streamResolved), failed(&h, &VideoHub::streamResolveFailed);
        QVERIFY(h.resolve(first));
        QVERIFY(ok.wait(4000));
        QVERIFY(ok.first().at(1).toMap().value("url").toString().endsWith("h=1080"));
        QVERIFY(h.resolve(h.results().isEmpty() ? QVariantMap{{"app", "peertube"}, {"id", first.value("id").toString().replace("00000001-", "00000002-").replace("000000000001@", "000000000002@")}, {"watchUrl", "https://x/2"}} : first));
        QVERIFY(failed.wait(4000));                         // a file on the box: no
        QVERIFY(h.resolve({{"app", "peertube"}, {"id", "x@localhost"}, {"watchUrl", "https://x/3"}}));
        QVERIFY(failed.wait(1000));
        QVERIFY(!h.resolve({{"app", "youtube"}}));          // yt-dlp's
        sites.kill();
        sites.waitForFinished();
        qunsetenv("REEL_PEERTUBE");
    }
};

QTEST_GUILESS_MAIN(TestVideos)
#include "test_videos.moc"
