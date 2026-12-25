// The music player against the stand-in servers (tests/fake_plex.py,
// tests/fake_jellyfin.py), which serve songs that really sound: lists, the
// queue, one song following the other, covers looked up, the equalizer.
#include <QDir>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <cmath>

#include "core/NowPlaying.h"
#include "library/LibraryClient.h"
#include "library/PlexLink.h"
#include "music/MusicPlayer.h"

class TestMusic : public QObject
{
    Q_OBJECT

    QProcess m_plex, m_jellyfin;
    QString m_plexUrl, m_jellyfinUrl, m_log;
    LibraryClient *m_client = nullptr;
    MusicPlayer *m_music = nullptr;

    bool start(QProcess &proc, const char *script, QString &url)
    {
        proc.start("python3", {QStringLiteral(REEL_TEST_DIR "/") + script});
        if (!proc.waitForReadyRead(5000))
            return false;
        url = "http://127.0.0.1:" + proc.readLine().trimmed().mid(5);
        connect(&proc, &QProcess::readyReadStandardOutput, this, [this, &proc] { m_log += proc.readAllStandardOutput(); });
        return true;
    }
    QVariantList load(const QString &page, const QString &id = {})
    {
        QSignalSpy spy(m_music, &MusicPlayer::loaded);
        const int ticket = m_music->load(page, id);
        if (!spy.wait(5000) || spy.first().at(0).toInt() != ticket)
            return {};
        return spy.first().at(1).toList();
    }
    static QVariantList items(const QVariantList &sections, int i = 0) { return sections.value(i).toMap().value("items").toList(); }
    static QStringList titles(const QVariantList &list)
    {
        QStringList out;
        for (const QVariant &v : list)
            out << v.toMap().value("title").toString();
        return out;
    }
    QString now() const { return m_music->track().value("title").toString(); }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("reely-test-music");   // settings of its own: tests run side by side
        qputenv("REEL_MUSIC_AO", "null");
        QSettings().clear();
        QDir(CoverArt::folder()).removeRecursively();
        QVERIFY(start(m_plex, "fake_plex.py", m_plexUrl));
        QVERIFY(start(m_jellyfin, "fake_jellyfin.py", m_jellyfinUrl));
        qputenv("REEL_PLEX_TV", m_plexUrl.toUtf8());
        qputenv("REEL_PLEX_POLL_MS", "100");
        QSettings().setValue("music/findCovers", false);
        m_client = new LibraryClient(this);
        m_music = new MusicPlayer(this);
        m_music->setLibrary(m_client);
    }
    void cleanupTestCase()
    {
        delete m_music;
        for (QProcess *p : {&m_plex, &m_jellyfin}) { p->kill(); p->waitForFinished(); }
    }

    void notSignedIn()
    {
        QSignalSpy spy(m_music, &MusicPlayer::loaded);
        m_music->load("albums");
        QVERIFY(spy.wait(1000));
        QVERIFY(!spy.first().at(2).toString().isEmpty());
    }

    void plexLists()
    {
        PlexLink *plex = m_client->plex();
        plex->start();
        QTRY_COMPARE(plex->state(), QStringLiteral("servers"));
        QTRY_COMPARE(plex->servers().first().toMap().value("state").toString(), QStringLiteral("online"));
        plex->addServers({"machine-sam"});
        QTRY_VERIFY(m_client->loggedIn());
        const QVariantList albums = load("albums");
        QCOMPARE(albums.size(), 3);
        QCOMPARE(titles(items(albums, 0)), QStringList{"Long Way Down"});     // recently played
        QCOMPARE(titles(items(albums, 2)), (QStringList{"Harbour Lights", "Long Way Down", "Winter Rooms"}));
        QCOMPARE(titles(items(load("artists"))), (QStringList{"Mira Vale", "The Low Tide"}));
        QCOMPARE(items(load("songs")).size(), 7);
        QCOMPARE(titles(items(load("playlists"))), QStringList{"Sunday"});
        QCOMPARE(titles(items(load("playlist", "390"))), (QStringList{"First Ferry", "Frost", "Long Way Down"}));
        QCOMPARE(titles(items(load("artist", "301"))), (QStringList{"Harbour Lights", "Winter Rooms"}));
        const QVariantList songs = items(load("album", "311"));
        QCOMPARE(titles(songs), (QStringList{"First Ferry", "Salt & Glass", "Harbour Lights"}));
        const QVariantMap one = songs.first().toMap();
        QCOMPARE(one.value("artist").toString(), QStringLiteral("Mira Vale"));
        QCOMPARE(one.value("durationSec").toDouble(), 6.0);
        QVERIFY(!m_music->cover(one).isEmpty());
        const QVariantList found = load("search", "harbour");
        QCOMPARE(found.size(), 2);          // an album and a song; no artist
        QCOMPARE(found.first().toMap().value("title").toString(), QStringLiteral("Albums"));
    }

    void playsOnByItself()
    {
        const QVariantList songs = items(load("album", "311"));
        m_music->play(songs, 1);
        QCOMPARE(now(), QStringLiteral("Salt & Glass"));
        QVERIFY(m_music->playing());
        QCOMPARE(NowPlaying::player().data(), m_music);
        QCOMPARE(m_music->title(), QStringLiteral("Salt & Glass · Mira Vale"));
        QTRY_VERIFY(m_music->position() > 0.5);
        // The equalizer moves with the song.
        QTRY_VERIFY([this] { double sum = 0; for (qreal l : m_music->levels()) sum += l; return sum > 1.0; }());
        QTRY_VERIFY(m_log.contains("SCROBBLE 3112 1"));                 // half heard
        QTRY_COMPARE_WITH_TIMEOUT(now(), QStringLiteral("Harbour Lights"), 8000);
        QTRY_VERIFY(m_music->position() > 0.2 && m_music->position() < 3);
        m_music->seekTo(5.2);
        QTRY_VERIFY_WITH_TIMEOUT(!m_music->active(), 5000);             // the end
        QVERIFY(m_music->queue().isEmpty());
    }

    void theQueue()
    {
        const QVariantList songs = items(load("album", "311"));
        m_music->play(songs);
        m_music->setPaused(true);
        QTRY_VERIFY(m_music->paused());
        QVERIFY(m_music->active() && !m_music->playing());
        QCOMPARE(m_music->levels(), QList<qreal>(Spectrum::kBands, 0.0));
        m_music->playAll({{"kind", "album"}, {"id", "312"}}, "next");
        QTRY_COMPARE(titles(m_music->queue()), (QStringList{"First Ferry", "Frost", "Kettle Song", "Salt & Glass", "Harbour Lights"}));
        m_music->playAll({{"kind", "artist"}, {"id", "302"}}, "last");
        QTRY_COMPARE(m_music->queue().size(), 7);
        const QStringList straight = titles(m_music->queue());
        m_music->next();
        QCOMPARE(now(), QStringLiteral("Frost"));
        QTRY_VERIFY(m_music->playing());                                // a new song plays
        m_music->setShuffled(true);
        QCOMPARE(now(), QStringLiteral("Frost"));                       // this one stays on
        QCOMPARE(m_music->index(), 0);
        QStringList mixed = titles(m_music->queue()), sorted = straight;
        mixed.sort(); sorted.sort();
        QCOMPARE(mixed, sorted);
        m_music->setShuffled(false);
        QCOMPARE(titles(m_music->queue()), straight);
        QCOMPARE(m_music->index(), 1);
        m_music->previous();
        QCOMPARE(now(), QStringLiteral("First Ferry"));
        m_music->jumpTo(6);
        QCOMPARE(now(), QStringLiteral("Long Way Down"));
        m_music->cycleRepeat();
        QCOMPARE(m_music->repeat(), QStringLiteral("all"));
        m_music->next();
        QCOMPARE(now(), QStringLiteral("First Ferry"));
        m_music->cycleRepeat();
        m_music->cycleRepeat();
        QCOMPARE(m_music->repeat(), QString());
        m_music->stop();
        QVERIFY(!m_music->active());
        // Nothing playable: says so, starts nothing.
        QSignalSpy failed(m_music, &MusicPlayer::failed);
        m_music->play({QVariantMap{{"kind", "track"}, {"title", "Ghost"}}});
        QCOMPARE(failed.size(), 1);
        QVERIFY(!m_music->active());
    }

    // A song the server can't give is passed over.
    void brokenSong()
    {
        QVariantList songs = items(load("album", "311"));
        QVariantMap bad = songs[0].toMap();
        bad["url"] = m_plexUrl + "/nothing/here.wav";
        songs[0] = bad;
        QSignalSpy failed(m_music, &MusicPlayer::failed);
        m_music->play(songs);
        QTRY_COMPARE_WITH_TIMEOUT(now(), QStringLiteral("Salt & Glass"), 6000);
        QCOMPARE(failed.size(), 1);
        m_music->stop();
    }

    void findsCovers()
    {
        // MusicBrainz and the Cover Art Archive in one.
        QStringList asked;
        QTcpServer site;
        QVERIFY(site.listen(QHostAddress::LocalHost));
        connect(&site, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *s = site.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [s, &asked] {
                const QByteArray head = s->readAll();
                asked << QString::fromUtf8(head);
                const bool search = head.contains("/ws/2/");
                const QByteArray body = search
                    ? R"({"release-groups":[{"id":"0f3a1b2c-1111-2222-3333-444455556666","score":100,"title":"Winter Rooms","artist-credit":[{"name":"Mira Vale"}]}]})"
                    : QByteArray("\x89PNG\r\n\x1a\n....", 12);
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
        const QString at = QStringLiteral("http://127.0.0.1:%1").arg(site.serverPort());
        const QVariantMap album = items(load("artist", "301")).at(1).toMap();
        QCOMPARE(album.value("title").toString(), QStringLiteral("Winter Rooms"));
        QVERIFY(m_music->cover(album).isEmpty());
        QTest::qWait(100);
        QVERIFY(asked.isEmpty());                                       // switched off
        QSettings().setValue("music/findCovers", true);
        m_music->covers()->setSites(at, at, 10);
        QSignalSpy found(m_music, &MusicPlayer::coverFound);
        QVERIFY(m_music->cover(album).isEmpty());
        QVERIFY(found.wait(4000));
        QVERIFY(m_music->cover(album).startsWith("file://"));
        QCOMPARE(asked.size(), 2);
        QVERIFY(asked.first().contains("reely/"));                      // says who asks
        QVERIFY(!asked.join(QString()).contains("srvtok9"));            // and nothing of the server
    }

    void jellyfin()
    {
        m_client->login(m_jellyfinUrl, "tester", "secret");
        QTRY_COMPARE(m_client->serverKind(), QStringLiteral("jellyfin"));
        const QVariantList albums = load("albums");
        QVERIFY(!albums.isEmpty());
        QCOMPARE(titles(items(albums, int(albums.size()) - 1)), (QStringList{"Harbour Lights", "Winter Rooms"}));
        QCOMPARE(titles(items(load("artists"))), QStringList{"Mira Vale"});
        QCOMPARE(titles(items(load("artist", "ar1"))), (QStringList{"Harbour Lights", "Winter Rooms"}));
        const QVariantList songs = items(load("album", "al1"));
        QCOMPARE(titles(songs), (QStringList{"First Ferry", "Salt & Glass"}));
        QVERIFY(songs.first().toMap().value("url").toString().contains("/Audio/al1-1/stream"));
        m_music->play(songs);
        QTRY_VERIFY(m_music->position() > 0.3);
        m_music->stop();
    }

    // Films from one server, music from another.
    void itsOwnServer()
    {
        QCOMPARE(m_client->serverKind(), QStringLiteral("jellyfin"));   // after jellyfin(): both signed in
        QCOMPARE(m_music->servers().size(), 2);
        QVERIFY(m_music->followsFilms());
        QString plex, jellyfin;
        for (const QVariant &v : m_music->servers())
            (v.toMap().value("detail").toString().startsWith("Plex") ? plex : jellyfin) = v.toMap().value("id").toString();
        QSignalSpy switched(m_music, &MusicPlayer::serverSwitched);
        m_music->useServer(jellyfin);                                   // the same one, but its own now
        QCOMPARE(switched.size(), 0);
        QVERIFY(!m_music->followsFilms());
        m_music->play(items(load("album", "al1")));
        QTRY_VERIFY(m_music->position() > 0.2);
        // Films go to Plex: the music plays on, from Jellyfin.
        m_client->switchServer(plex);
        QCOMPARE(m_client->serverKind(), QStringLiteral("plex"));
        QVERIFY(m_music->active());
        QCOMPARE(switched.size(), 0);
        QCOMPARE(titles(items(load("artists"))), QStringList{"Mira Vale"});
        const double before = m_music->position();
        QTRY_VERIFY(m_music->position() > before + 0.3);
        // Music goes to Plex too: that song stops.
        m_music->useServer(plex);
        QVERIFY(!m_music->active());
        QCOMPARE(switched.size(), 1);
        QCOMPARE(titles(items(load("artists"))), (QStringList{"Mira Vale", "The Low Tide"}));
        // Remembered after a restart.
        {
            MusicPlayer again;
            again.setLibrary(m_client);
            QVERIFY(!again.followsFilms());
        }
        // Following the films again.
        m_music->useServer(QString());
        QCOMPARE(switched.size(), 1);
        m_client->switchServer(jellyfin);
        QCOMPARE(switched.size(), 2);
        // Its own server is removed: the films' one, without a word.
        m_music->useServer(plex);
        QCOMPARE(switched.size(), 3);
        m_client->removeServer(plex);
        QCOMPARE(switched.size(), 4);
        QCOMPARE(items(load("artists")).size(), 1);
        m_music->useServer("nonsense");
        QCOMPARE(m_music->servers().size(), 1);
    }

    void hearsHighAndLow()
    {
        auto loudest = [](double hz) {
            std::vector<float> s(Spectrum::kWindow);
            for (size_t i = 0; i < s.size(); ++i)
                s[i] = float(0.5 * std::sin(2 * M_PI * hz * double(i) / Spectrum::kRate));
            const QByteArray bars = Spectrum::measure(s.data());
            int best = 0;
            for (int b = 1; b < bars.size(); ++b)
                if (uchar(bars[b]) > uchar(bars[best])) best = b;
            return best;
        };
        QVERIFY(loudest(80) < loudest(500));
        QVERIFY(loudest(500) < loudest(4000));
    }
};

QTEST_GUILESS_MAIN(TestMusic)
#include "test_music.moc"
