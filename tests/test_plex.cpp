// Runs the real LibraryClient against tests/fake_plex.py (plex.tv and one
// Plex Media Server in one process).
#include <QNetworkDatagram>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QUdpSocket>

#include "library/Episodes.h"
#include "library/LibraryClient.h"
#include "library/PlexBackend.h"

class TestPlex : public QObject
{
    Q_OBJECT

    QProcess m_server;
    QString m_url, m_log;
    LibraryClient *m_client = nullptr;

    bool startFake(QProcess &proc, QString &url, QString &log, const QStringList &extra = {})
    {
        proc.setProgram("python3");
        proc.setArguments(QStringList{QStringLiteral(REEL_TEST_DIR "/fake_plex.py")} + extra);
        proc.start();
        if (!proc.waitForReadyRead(5000))
            return false;
        const QByteArray line = proc.readLine().trimmed();
        if (!line.startsWith("PORT "))
            return false;
        url = "http://127.0.0.1:" + line.mid(5);
        connect(&proc, &QProcess::readyReadStandardOutput, this,
                [&proc, &log] { log += QString::fromUtf8(proc.readAllStandardOutput()); });
        return true;
    }

    static void clean()
    {
        QSettings s;
        s.remove("servers");
        s.remove("session");
        s.remove("home/recentlyAdded");
    }

    static ItemListModel *rowModel(HomeModel *home, const QString &title)
    {
        for (int i = 0; i < home->rowCount(); ++i) {
            const QModelIndex idx = home->index(i);
            if (home->data(idx, HomeModel::TitleRole).toString() == title)
                return home->data(idx, HomeModel::ItemsRole).value<ItemListModel *>();
        }
        return nullptr;
    }

    static QVariantMap server(PlexLink *plex, const QString &name)
    {
        for (const QVariant &v : plex->servers())
            if (v.toMap().value("name").toString() == name)
                return v.toMap();
        return {};
    }

    QVariantMap prepare(const QString &id)
    {
        QSignalSpy ready(m_client, &LibraryClient::playbackReady);
        m_client->preparePlayback(id);
        if (!ready.wait(5000))
            return {};
        return ready.first().at(1).toMap();
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // keep QSettings away from the real config
        QVERIFY(startFake(m_server, m_url, m_log));
        qputenv("REEL_PLEX_TV", m_url.toUtf8());
        qputenv("REEL_PLEX_POLL_MS", "100");
        clean();
        m_client = new LibraryClient(this);
    }

    void cleanupTestCase()
    {
        m_server.kill();
        m_server.waitForFinished();
    }

    void signInWithACode()
    {
        PlexLink *plex = m_client->plex();
        QSignalSpy finished(plex, &PlexLink::finished);
        plex->start();
        QCOMPARE(plex->state(), QStringLiteral("code"));
        QTRY_COMPARE(plex->code(), QStringLiteral("K7Q1"));
        QCOMPARE(plex->linkUrl(), QStringLiteral("https://plex.tv/link"));
        // The "user" enters it: no Plex Home, so straight to the servers.
        QTRY_COMPARE(plex->state(), QStringLiteral("servers"));
        QCOMPARE(plex->userName(), QStringLiteral("sam"));
        QCOMPARE(plex->servers().size(), 2);   // the TV in the account is no server
        // Its first address doesn't answer; the second does.
        QTRY_COMPARE(server(plex, "Plex Sam").value("state").toString(), QStringLiteral("online"));
        QCOMPARE(server(plex, "Plex Sam").value("owned").toBool(), true);
        QTRY_COMPARE(server(plex, "Jan's Plex").value("state").toString(), QStringLiteral("offline"));
        QCOMPARE(server(plex, "Jan's Plex").value("owner").toString(), QStringLiteral("Jan"));
        QVERIFY(m_log.contains("client=" + m_client->deviceId()));

        plex->addServers({"machine-sam"});
        QCOMPARE(finished.size(), 1);
        QCOMPARE(plex->state(), QString());
        QVERIFY(m_client->loggedIn());
        QCOMPARE(m_client->serverKind(), QStringLiteral("plex"));
        QCOMPARE(m_client->serverName(), QStringLiteral("Plex Sam"));
        QCOMPARE(m_client->serverUrl(), m_url);   // the address that answered
        QVERIFY(!m_client->canFavorite());
        QVERIFY(m_client->authHeader().contains("X-Plex-Token: srvtok9"));
        const QVariantMap row = m_client->servers().first().toMap();
        QCOMPARE(row.value("kind").toString(), QStringLiteral("plex"));
        QCOMPARE(row.value("userName").toString(), QStringLiteral("sam"));
    }

    void languageSettingsFromTheAccount()
    {
        QTRY_COMPARE(m_client->playbackPreferences().value("audioLanguage").toString(), QStringLiteral("nl"));
        QCOMPARE(m_client->playbackPreferences().value("subtitleLanguage").toString(), QStringLiteral("en"));
        QCOMPARE(m_client->playbackPreferences().value("subtitleMode").toString(), QStringLiteral("Always"));
    }

    // By voice: "the next episode of", "season two episode one", "next episode".
    void episodesByVoice()
    {
        Backend *b = m_client->backend();
        QVERIFY(b);
        const auto pick = [b](int which) {
            QString got = QStringLiteral("nothing yet");
            Episodes::pick(b, QStringLiteral("201"), which, [&](const MediaItem &e) { got = e.id; });
            [&] { QTRY_VERIFY(got != QLatin1String("nothing yet")); }();
            return got;
        };
        const auto after = [b](int season, int episode) {
            QString got = QStringLiteral("nothing yet");
            Episodes::after(b, QStringLiteral("201"), season, episode, [&](const MediaItem &e) { got = e.id; });
            [&] { QTRY_VERIFY(got != QLatin1String("nothing yet")); }();
            return got;
        };
        QCOMPARE(pick(0), "2112");                           // on deck
        QCOMPARE(pick(-1), "2121");
        QCOMPARE(pick(1001), "2111");
        QCOMPARE(pick(1000), "2112");                        // season one: the first not seen
        QCOMPARE(pick(2001), "2121");
        QCOMPARE(pick(1), "2111");                           // of the season they're in
        QCOMPARE(pick(2009), "");
        QCOMPARE(pick(7001), "");
        QCOMPARE(after(1, 1), "2112");
        QCOMPARE(after(1, 2), "2121");                       // over the end of the season
        QCOMPARE(after(2, 1), "");
    }

    // Where you were, when Plex has the series off its deck.
    void whereYouWere()
    {
        const auto at = [](std::initializer_list<QJsonObject> eps) { QJsonArray a; for (const QJsonObject &o : eps) a.append(o); return PlexBackend::whereYouWere(a); };
        const auto e = [](int season, int views, double offset = 0, qint64 when = 0) {
            QJsonObject o{{"parentIndex", season}, {"viewCount", views}, {"viewOffset", offset}};
            if (when) o.insert("lastViewedAt", double(when));
            return o;
        };
        QCOMPARE(at({}), -1);
        QCOMPARE(at({e(1, 0), e(1, 0)}), 0);                                       // not started
        QCOMPARE(at({e(0, 0), e(1, 0), e(1, 0)}), 1);                              // not with the specials
        QCOMPARE(at({e(1, 1, 0, 100), e(1, 1, 0, 200), e(1, 0), e(2, 0)}), 2);     // after the last seen
        QCOMPARE(at({e(1, 1, 0, 100), e(1, 1, 0, 200), e(2, 0)}), 2);              // over the end of a season
        QCOMPARE(at({e(1, 1, 0, 100), e(1, 0, 900, 300), e(1, 0)}), 1);            // in the middle of one
        // Watched out of order: the one seen last counts, not the furthest.
        QCOMPARE(at({e(1, 1, 0, 100), e(1, 0), e(1, 1, 0, 500), e(1, 1, 0, 50), e(1, 0)}), 3);
        QCOMPARE(at({e(1, 1, 0, 100), e(1, 1, 0, 200)}), 0);                       // all seen: from the start
        QCOMPARE(at({e(1, 1), e(1, 1), e(1, 0), e(1, 0)}), 2);                     // no dates: the furthest
    }

    void keptAfterARestart()
    {
        LibraryClient again;
        QVERIFY(again.loggedIn());
        QCOMPARE(again.serverKind(), QStringLiteral("plex"));
        QCOMPARE(again.serverUrl(), m_url);
        QCOMPARE(again.serverName(), QStringLiteral("Plex Sam"));
        QVERIFY(again.authHeader().contains("X-Plex-Token: srvtok9"));
    }

    void homeRows()
    {
        m_client->loadHome();
        HomeModel *home = m_client->home();
        QTRY_VERIFY(rowModel(home, "Libraries") && rowModel(home, "Next Up"));
        ItemListModel *movies = rowModel(home, "Continue Watching: Movies");
        ItemListModel *shows = rowModel(home, "Continue Watching: Shows");
        ItemListModel *next = rowModel(home, "Next Up");
        QVERIFY(movies && shows);
        QCOMPARE(movies->rowCount(), 1);
        QCOMPARE(movies->get(0).value("name").toString(), QStringLiteral("Heat"));
        QCOMPARE(movies->get(0).value("type").toString(), QStringLiteral("Movie"));
        QCOMPARE(movies->get(0).value("progress").toDouble(), 0.1);
        QCOMPARE(movies->get(0).value("resumeSeconds").toDouble(), 600.0);
        QCOMPARE(shows->rowCount(), 1);
        QCOMPARE(shows->get(0).value("subtitle").toString(), QStringLiteral("S1:E2 · Half Loop"));
        QCOMPARE(shows->get(0).value("name").toString(), QStringLiteral("Severance"));
        QCOMPARE(shows->get(0).value("seriesId").toString(), QStringLiteral("201"));
        QCOMPARE(next->rowCount(), 1);
        QCOMPARE(next->get(0).value("itemId").toString(), QStringLiteral("2121"));
        // Pictures through the server's scaler, with the token.
        const QString poster = movies->get(0).value("posterUrl").toString();
        QVERIFY2(poster.startsWith(m_url + "/photo/:/transcode?"), qPrintable(poster));
        QVERIFY(poster.contains("X-Plex-Token=srvtok9"));
        QVERIFY(poster.contains("url=%2Flibrary%2Fmetadata%2F101%2Fthumb%2F1"));

        ItemListModel *libraries = rowModel(home, "Libraries");
        QCOMPARE(libraries->rowCount(), 2);   // films and shows; not music
        QCOMPARE(libraries->get(0).value("name").toString(), QStringLiteral("Movies"));
        QCOMPARE(libraries->get(0).value("type").toString(), QStringLiteral("CollectionFolder"));

        ItemListModel *all = m_client->libraryItems(libraries->get(1).value("itemId").toString());
        QTRY_COMPARE(all->rowCount(), 1);
        QCOMPARE(all->get(0).value("type").toString(), QStringLiteral("Series"));
        QCOMPARE(all->get(0).value("unplayedCount").toInt(), 2);
        delete all;
    }

    void showDetails()
    {
        ItemDetails *d = m_client->details("201");
        QTRY_VERIFY(!d->loading());
        QVERIFY(d->isSeries());
        QTRY_COMPARE(d->seasons()->rowCount(), 2);   // "All episodes" isn't a season
        QCOMPARE(d->nextUp().value("itemId").toString(), QStringLiteral("2112"));
        QTRY_COMPARE(d->episodes()->rowCount(), 2);  // season 1: where Next Up is
        QCOMPARE(d->seasonIndex(), 0);
        QCOMPARE(d->nextUpEpisodeIndex(), 1);
        QCOMPARE(d->episodes()->get(0).value("played").toBool(), true);
        d->selectSeason(1);
        QTRY_COMPARE(d->episodes()->rowCount(), 1);
        delete d;
    }

    void movieDetailsAndPeople()
    {
        ItemDetails *d = m_client->details("101");
        QTRY_VERIFY(!d->loading());
        QCOMPARE(d->item().value("officialRating").toString(), QStringLiteral("R"));
        QCOMPARE(d->item().value("badges").toStringList(), (QStringList{"HD", "5.1"}));
        QCOMPARE(d->people()->rowCount(), 2);
        QCOMPARE(d->people()->get(0).value("name").toString(), QStringLiteral("Al Pacino"));
        QCOMPARE(d->people()->get(0).value("subtitle").toString(), QStringLiteral("Vincent Hanna"));
        QCOMPARE(d->people()->get(0).value("posterUrl").toString(), QStringLiteral("https://metadata.example/al.jpg"));
        QCOMPARE(d->people()->get(1).value("subtitle").toString(), QStringLiteral("Director"));
        QTRY_COMPARE(d->similar()->rowCount(), 1);

        ItemListModel *films = m_client->personItems(d->people()->get(0).value("itemId").toString());
        QTRY_COMPARE(films->rowCount(), 1);
        QCOMPARE(films->get(0).value("name").toString(), QStringLiteral("Heat"));
        delete films;
        delete d;
    }

    void directPlayAndReports()
    {
        const QVariantMap info = prepare("101");
        QCOMPARE(info.value("method").toString(), QStringLiteral("DirectPlay"));
        QCOMPARE(info.value("url").toString(), m_url + "/library/parts/101/1/file.mkv");
        const QVariantList subs = info.value("externalSubtitles").toList();
        QCOMPARE(subs.size(), 1);
        QCOMPARE(subs.first().toMap().value("lang").toString(), QStringLiteral("nld"));
        QCOMPARE(subs.first().toMap().value("url").toString(), m_url + "/library/streams/1019");

        m_client->reportStart("101", 600);
        m_client->reportProgress("101", 610.5, true);
        QSignalSpy changed(m_client, &LibraryClient::userDataChanged);
        m_client->reportStopped("101", 620);
        QVERIFY(changed.wait(3000));
        QTRY_VERIFY(m_log.contains("TIMELINE 101 playing 600000 6000000"));   // sent side by side: any order
        QTRY_VERIFY(m_log.contains("TIMELINE 101 paused 610500 6000000"));
        QTRY_VERIFY(m_log.contains("TIMELINE 101 stopped 620000 6000000"));
        QVERIFY(!m_log.contains("STOPTRANSCODE"));
    }

    void tenBitHevcIsConverted()
    {
        if (HardwareCaps::detect().hevc10)
            QSKIP("this machine decodes 10-bit HEVC");
        const QVariantMap info = prepare("102");
        QCOMPARE(info.value("method").toString(), QStringLiteral("Transcode"));
        const QString url = info.value("url").toString();
        QVERIFY2(url.startsWith(m_url + "/video/:/transcode/universal/start.m3u8?"), qPrintable(url));
        QVERIFY(url.contains("path=%2Flibrary%2Fmetadata%2F102"));
        const QString session = info.value("playSessionId").toString();
        QVERIFY(!session.isEmpty());
        QVERIFY(url.contains("session=" + session));
        QSignalSpy changed(m_client, &LibraryClient::userDataChanged);
        m_client->reportStopped("102", 30);
        QVERIFY(changed.wait(3000));
        QTRY_VERIFY(m_log.contains("STOPTRANSCODE " + session));
    }

    void search()
    {
        QSignalSpy spy(m_client, &LibraryClient::searchChanged);
        m_client->search("sev");
        QTRY_VERIFY(!m_client->searching());
        QTRY_COMPARE(m_client->searchShows()->rowCount(), 1);
        QCOMPARE(m_client->searchMovies()->rowCount(), 0);
        QCOMPARE(m_client->searchShows()->get(0).value("name").toString(), QStringLiteral("Severance"));
        m_client->search("loop");
        QTRY_COMPARE(m_client->searchEpisodes()->rowCount(), 1);
        QCOMPARE(m_client->searchShows()->rowCount(), 0);
        QCOMPARE(m_client->searchSummary().first().toMap().value("sub").toString(), QStringLiteral("S1:E2 · Half Loop"));
    }

    void markWatched()
    {
        QSignalSpy changed(m_client, &LibraryClient::userDataChanged);
        m_client->setPlayed("2121", true);
        QVERIFY(changed.wait(3000));
        QVERIFY(m_log.contains("SCROBBLE 2121 1"));
        m_client->setPlayed("2121", false);
        QVERIFY(changed.wait(3000));
        QVERIFY(m_log.contains("SCROBBLE 2121 0"));
        // Favorites aren't a Plex thing: nothing is sent.
        m_client->setFavorite("2121", true);
        QTest::qWait(200);
        QVERIFY(!m_log.contains("Favorite"));
    }

    void serverCheck()
    {
        m_client->checkServers();
        QTRY_COMPARE(m_client->servers().first().toMap().value("state").toString(), QStringLiteral("online"));
    }

    void plexHomeUser()
    {
        QProcess other;
        QString url, log;
        QVERIFY(startFake(other, url, log, {"--home"}));
        qputenv("REEL_PLEX_TV", url.toUtf8());
        clean();
        LibraryClient client;
        PlexLink *plex = client.plex();
        plex->start();
        QTRY_COMPARE(plex->state(), QStringLiteral("users"));
        QCOMPARE(plex->users().size(), 2);
        const QVariantMap kids = plex->users().at(1).toMap();
        QCOMPARE(kids.value("name").toString(), QStringLiteral("Kids"));
        QVERIFY(kids.value("protected").toBool());
        plex->chooseUser("2", "0000");
        QTRY_COMPARE(plex->message(), QStringLiteral("That PIN isn't right."));
        QCOMPARE(plex->state(), QStringLiteral("users"));
        plex->chooseUser("2", "1234");
        QTRY_COMPARE(plex->state(), QStringLiteral("servers"));
        QCOMPARE(plex->userName(), QStringLiteral("Kids"));
        QTRY_COMPARE(server(plex, "Plex Sam").value("state").toString(), QStringLiteral("online"));
        plex->addServers({"machine-sam"});
        QVERIFY(client.loggedIn());
        QCOMPARE(client.userName(), QStringLiteral("Kids"));
        other.kill();
        other.waitForFinished();
        qputenv("REEL_PLEX_TV", m_url.toUtf8());
    }

    void codeComesBackAfterCancel()
    {
        PlexLink *plex = m_client->plex();
        plex->start();
        QTRY_VERIFY(!plex->code().isEmpty());
        plex->cancel();
        QCOMPARE(plex->state(), QString());
        QCOMPARE(plex->code(), QString());
    }

    void foundOnTheNetwork()
    {
        // A Plex server answering the "GDM" search on this machine.
        QUdpSocket gdm;
        if (!gdm.bind(QHostAddress::LocalHost, 32414))
            QSKIP("port 32414 is taken here");
        connect(&gdm, &QUdpSocket::readyRead, &gdm, [&gdm] {
            while (gdm.hasPendingDatagrams()) {
                const QNetworkDatagram d = gdm.receiveDatagram();
                if (d.data().startsWith("M-SEARCH"))
                    gdm.writeDatagram(d.makeReply(QByteArrayLiteral(
                        "HTTP/1.0 200 OK\r\nContent-Type: plex/media-server\r\nName: Plex Sam\r\n"
                        "Port: 32400\r\nResource-Identifier: machine-sam\r\nVersion: 1.40\r\n")));
            }
        });
        LibraryClient client;
        QSignalSpy found(&client, &LibraryClient::discoveredServersChanged);
        client.discoverServers();
        // (Only Plex ones: the Jellyfin test running alongside may answer too.)
        auto plexFound = [&client] {
            for (const QVariant &v : client.discoveredServers())
                if (v.toMap().value("kind").toString() == QLatin1String("plex"))
                    return v.toMap();
            return QVariantMap();
        };
        QTRY_VERIFY(!plexFound().isEmpty());
        const QVariantMap s = plexFound();
        QCOMPARE(s.value("kind").toString(), QStringLiteral("plex"));
        QCOMPARE(s.value("name").toString(), QStringLiteral("Plex Sam"));
        QCOMPARE(s.value("address").toString(), QStringLiteral("http://127.0.0.1:32400"));
    }
};

QTEST_MAIN(TestPlex)
#include "test_plex.moc"
