// Runs the real LibraryClient against tests/fake_jellyfin.py.
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QNetworkDatagram>
#include <QUdpSocket>

#include <algorithm>

#include "library/LibraryClient.h"

// A second fake Jellyfin, with a name and a token of its own.
struct Second {
    QProcess proc;
    QString url, log;
};
static bool startSecond(Second &s)
{
    s.proc.setProgram("python3");
    s.proc.setArguments({QStringLiteral(REEL_TEST_DIR "/fake_jellyfin.py"),
                         "--name", "Grandma's Jellyfin", "--token", "tok456"});
    s.proc.start();
    if (!s.proc.waitForReadyRead(5000))
        return false;
    const QByteArray line = s.proc.readLine().trimmed();
    if (!line.startsWith("PORT "))
        return false;
    s.url = "http://127.0.0.1:" + line.mid(5);
    QObject::connect(&s.proc, &QProcess::readyReadStandardOutput, &s.proc,
                     [&s] { s.log += QString::fromUtf8(s.proc.readAllStandardOutput()); });
    return true;
}


class TestClient : public QObject
{
    Q_OBJECT

    QProcess m_server;
    QString m_url;
    QString m_serverLog;
    LibraryClient *m_client = nullptr;

    static ItemListModel *rowModel(HomeModel *home, const QString &title)
    {
        for (int i = 0; i < home->rowCount(); ++i) {
            const QModelIndex idx = home->index(i);
            if (home->data(idx, HomeModel::TitleRole).toString() == title)
                return home->data(idx, HomeModel::ItemsRole).value<ItemListModel *>();
        }
        return nullptr;
    }

private slots:
    void discoveryAsksThisMachineToo()
    {
        // A Jellyfin on the same machine behind a firewall that drops
        // broadcasts (the panel's): asked directly on 127.0.0.1, it answers.
        QUdpSocket server;
        if (!server.bind(QHostAddress::LocalHost, 7359))
            QSKIP("port 7359 is taken here");
        connect(&server, &QUdpSocket::readyRead, &server, [&server] {
            while (server.hasPendingDatagrams()) {
                const QNetworkDatagram d = server.receiveDatagram();
                if (d.data() == "who is JellyfinServer?")
                    server.writeDatagram(d.makeReply(
                        QByteArrayLiteral("{\"Address\":\"http:/" "/127.0.0.1:8096\",\"Id\":\"local1\","
                                          "\"Name\":\"On this box\"}")));
            }
        });
        LibraryClient client;
        QSignalSpy found(&client, &LibraryClient::discoveredServersChanged);
        client.discoverServers();
        // Jellyfin ones only: the Plex test running alongside may answer too.
        auto jellyfins = [&client] {
            QVariantList out;
            for (const QVariant &v : client.discoveredServers())
                if (v.toMap().value("kind").toString() == QLatin1String("jellyfin"))
                    out << v;
            return out;
        };
        QTRY_COMPARE(jellyfins().size(), 1);
        QCOMPARE(jellyfins().at(0).toMap().value("name").toString(), QStringLiteral("On this box"));
        // Asking again doesn't list it twice.
        client.discoverServers();
        QTest::qWait(300);
        QCOMPARE(jellyfins().size(), 1);
    }

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // keep QSettings away from the real config
        m_server.setProgram("python3");
        m_server.setArguments({QStringLiteral(REEL_TEST_DIR "/fake_jellyfin.py")});
        m_server.start();
        QVERIFY(m_server.waitForReadyRead(5000));
        const QByteArray line = m_server.readLine().trimmed();
        QVERIFY2(line.startsWith("PORT "), line.constData());
        m_url = "http://127.0.0.1:" + line.mid(5);
        connect(&m_server, &QProcess::readyReadStandardOutput, this,
                [this] { m_serverLog += QString::fromUtf8(m_server.readAllStandardOutput()); });
        QSettings().remove("home/recentlyAdded");
        QSettings().remove("servers");   // start clean
        QSettings().remove("session");
        m_client = new LibraryClient(this);
    }

    void cleanupTestCase()
    {
        m_server.kill();
        m_server.waitForFinished();
    }

    void login()
    {
        QSignalSpy session(m_client, &LibraryClient::sessionChanged);
        m_client->login(m_url, "tester", "secret");
        QTRY_VERIFY(m_client->loggedIn());
        QCOMPARE(m_client->userName(), QStringLiteral("tester"));
    }

    void playbackPreferencesFromProfile()
    {
        const QVariantMap p = m_client->playbackPreferences();
        QCOMPARE(p.value("audioLanguage").toString(), QStringLiteral("eng"));
        QCOMPARE(p.value("subtitleLanguage").toString(), QStringLiteral("nld"));
        QCOMPARE(p.value("subtitleMode").toString(), QStringLiteral("Smart"));
        QCOMPARE(p.value("playDefaultAudioTrack").toBool(), false);
    }

    QVariantMap prepare(const QString &id, bool forceTranscode = false)
    {
        QSignalSpy ready(m_client, &LibraryClient::playbackReady);
        m_client->preparePlayback(id, forceTranscode);
        if (!ready.wait(5000))
            return {};
        return ready.at(0).at(1).toMap();
    }

    void directPlayWhenSupported()
    {
        // H.264 is always played as-is.
        const QVariantMap info = prepare("m2");
        QCOMPARE(info.value("method").toString(), QStringLiteral("DirectPlay"));
        QVERIFY(info.value("url").toString().startsWith(m_url + "/Videos/m2/stream?static=true&mediaSourceId=src-m2"));
        QVERIFY(info.value("url").toString().contains("playSessionId="));
    }

    void transcodeWhenNot()
    {
        // ProRes: nothing plays that directly; the server converts it.
        const QVariantMap info = prepare("m3");
        QCOMPARE(info.value("method").toString(), QStringLiteral("Transcode"));
        QVERIFY(info.value("url").toString().startsWith(m_url + "/videos/m3/master.m3u8"));
        // Its embedded text subtitle comes as a separate file when transcoding.
        const QVariantList subs = info.value("externalSubtitles").toList();
        QCOMPARE(subs.size(), 1);
        QVERIFY(subs.at(0).toMap().value("url").toString().contains("/Subtitles/2/"));

        // Reports carry the session; stopping ends the server's transcode.
        m_client->reportStart("m3", 0);
        m_client->reportStopped("m3", 0); // at 0 s: doesn't land in Continue Watching
        QTRY_VERIFY(m_serverLog.contains("ENCODING STOPPED ps"));
        QVERIFY(m_serverLog.contains("REPORT /Sessions/Playing Transcode ps"));
    }

    void forcedTranscodeAfterDirectPlayFails()
    {
        const QVariantMap info = prepare("m2", /*forceTranscode=*/true);
        QCOMPARE(info.value("method").toString(), QStringLiteral("Transcode"));
    }

    void externalSubtitles()
    {
        const QVariantMap info = prepare("m1");
        const QVariantList subs = info.value("externalSubtitles").toList();
        // The two external files; when this machine has no HEVC decoder the
        // film is transcoded and its embedded subtitle comes as a file too.
        QCOMPARE(subs.size(), info.value("method").toString() == "Transcode" ? 3 : 2);
        QVariantMap nl, forced;
        for (const QVariant &v : subs) {
            const QVariantMap s = v.toMap();
            if (s.value("lang") == "nld") nl = s;
            if (s.value("title") == "Forced") forced = s;
        }
        QCOMPARE(nl.value("lang").toString(), QStringLiteral("nld"));
        QCOMPARE(nl.value("title").toString(), QStringLiteral("Netflix"));
        QVERIFY(nl.value("url").toString().startsWith(m_url + "/Videos/m1/src-m1/Subtitles/3/"));
        QVERIFY(forced.value("url").toString().contains("/Subtitles/4/"));
        // A failing lookup still answers, so playback starts.
        const QVariantMap missing = prepare("does-not-exist");
        QCOMPARE(missing.value("method").toString(), QStringLiteral("DirectPlay"));
    }

    void peopleAndSimilar()
    {
        ItemDetails *d = m_client->details("m1");
        QTRY_COMPARE(d->people()->rowCount(), 3); // 2 actors + director; producer left out
        QCOMPARE(d->people()->get(0).value("name").toString(), QStringLiteral("Amy Adams"));
        QCOMPARE(d->people()->get(0).value("subtitle").toString(), QStringLiteral("Louise Banks"));
        QCOMPARE(d->people()->get(2).value("subtitle").toString(), QStringLiteral("Director"));
        QVERIFY(d->people()->get(0).value("posterUrl").toString().contains("/Items/p1/Images/Primary"));
        QVERIFY(d->people()->get(1).value("posterUrl").toString().isEmpty());
        QTRY_COMPARE(d->similar()->rowCount(), 2);
        delete d;
    }

    void restoredSessionLoadsProfile()
    {
        // A second client starts from the saved session and fetches /Users/Me.
        LibraryClient again;
        QVERIFY(again.loggedIn());
        QTRY_COMPARE(again.playbackPreferences().value("subtitleMode").toString(), QStringLiteral("Smart"));
    }

    void search()
    {
        QSignalSpy spy(m_client, &LibraryClient::searchChanged);
        m_client->search("arr");
        QVERIFY(m_client->searching());
        QTRY_VERIFY(!m_client->searching() && m_client->searchMovies()->rowCount() > 0);
        QCOMPARE(m_client->searchMovies()->get(0).value("name").toString(), QStringLiteral("Arrival"));
        QCOMPARE(m_client->searchShows()->rowCount(), 0);
        const QVariantList summary = m_client->searchSummary();
        QVERIFY(!summary.isEmpty());
        QCOMPARE(summary.first().toMap().value("title").toString(), QStringLiteral("Arrival"));
        QVERIFY(summary.first().toMap().value("sub").toString().startsWith("2016"));

        // Typing on: only the newest search counts.
        m_client->search("zzz-nothing");
        QTRY_VERIFY(!m_client->searching());
        QCOMPARE(m_client->searchMovies()->rowCount(), 0);
        m_client->search("");
        QCOMPARE(m_client->searchText(), QString());

        // Recent searches: newest first, no repeats, at most six.
        QSettings().remove("search/recent");
        for (const char *s : {"one", "two", "one", "a", "three", "four", "five", "six", "seven"})
            m_client->rememberSearch(s);
        const QStringList recent = m_client->recentSearches();
        QCOMPARE(recent.size(), 6);
        QCOMPARE(recent.first(), QStringLiteral("seven"));
        QVERIFY(!recent.contains("a"));        // too short to keep
        QCOMPARE(recent.count("one"), 1);      // searched twice: kept once, moved up
        QVERIFY(!recent.contains("two"));      // the oldest: pushed out
    }

    void screensaverItems()
    {
        ItemListModel *m = m_client->screensaverItems();
        QTRY_VERIFY(m->rowCount() > 0);
        delete m;
    }

    void screensaverVideosWithChapters()
    {
        // The library named "Screensaver"; the hour-long clip has its scenes.
        ItemListModel *m = m_client->screensaverVideos();
        QTRY_COMPARE(m->rowCount(), 2);
        QVariantMap aerials;
        for (int i = 0; i < m->rowCount(); ++i)
            if (m->get(i).value("itemId") == "v1") aerials = m->get(i);
        QCOMPARE(aerials.value("runtimeSeconds").toDouble(), 3600.0);
        const QVariantList ch = aerials.value("chapters").toList();
        QCOMPARE(ch.size(), 30);
        QCOMPARE(ch.at(1).toDouble(), 120.0);
        QVERIFY(m_serverLog.contains("\"fields\": \"Overview,PrimaryImageAspectRatio,Chapters\""));
        delete m;
    }

    void screensaverClipLeavesPlaybackAlone()
    {
        // A film is being played...
        const QVariantMap film = prepare("m3");
        const QString filmSession = film.value("playSessionId").toString();
        QVERIFY(!filmSession.isEmpty());

        // ...and a clip is prepared (say the player is paused long enough):
        // its own signal, and the film's session stays the one reported.
        QSignalSpy playback(m_client, &LibraryClient::playbackReady);
        QSignalSpy clip(m_client, &LibraryClient::screensaverClipReady);
        m_client->prepareScreensaverClip("v1");
        QVERIFY(clip.wait(5000));
        QCOMPARE(playback.count(), 0);
        const QVariantMap info = clip.at(0).at(1).toMap();
        QVERIFY(!info.value("url").toString().isEmpty());
        const QString clipSession = info.value("playSessionId").toString();
        QVERIFY(clipSession != filmSession);

        m_serverLog.clear();
        m_client->reportProgress("m3", 1, false);
        QTRY_VERIFY(m_serverLog.contains("REPORT /Sessions/Playing/Progress Transcode " + filmSession));
        m_client->reportStopped("m3", 0);
        QTRY_VERIFY(m_serverLog.contains("ENCODING STOPPED " + filmSession));

        // Ending a clip's transcode is explicit.
        m_client->stopTranscode(clipSession);
        QTRY_VERIFY(m_serverLog.contains("ENCODING STOPPED " + clipSession));
    }

    void homeRows()
    {
        m_client->loadHome();
        HomeModel *home = m_client->home();
        // Continue Watching (movies, shows), Next Up, Libraries. Recently
        // Added is off by default.
        QTRY_COMPARE(home->rowCount(), 4);
        QCOMPARE(home->data(home->index(0), HomeModel::TitleRole).toString(), QStringLiteral("Continue Watching: Movies"));
        QCOMPARE(home->data(home->index(1), HomeModel::TitleRole).toString(), QStringLiteral("Continue Watching: Shows"));
        QCOMPARE(home->data(home->index(0), HomeModel::PlayDirectRole).toBool(), true);
        QCOMPARE(home->data(home->index(1), HomeModel::PlayDirectRole).toBool(), true);
        QCOMPARE(home->data(home->index(3), HomeModel::TitleRole).toString(), QStringLiteral("Libraries"));
        QVERIFY(!rowModel(home, "Recently Added in Movies"));

        ItemListModel *movies = rowModel(home, "Continue Watching: Movies");
        QVERIFY(movies);
        QCOMPARE(movies->rowCount(), 1);
        QCOMPARE(movies->get(0).value("itemId").toString(), QStringLiteral("m2")); // Heat
        ItemListModel *shows = rowModel(home, "Continue Watching: Shows");
        QVERIFY(shows);
        QCOMPARE(shows->rowCount(), 1);
        QCOMPARE(shows->get(0).value("itemId").toString(), QStringLiteral("s1-e21")); // S2:E1
        ItemListModel *nextUp = rowModel(home, "Next Up");
        QCOMPARE(nextUp->get(0).value("subtitle").toString(), QStringLiteral("S2:E1 · Episode 2.1"));
        QVERIFY(nextUp->get(0).value("progress").toDouble() > 0.4);
    }

    // Back from watching: where the focus goes.
    void homeFindsWhatWasWatched()
    {
        HomeModel home;
        const auto episode = [](const char *id, const char *series) {
            MediaItem m;
            m.id = QString::fromLatin1(id);
            m.type = QStringLiteral("Episode");
            m.seriesId = QString::fromLatin1(series);
            return m;
        };
        MediaItem film;
        film.id = QStringLiteral("film");
        film.type = QStringLiteral("Movie");
        home.addRow("Continue Watching: Movies", 0, {})->setItems({film});
        home.addRow("Continue Watching: Shows", 1, {})->setItems({episode("a3", "a"), episode("b7", "b")});
        home.addRow("Next Up", 10, {})->setItems({episode("c2", "c"), episode("b8", "b"), episode("a4", "a")});
        const auto at = [&home](const char *id, const char *series, bool finished) {
            const QVariantMap m = home.find(QString::fromLatin1(id), QString::fromLatin1(series), finished);
            return m.isEmpty() ? QStringLiteral("-") : QStringLiteral("%1,%2").arg(m["row"].toInt()).arg(m["index"].toInt());
        };
        QCOMPARE(at("b7", "b", false), QStringLiteral("1,1"));   // stopped half-way: the same one
        QCOMPARE(at("b7", "b", true), QStringLiteral("2,1"));    // to the end: the next of that series
        QCOMPARE(at("a3", "a", true), QStringLiteral("2,2"));
        QCOMPARE(at("film", "", false), QStringLiteral("0,0"));
        QCOMPARE(at("film", "", true), QStringLiteral("-"));     // a film to the end: nothing follows
        QCOMPARE(at("z1", "z", true), QStringLiteral("-"));      // the series is done
    }

    void recentlyAddedWhenAskedFor()
    {
        // home/recentlyAdded=true: one row per video library (no music; the
        // Screensaver library stays hidden), between Next Up and Libraries.
        // Read when the home screen is built (reely restarts after a settings
        // change), so: a second client, from the saved session.
        QSettings().setValue("home/recentlyAdded", true);
        LibraryClient again;
        again.loadHome();
        HomeModel *home = again.home();
        QTRY_COMPARE(home->rowCount(), 6);
        QCOMPARE(home->data(home->index(3), HomeModel::TitleRole).toString(), QStringLiteral("Recently Added in Movies"));
        QCOMPARE(home->data(home->index(4), HomeModel::TitleRole).toString(), QStringLiteral("Recently Added in Shows"));
        QVERIFY(!rowModel(home, "Recently Added in Screensaver"));
        QSettings().remove("home/recentlyAdded");
    }

    void movieDetails()
    {
        ItemDetails *d = m_client->details("m1");
        QTRY_VERIFY(!d->loading());
        const QVariantMap item = d->item();
        QCOMPARE(item.value("name").toString(), QStringLiteral("Arrival"));
        QCOMPARE(item.value("badges").toStringList(),
                 (QStringList{"4K", "Dolby Vision", "Dolby Atmos"}));
        QVERIFY(item.value("logoUrl").toString().contains("/Items/m1/Images/Logo"));
        QVERIFY(!d->isSeries());
        delete d;
    }

    void seriesDetails()
    {
        ItemDetails *d = m_client->details("s1");
        QSignalSpy loaded(d, &ItemDetails::episodesLoaded);
        QTRY_VERIFY(loaded.count() >= 1);
        QVERIFY(d->isSeries());
        QCOMPARE(d->seasons()->rowCount(), 3); // Specials, Season 1, Season 2
        // Opens on the season of the next-up episode, focused on it.
        QCOMPARE(d->seasonIndex(), 2);
        QCOMPARE(d->nextUp().value("itemId").toString(), QStringLiteral("s1-e21"));
        QCOMPARE(d->episodes()->rowCount(), 3);
        QCOMPARE(d->nextUpEpisodeIndex(), 0);

        d->selectSeason(1);
        QTRY_VERIFY(loaded.count() >= 2);
        QCOMPARE(d->episodes()->get(0).value("itemId").toString(), QStringLiteral("s1-e11"));
        QVERIFY(d->episodes()->get(0).value("played").toBool());
        delete d;
    }

    void unstartedSeriesSkipsSpecials()
    {
        ItemDetails *d = m_client->details("s2");
        QSignalSpy loaded(d, &ItemDetails::episodesLoaded);
        QTRY_VERIFY(loaded.count() >= 1);
        QCOMPARE(d->seasons()->rowCount(), 2);            // Specials, Season 1
        QCOMPARE(d->seasonIndex(), 1);                    // not Specials
        QCOMPARE(d->nextUp().value("itemId").toString(), QStringLiteral("s2-e11"));
        QCOMPARE(d->nextUpEpisodeIndex(), 0);
        delete d;
    }

    void finishedSeriesOpensOnFirstSeason()
    {
        m_client->setPlayed("s2", true); // whole series, specials included
        ItemDetails *d = m_client->details("s2");
        QSignalSpy loaded(d, &ItemDetails::episodesLoaded);
        QTRY_VERIFY(loaded.count() >= 1);
        QVERIFY(d->nextUp().isEmpty());
        QCOMPARE(d->seasonIndex(), 1);                    // Season 1, not Specials
        QCOMPARE(d->episodes()->get(d->nextUpEpisodeIndex()).value("itemId").toString(), QStringLiteral("s2-e11"));
        m_client->setPlayed("s2", false);
        delete d;
    }

    void markWatchedRefreshesEverything()
    {
        ItemDetails *d = m_client->details("s1");
        QSignalSpy loaded(d, &ItemDetails::episodesLoaded);
        QTRY_VERIFY(loaded.count() >= 1);
        ItemListModel *nextUpRow = rowModel(m_client->home(), "Next Up");

        QSignalSpy changed(m_client, &LibraryClient::userDataChanged);
        m_client->setPlayed("s1-e21", true);
        QTRY_COMPARE(changed.count(), 1);
        // Details reload: next up moves on to S2:E2, still in season 2.
        QTRY_COMPARE(d->nextUp().value("itemId").toString(), QStringLiteral("s1-e22"));
        QTRY_COMPARE(d->nextUpEpisodeIndex(), 1);
        QCOMPARE(d->seasonIndex(), 2);
        // Home refreshes in place: the same row model, new content.
        QTRY_COMPARE(nextUpRow->get(0).value("itemId").toString(), QStringLiteral("s1-e22"));

        m_client->setFavorite("s1", true);
        QTRY_VERIFY(d->item().value("favorite").toBool());
        delete d;
    }

    void playbackStopRefreshes()
    {
        ItemListModel *resume = rowModel(m_client->home(), "Continue Watching: Movies");
        const int before = resume->rowCount();
        QSignalSpy changed(m_client, &LibraryClient::userDataChanged);
        m_client->reportStart("m1", 0);
        m_client->reportStopped("m1", 30 * 60);
        QTRY_COMPARE(changed.count(), 1);
        QTRY_COMPARE(resume->rowCount(), before + 1);
        QCOMPARE(resume->indexOf("m1") >= 0, true);
    }

    void streamUrlAndAuth()
    {
        QCOMPARE(m_client->streamUrl("m1"), m_url + "/Videos/m1/stream?static=true&mediaSourceId=m1");
        QVERIFY(m_client->authHeader().contains("Token=\"tok123\""));
    }

    // ------------------------------------------------------------ more than one server

    void serversListsTheOneInUse()
    {
        QTRY_COMPARE(m_client->serverName(), QStringLiteral("Fake Jellyfin"));   // asked once signed in
        const QVariantList list = m_client->servers();
        QCOMPARE(list.size(), 1);
        QVERIFY(list.at(0).toMap().value("active").toBool());
        QCOMPARE(list.at(0).toMap().value("userName").toString(), QStringLiteral("tester"));
        QVERIFY(!list.at(0).toMap().contains("token"));
    }

    void addSwitchCheckAndRemoveServers()
    {
        Second second;
        QVERIFY(startSecond(second));

        // From the phone: added, but the TV keeps the one in use.
        QSignalSpy added(m_client, &LibraryClient::addServerFinished);
        QSignalSpy session(m_client, &LibraryClient::sessionChanged);
        m_client->addServer(second.url, "tester", "wrong");
        QVERIFY(added.wait(5000));
        QCOMPARE(added.at(0).at(0).toBool(), false);
        m_client->addServer(second.url, "tester", "secret");
        QVERIFY(added.wait(5000));
        QCOMPARE(added.at(1).at(0).toBool(), true);
        QCOMPARE(session.count(), 0);
        QCOMPARE(m_client->servers().size(), 2);
        QCOMPARE(m_client->serverUrl(), m_url);
        // Signing in to the second server never showed it the first one's token.
        QTRY_VERIFY(second.log.contains("REQ POST /Users/AuthenticateByName {} TOKEN -"));
        QVERIFY(!second.log.contains("tok123"));

        QString secondId;
        QTRY_VERIFY([&] {
            for (const QVariant &v : m_client->servers())
                if (v.toMap().value("name").toString() == QStringLiteral("Grandma's Jellyfin"))
                    secondId = v.toMap().value("id").toString();
            return !secondId.isEmpty();
        }());

        // Both there right now.
        m_client->checkServers();
        QTRY_VERIFY([&] {
            const QVariantList l = m_client->servers();
            return std::all_of(l.cbegin(), l.cend(),
                               [](const QVariant &v) { return v.toMap().value("state") == "online"; });
        }());

        // Switch: the session, the stream addresses and the token follow.
        m_client->switchServer(secondId);
        QCOMPARE(session.count(), 1);
        QCOMPARE(m_client->serverUrl(), second.url);
        QCOMPARE(m_client->serverName(), QStringLiteral("Grandma's Jellyfin"));
        QVERIFY(m_client->authHeader().contains("Token=\"tok456\""));
        QVERIFY(m_client->streamUrl("m1").startsWith(second.url));

        // Remembered: a restarted reely uses the second one too.
        {
            LibraryClient again;
            QCOMPARE(again.serverUrl(), second.url);
            QCOMPARE(again.servers().size(), 2);
        }

        // Gone: reported as not reachable.
        second.proc.kill();
        second.proc.waitForFinished();
        m_client->checkServers();
        QTRY_VERIFY([&] {
            for (const QVariant &v : m_client->servers())
                if (v.toMap().value("id") == secondId)
                    return v.toMap().value("state") == "offline";
            return false;
        }());

        // Removing the one in use: back to the other.
        m_client->removeServer(secondId);
        QCOMPARE(m_client->servers().size(), 1);
        QCOMPARE(m_client->serverUrl(), m_url);
        QVERIFY(m_client->loggedIn());
        QVERIFY(m_client->authHeader().contains("Token=\"tok123\""));
    }

    void oldSingleSessionIsKept()
    {
        // reely 0.8 kept one server under [session]: it becomes the list.
        QSettings s;
        s.remove("servers");
        s.remove("session");
        s.setValue("session/server", m_url);
        s.setValue("session/token", "tok123");
        s.setValue("session/userId", "u1");
        s.setValue("session/userName", "tester");
        s.sync();
        LibraryClient upgraded;
        QVERIFY(upgraded.loggedIn());
        QCOMPARE(upgraded.serverUrl(), m_url);
        QCOMPARE(upgraded.servers().size(), 1);
        QVERIFY(!QSettings().contains("session/token"));
        QCOMPARE(QSettings().value("servers/size").toInt(), 1);
    }
};

QTEST_MAIN(TestClient)
#include "test_client.moc"
