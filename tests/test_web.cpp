// The web management interface, in-process: auth, config round-trip,
// rejection of unknown keys. The server runs on an ephemeral port.
#include <QJsonArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QSettings>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTest>
#include <QTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>
#include <QWebSocket>
#include <QHttpServer>
#include <QSslServer>
#include <QSslKey>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QCryptographicHash>
#include <QHttpServerRequest>
#include <QHttpServerResponse>

#include "voice/Voice.h"
#include "core/AudioLevel.h"
#include "core/Installer.h"
#include "core/Updater.h"
#include "core/Power.h"
#include "core/Standby.h"
#include "core/ScreensaverClips.h"
#include "core/SoundCheck.h"
#include "videos/VideoHub.h"
#include "videos/YouTubeSource.h"
#include "ui/BoxInfo.h"
#include "games/GameLibrary.h"
#include "core/NowPlaying.h"
#include "input/RemoteControl.h"
#include "web/WebServer.h"
#include "web/LibraryApi.h"

// The library as the phone app sees it, without a media server: answers
// later (like a server), knows one picture and two items.
class FakeLibrary : public LibraryApi
{
public:
    bool signedIn = true;
    QString played, lastPlayed;
    bool fromStart = false;
    bool available() const override { return signedIn; }
    void home(Reply reply) override {
        QTimer::singleShot(30, [reply] {
            reply(200, QJsonObject{{"rows", QJsonArray{QJsonObject{{"title", "Next Up"}, {"kind", "landscape"},
                {"items", QJsonArray{QJsonObject{{"id", "e1"}, {"name", "Andor"}, {"thumb", "k1"}}}}}}}});
        });
    }
    void items(const QString &parentId, Reply reply) override {
        reply(200, QJsonObject{{"parent", parentId}, {"items", QJsonArray()}});
    }
    void item(const QString &id, int season, Reply reply) override {
        if (id == QLatin1String("slow"))
            return;   // never answers
        reply(200, QJsonObject{{"item", QJsonObject{{"id", id}}}, {"season", season}});
    }
    void search(const QString &text, Reply reply) override {
        reply(200, QJsonObject{{"asked", text}});
    }
    QString imageUrl(const QString &key) const override {
        return key == QLatin1String("k1") ? pictureUrl : QString();
    }
    bool play(const QString &id, bool start) override {
        if (id != QLatin1String("e1")) return false;
        lastPlayed = id; fromStart = start; return true;
    }
    bool setPlayed(const QString &id, bool) override { played = id; return id == QLatin1String("e1"); }
    bool setFavorite(const QString &id, bool) override { return id == QLatin1String("e1"); }
    void watchOpen(const QString &id, const QVariantMap &wish, WatchReply reply) override
    {
        if (id != QLatin1String("e1") && id != QLatin1String("e2"))
            return reply({{"error", "This can't be played"}});
        reports << QStringLiteral("open %1").arg(id);
        reply({{"url", QUrl(mediaUrl + QStringLiteral("/v/start.m3u8?token=geheim"))}, {"key", id}, {"itemId", id}, {"title", "Andor"},
               {"headers", "X-Token: geheim"}, {"position", wish.value("position", 40)}, {"duration", 300}, {"hasNext", true},
               {"subtitles", QVariantList{QVariantMap{{"label", "Nederlands"}, {"lang", "nl"}, {"url", QUrl(mediaUrl + QStringLiteral("/sub.srt"))}}}}});
    }
    void watchReport(const QString &key, const QString &what, double position, bool) override
    {
        reports << QStringLiteral("%1 %2 %3").arg(key, what).arg(position);
    }
    void watchNext(const QString &key, std::function<void(QString id)> reply) override
    {
        reply(key == QLatin1String("e1") ? QStringLiteral("e2") : QString());
    }
    bool playAt(const QString &id, double position) override
    {
        reports << QStringLiteral("tv %1 %2").arg(id).arg(position);
        return true;
    }
    QString pictureUrl, mediaUrl;
    QStringList reports;
};

// Stands in for reely's LibraryClient: the web server only uses its
// property `servers`, its methods by name and addServerFinished.
class FakeJellyfin : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList servers READ servers NOTIFY serversChanged)
    Q_PROPERTY(bool searchActive MEMBER searchActive)
    Q_PROPERTY(QString searchText MEMBER searchText)
public:
    QVariantList list{
        QVariantMap{{"id", "aaa"}, {"name", "Home"}, {"url", "http:/" "/10.0.0.2:8096"}, {"userName", "tester"},
                    {"active", true}, {"state", "online"}},
        QVariantMap{{"id", "bbb"}, {"name", "Grandma"}, {"url", "http:/" "/grandma.example:8096"},
                    {"userName", "tester"}, {"active", false}, {"state", "unknown"}},
    };
    QStringList calls;
    bool searchActive = false;
    QString searchText;
    Q_INVOKABLE QVariantList searchSummary() const
    { return {QVariantMap{{"id", "abc123"}, {"title", "Arrival"}, {"sub", "2016 · Movie"}, {"kind", "Movie"}}}; }
    Q_INVOKABLE void requestOpen(const QString &id) { calls << "open " + id; }
    QVariantList servers() const { return list; }
    Q_INVOKABLE void checkServers() { calls << "check"; }
    Q_INVOKABLE void switchServer(const QString &id) { calls << "use " + id; }
    Q_INVOKABLE void removeServer(const QString &id) { calls << "remove " + id; }
    Q_INVOKABLE void addServer(const QString &url, const QString &user, const QString &password)
    {
        calls << QStringLiteral("add %1 %2 %3").arg(url, user, password);
        QTimer::singleShot(50, this, [this, password] {
            emit addServerFinished(password == "right", password == "right" ? "ok" : "That user or password isn't right.");
        });
    }
signals:
    void serversChanged();
    void addServerFinished(bool ok, const QString &message);
};

// What WebServer needs of AppShelf.
class ShelfStandIn : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList apps MEMBER apps)
    Q_PROPERTY(QVariantList all MEMBER all)
public:
    QVariantList apps, all;
    QStringList opened, done;
public slots:
    void openRequested(const QString &key) { opened << key; }
    bool setOn(const QString &key, bool on) { done << key + (on ? "+" : "-"); return key == QLatin1String("weather"); }
    bool erase(const QString &key) { done << key + "!"; return key == QLatin1String("weather"); }
    void setOrder(const QStringList &keys) { done << keys.join(QLatin1Char(',')); }
};

// What WebServer needs of MusicPlayer.
class MusicStandIn : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active MEMBER active)
    Q_PROPERTY(bool isMusic MEMBER active)
public:
    bool active = true;
    QStringList done;
public slots:
    void next() { done << "next"; }
    void previous() { done << "previous"; }
    void stop() { done << "stop"; }
};

class TestWeb : public QObject
{
    Q_OBJECT

    QNetworkAccessManager m_nam;
    WebServer *m_server = nullptr;
    QByteArray m_auth;

    QNetworkReply *request(const QString &path, const QByteArray &method = "GET",
                           const QByteArray &body = {}, bool withAuth = true)
    {
        QNetworkRequest req(QStringLiteral("http://127.0.0.1:%1%2")
                                .arg(m_server->port()).arg(path));
        if (withAuth)
            req.setRawHeader("Authorization", m_auth);
        QNetworkReply *reply = nullptr;
        if (method == "GET") {
            reply = m_nam.get(req);
        } else {
            req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            reply = m_nam.sendCustomRequest(req, method, body);
        }
        QSignalSpy spy(reply, &QNetworkReply::finished);
        if (!spy.wait(3000))
            qFatal("server didn't answer");   // [[noreturn]]: OK in a returning helper
        return reply;
    }

    static void removeEverything(const QString &folder)
    {
        QDir d(folder);
        for (const QString &f : d.entryList(QDir::Files | QDir::Hidden))
            d.remove(f);
    }

private slots:
    void initTestCase()
    {
        qputenv("REEL_BOXART_URL", "http://127.0.0.1:9");   // no box art from the internet in tests
        QStandardPaths::setTestModeEnabled(true); // keep QSettings in a temp dir
        QSettings().clear();
        QSettings().setValue("web/enabled", true);
        QSettings().setValue("web/port", 0);      // ephemeral
        m_auth = "Basic " + QByteArrayLiteral("reely:reely").toBase64();
    }

    void init()
    {
        m_server = new WebServer(this);
        QVERIFY(m_server->isListening());
    }

    void cleanup()
    {
        delete m_server;
        m_server = nullptr;
    }

    void apiRequiresAuth()
    {
        QScopedPointer<QNetworkReply> r(request("/api/config", "GET", {}, /*withAuth=*/false));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
    }

    void wrongPasswordIsRejected()
    {
        m_auth = "Basic " + QByteArrayLiteral("reely:nope").toBase64();
        QScopedPointer<QNetworkReply> r(request("/api/config", "GET", {}, true));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
        m_auth = "Basic " + QByteArrayLiteral("reely:reely").toBase64();
    }

    void configRoundTrip()
    {
        QScopedPointer<QNetworkReply> put(request(
            "/api/config", "PUT", R"({"audio":{"maxChannels":"6"},"display":{"switchDelayMs":"3000"}})"));
        QCOMPARE(put->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QJsonObject putReply = QJsonDocument::fromJson(put->readAll()).object();
        QVERIFY(putReply.value("ok").toBool());
        QCOMPARE(putReply.value("restartRequired").toArray().size(), 2);

        // QSettings sees it the way the app reads it.
        QCOMPARE(QSettings().value("audio/maxChannels").toString(), QStringLiteral("6"));
        QCOMPARE(QSettings().value("display/switchDelayMs").toString(), QStringLiteral("3000"));

        QScopedPointer<QNetworkReply> get(request("/api/config"));
        QCOMPARE(get->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QJsonObject values = QJsonDocument::fromJson(get->readAll()).object()
                                       .value("values").toObject();
        QCOMPARE(values.value("audio").toObject().value("maxChannels").toString(),
                 QStringLiteral("6"));
        // Never set: what it really is, not an empty field.
        QCOMPARE(values.value("highlights").toObject().value("updateMinutes").toString(), QStringLiteral("15"));
        QCOMPARE(values.value("display").toObject().value("matchFrameRate").toString(), QStringLiteral("true"));
        QCOMPARE(values.value("home").toObject().value("recentlyAdded").toString(), QStringLiteral("false"));
        // Set to what it is anyway: no setting is kept for it.
        QCOMPARE(statusOf("/api/config", m_auth, "PUT", R"({"audio":{"maxChannels":"0"}})"), 200);
        QVERIFY(!QSettings().contains("audio/maxChannels"));
        QCOMPARE(statusOf("/api/config", m_auth, "PUT", R"({"audio":{"maxChannels":"6"}})"), 200);
    }

    void unknownKeysAreRejected()
    {
        QScopedPointer<QNetworkReply> r(request("/api/config", "PUT",
                                                R"({"bogus":{"thing":"1"}})"));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        QVERIFY(QJsonDocument::fromJson(r->readAll()).object()
                    .value("unknownKeys").toArray().size() == 1);
        QVERIFY(!QSettings().contains("bogus/thing"));
    }

    void badValuesChangeNothing()
    {
        // One bad value in a change: nothing of it is written (a half-applied
        // change could lock the page out: a port of 0, an empty login).
        QSettings().setValue("display/switchDelayMs", "2000");
        const struct { const char *body; const char *bad; } cases[] = {
            {R"({"display":{"switchDelayMs":"3000"},"web":{"port":"80"}})", "web/port"},
            {R"({"display":{"switchDelayMs":"3000"},"web":{"port":"99999"}})", "web/port"},
            {R"({"display":{"switchDelayMs":"3000"},"web":{"port":{}}})", "web/port"},
            {R"({"display":{"switchDelayMs":"3000"},"web":{"user":""}})", "web/user"},
            {R"({"display":{"switchDelayMs":"3000"},"web":{"password":"123"}})", "web/password"},
            {R"({"display":{"switchDelayMs":"3000"},"home":{"recentlyAdded":"maybe"}})", "home/recentlyAdded"},
        };
        // (and the shapes that aren't values at all)
        for (const char *body : {R"({"display":"3000"})", R"({"display":["switchDelayMs"]})"}) {
            QScopedPointer<QNetworkReply> r(request("/api/config", "PUT", body));
            QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        }
        for (const char *body : {R"({"web":{"password":12345678}})", R"({"web":{"password":null}})",
                                 R"({"web":{"password":["a"]}})"}) {
            QScopedPointer<QNetworkReply> r(request("/api/config", "PUT", body));
            QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        }
        for (const auto &c : cases) {
            QScopedPointer<QNetworkReply> r(request("/api/config", "PUT", c.body));
            QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
            const QJsonArray invalid = QJsonDocument::fromJson(r->readAll()).object()
                                           .value("invalidValues").toArray();
            QVERIFY2(invalid.contains(QString::fromLatin1(c.bad)), c.body);
            QCOMPARE(QSettings().value("display/switchDelayMs").toString(), QStringLiteral("2000"));
        }
        // Good values of each kind pass, normalised; an empty one clears.
        QScopedPointer<QNetworkReply> ok(request("/api/config", "PUT",
            R"({"home":{"recentlyAdded":true},"web":{"port":8090},"display":{"switchDelayMs":""},)"
            R"("audio":{"passthrough":"AC3, eac3"}})"));
        QCOMPARE(ok->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(QSettings().value("home/recentlyAdded").toString(), QStringLiteral("true"));
        QCOMPARE(QSettings().value("web/port").toString(), QStringLiteral("8090"));
        QVERIFY(!QSettings().contains("display/switchDelayMs"));
        QCOMPARE(QSettings().value("audio/passthrough").toString(), QStringLiteral("ac3, eac3"));
        // Lip sync: sound earlier by 120 ms is fine; 5 s isn't.
        QScopedPointer<QNetworkReply> delay(request("/api/config", "PUT", R"({"audio":{"delayMs":-120}})"));
        QCOMPARE(delay->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(QSettings().value("audio/delayMs").toString(), QStringLiteral("-120"));
        QScopedPointer<QNetworkReply> far(request("/api/config", "PUT", R"({"audio":{"delayMs":5000}})"));
        QCOMPARE(far->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        QSettings().remove("audio/delayMs");
        QSettings().setValue("web/port", 0); // back to ephemeral for the next tests
    }

    void handWrittenListsReadBack()
    {
        // device=alsa/plughw:CARD=x,DEV=5 typed without quotes is a list to
        // QSettings; the page shows it as the text it was.
        QSettings().setValue("audio/device", QStringList{"alsa/plughw:CARD=sofessx8336", "DEV=5"});
        QScopedPointer<QNetworkReply> get(request("/api/config"));
        const QJsonObject audio = QJsonDocument::fromJson(get->readAll()).object()
                                      .value("values").toObject().value("audio").toObject();
        QCOMPARE(audio.value("device").toString(), QStringLiteral("alsa/plughw:CARD=sofessx8336,DEV=5"));
        // Saved from the page, it's one quoted text value again.
        QScopedPointer<QNetworkReply> put(request("/api/config", "PUT",
            R"({"audio":{"device":"alsa/plughw:CARD=sofessx8336,DEV=6"}})"));
        QCOMPARE(put->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(QSettings().value("audio/device").toString(), QStringLiteral("alsa/plughw:CARD=sofessx8336,DEV=6"));
        QSettings().remove("audio/device");
    }

    void passwordIsNeverSentBack()
    {
        QSettings().setValue("web/password", "reely");
        QScopedPointer<QNetworkReply> get(request("/api/config"));
        const QJsonObject web = QJsonDocument::fromJson(get->readAll()).object()
                                    .value("values").toObject().value("web").toObject();
        QVERIFY(web.contains("password"));
        QCOMPARE(web.value("password").toString(), QString());
        // Saving the page with the password left blank keeps it.
        QScopedPointer<QNetworkReply> put(request("/api/config", "PUT", R"({"web":{"password":""}})"));
        QCOMPARE(put->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(QSettings().value("web/password").toString(), QStringLiteral("reely"));
    }

    void gamesEndpointsRoundTrip()
    {
        // A games library with a fake tree; it registers itself with WebServer.
        QTemporaryDir games, cores;
        QDir().mkpath(games.filePath("nes"));
        const QByteArray fakeBin = QStringLiteral("#!/bin/sh\nexit 0\n").toUtf8();
        for (const char *f : {"fake-retroarch", "nestopia_libretro.so"}) {
            QFile file(cores.filePath(QString::fromLatin1(f)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(fakeBin);
            file.close();
            file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
        }
        qputenv("REEL_GAMES_DIR", games.path().toUtf8());
        qputenv("REEL_LIBRETRO_DIR", cores.path().toUtf8());
        qputenv("REEL_RETROARCH", cores.filePath("fake-retroarch").toUtf8());
        GameLibrary gamesLibrary;   // registers with WebServer

        // No ROMs yet: the system is listed anyway, with what it takes, so
        // the page can offer the first upload.
        {
            QScopedPointer<QNetworkReply> empty(request("/api/games"));
            const QJsonArray systems = QJsonDocument::fromJson(empty->readAll()).object()
                                           .value("systems").toArray();
            QCOMPARE(systems.size(), 1);
            QCOMPARE(systems.at(0).toObject().value("extensions").toArray().at(0).toString(),
                     QStringLiteral("nes"));
        }
        // Refused uploads say why.
        {
            QScopedPointer<QNetworkReply> bad(request("/api/games/nes/notes.txt", "PUT", "x"));
            QCOMPARE(bad->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
            QVERIFY(QJsonDocument::fromJson(bad->readAll()).object().value("error").toString()
                        .contains(QStringLiteral(".nes")));
            QScopedPointer<QNetworkReply> hidden(request("/api/games/nes/.x.nes", "PUT", "x"));
            QCOMPARE(hidden->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
            QScopedPointer<QNetworkReply> anon(request("/api/games/nes/a.nes", "PUT", "x", false));
            QCOMPARE(anon->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
            QVERIFY(!QFile::exists(games.filePath("nes/a.nes")));
        }

        QScopedPointer<QNetworkReply> put(request("/api/games/nes/mario.nes", "PUT",
                                                  QByteArrayLiteral("ROM")));
        QCOMPARE(put->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);

        QScopedPointer<QNetworkReply> list(request("/api/games"));
        QCOMPARE(list->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QJsonObject body = QJsonDocument::fromJson(list->readAll()).object();
        QVERIFY(body.value("retroarch").toBool());
        QCOMPARE(body.value("systems").toArray().size(), 1);

        QScopedPointer<QNetworkReply> del(request("/api/games/nes/mario.nes", "DELETE"));
        QCOMPARE(del->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);

        // Setting Games up from the phone: refused without an installer,
        // then a request for the installer, and its progress in the list.
        QTemporaryDir setup;
        qputenv("REEL_GAMES_SETUP_DIR", setup.path().toUtf8());
        {
            QScopedPointer<QNetworkReply> none(request("/api/games/setup", "POST", R"({"consoles":["nes"]})"));
            QCOMPARE(none->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 503);
        }
        QDir().mkpath(setup.filePath("inbox"));
        {
            QScopedPointer<QNetworkReply> anon(request("/api/games/setup", "POST", R"({"consoles":["nes"]})", false));
            QCOMPARE(anon->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
            QScopedPointer<QNetworkReply> bad(request("/api/games/setup", "POST", R"({"consoles":["doom"]})"));
            QCOMPARE(bad->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
            QScopedPointer<QNetworkReply> junk(request("/api/games/setup", "POST", R"({"consoles":"nes"})"));
            QCOMPARE(junk->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
            QVERIFY(!QFile::exists(setup.filePath("inbox/request")));
        }
        QScopedPointer<QNetworkReply> go(request("/api/games/setup", "POST", R"({"consoles":["nes","gba"]})"));
        QCOMPARE(go->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QVERIFY(QFile::exists(setup.filePath("inbox/request")));
        QScopedPointer<QNetworkReply> twice(request("/api/games/setup", "POST", R"({"consoles":["nes"]})"));
        QCOMPARE(twice->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 409);
        QScopedPointer<QNetworkReply> after(request("/api/games"));
        const QJsonObject withSetup = QJsonDocument::fromJson(after->readAll()).object();
        QCOMPARE(withSetup.value("setup").toObject().value("state").toString(), QStringLiteral("working"));
        QVERIFY(withSetup.value("setup").toObject().value("canSetUp").toBool());
        QCOMPARE(withSetup.value("consoles").toArray().size(), 5);
        qunsetenv("REEL_GAMES_SETUP_DIR");

        qunsetenv("REEL_GAMES_DIR");
        qunsetenv("REEL_LIBRETRO_DIR");
        qunsetenv("REEL_RETROARCH");
    }

    // The phone app's API: who the box is (no sign-in), pairing with the
    // TV's code (and not with a wrong or old one), and nothing to control
    // while nothing plays.
    void phoneAppApi()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QScopedPointer<QNetworkReply> info(request("/api/info", "GET", {}, false));
        QCOMPARE(code(info.data()), 200);
        const QJsonObject i = json(info.data());
        QCOMPARE(i.value("app").toString(), QStringLiteral("reely"));
        QCOMPARE(i.value("api").toInt(), 1);
        QVERIFY(!i.value("name").toString().isEmpty());
        // Waking it: where there's a default route, its card's MAC address.
        if (i.contains("wake")) {
            const QJsonObject w = i.value("wake").toObject();
            QVERIFY(QRegularExpression("^([0-9a-f]{2}:){5}[0-9a-f]{2}$").match(w.value("mac").toString()).hasMatch());
            QVERIFY(w.value("wired").isBool());
            qInfo("wake: %s", QJsonDocument(w).toJson(QJsonDocument::Compact).constData());
        }

        // No code on the TV yet: nothing pairs without the password.
        WebServer::dropPairingCode();
        QScopedPointer<QNetworkReply> none(request("/api/remote/pair", "POST", R"({"code":"abcdefgh"})", false));
        QCOMPARE(code(none.data()), 401);
        const QString tv = WebServer::newPairingCode();
        QCOMPARE(tv.size(), 8);
        QScopedPointer<QNetworkReply> wrong(request("/api/remote/pair", "POST", R"({"code":"zzzzzzzz"})", false));
        QCOMPARE(code(wrong.data()), 401);
        QScopedPointer<QNetworkReply> right(request("/api/remote/pair", "POST",
            QStringLiteral(R"({"code":"%1","name":"reely app"})").arg(tv).toUtf8(), false));
        QCOMPARE(code(right.data()), 200);
        const QByteArray phone = json(right.data()).value("token").toString().toUtf8();
        QVERIFY(phone.size() >= 32);
        const QByteArray saved = m_auth;
        m_auth = "Bearer " + phone;
        QScopedPointer<QNetworkReply> state(request("/api/remote/state"));
        QCOMPARE(code(state.data()), 200);
        // Nothing plays: no player actions, no picture.
        QScopedPointer<QNetworkReply> seek(request("/api/remote/player", "POST", R"({"action":"seek","delta":30})"));
        QCOMPARE(code(seek.data()), 409);
        QScopedPointer<QNetworkReply> art(request("/api/remote/artwork"));
        QCOMPARE(code(art.data()), 404);
        m_auth = saved;
        // Ten wrong codes void it; then even the right one fails.
        const QString again = WebServer::newPairingCode();
        for (int n = 0; n < 10; ++n) {
            QScopedPointer<QNetworkReply> r(request("/api/remote/pair", "POST", R"({"code":"zzzzzzzz"})", false));
            QCOMPARE(code(r.data()), 401);
        }
        QScopedPointer<QNetworkReply> late(request("/api/remote/pair", "POST",
            QStringLiteral(R"({"code":"%1"})").arg(again).toUtf8(), false));
        QCOMPARE(code(late.data()), 401);
        WebServer::dropPairingCode();
    }

    // A new password made on the TV ("Connect a phone") is in use at once,
    // the old one no longer signs in, and remembered phones are signed out.
    void newPasswordFromTheTv()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        QScopedPointer<QNetworkReply> pair(request("/api/remote/pair", "POST", R"({"name":"Old phone"})"));
        const QByteArray token = QJsonDocument::fromJson(pair->readAll()).object().value("token").toString().toUtf8();
        QVERIFY(!token.isEmpty());
        BoxInfo box;
        QCOMPARE(box.webPassword(), QStringLiteral("reely"));
        const QString fresh = box.newWebPassword();
        QCOMPARE(fresh.size(), 12);
        QCOMPARE(box.webPassword(), fresh);
        QScopedPointer<QNetworkReply> old(request("/api/status"));
        QCOMPARE(code(old.data()), 401);
        const QByteArray saved = m_auth;
        m_auth = "Bearer " + token;
        QScopedPointer<QNetworkReply> phone(request("/api/status"));
        QCOMPARE(code(phone.data()), 401);
        m_auth = "Basic " + ("reely:" + fresh).toUtf8().toBase64();
        QScopedPointer<QNetworkReply> now(request("/api/status"));
        QCOMPARE(code(now.data()), 200);
        m_auth = saved;
        QSettings().remove("web/password");
        WebServer::reloadLogin();
    }

    // Power: the sleep timer, "when nothing happens", the last minute (any
    // activity keeps the box on), and shutDownNow at zero. Short waits here.
    // Screensaver videos on the box: Apple's aerials (the catalogue read
    // from a tar over HTTPS whose chain ends in a pinned intermediate, the
    // groups, downloads, a broken-off file resumed, a wrong pin refused),
    // the old NASA set, uploads in pieces, removing.
    // The page is never kept by the browser past an update.
    void pageNotCached()
    {
        QScopedPointer<QNetworkReply> r(request("/", "GET", {}, false));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(r->rawHeader("Cache-Control"), QByteArray("no-cache"));
    }

    void screensaverVideos()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        if (QStandardPaths::findExecutable("openssl").isEmpty())
            QSKIP("needs openssl to make test certificates");
        QTemporaryDir certs, dir;
        auto ssl = [&](const QStringList &args) {
            QProcess p;
            p.setWorkingDirectory(certs.path());
            p.start("openssl", args);
            QVERIFY(p.waitForFinished(20000));
            QVERIFY2(p.exitCode() == 0, p.readAllStandardError().constData());
        };
        QFile ext(certs.filePath("ext.cnf"));
        QVERIFY(ext.open(QIODevice::WriteOnly));
        ext.write("[ca]\nbasicConstraints=critical,CA:TRUE\nkeyUsage=keyCertSign,cRLSign\n"
                  "[leaf]\nbasicConstraints=CA:FALSE\nsubjectAltName=IP:127.0.0.1\nextendedKeyUsage=serverAuth\n");
        ext.close();
        ssl({"req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "root.key", "-out", "root.pem",
             "-days", "2", "-subj", "/CN=Test Root", "-addext", "basicConstraints=critical,CA:TRUE"});
        ssl({"req", "-newkey", "rsa:2048", "-nodes", "-keyout", "ca.key", "-out", "ca.csr", "-subj", "/CN=Test Intermediate"});
        ssl({"x509", "-req", "-in", "ca.csr", "-CA", "root.pem", "-CAkey", "root.key", "-CAcreateserial",
             "-out", "ca.pem", "-days", "2", "-extfile", "ext.cnf", "-extensions", "ca"});
        ssl({"req", "-newkey", "rsa:2048", "-nodes", "-keyout", "leaf.key", "-out", "leaf.csr", "-subj", "/CN=127.0.0.1"});
        ssl({"x509", "-req", "-in", "leaf.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial",
             "-out", "leaf.pem", "-days", "2", "-extfile", "ext.cnf", "-extensions", "leaf"});
        auto cert = [&](const char *f) { return QSslCertificate::fromPath(certs.filePath(f)).value(0); };
        QFile keyFile(certs.filePath("leaf.key"));
        QVERIFY(keyFile.open(QIODevice::ReadOnly));
        QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
        conf.setLocalCertificateChain({cert("leaf.pem"), cert("ca.pem")});
        conf.setPrivateKey(QSslKey(&keyFile, QSsl::Rsa));
        const QByteArray pin = cert("ca.pem").digest(QCryptographicHash::Sha256).toHex();

        // Apple's side: the catalogue tar and the videos (100 KB each; ranges honoured).
        QHttpServer site; // before the socket server it takes over (destroyed after it)
        QSslServer tcp;
        tcp.setSslConfiguration(conf);
        QVERIFY(tcp.listen(QHostAddress::LocalHost));
        const QString base = QStringLiteral("https://127.0.0.1:%1").arg(tcp.serverPort());
        auto asset = [&](const char *id, const char *label, const char *file, const char *scene = nullptr) {
            QJsonObject a{{"id", id}, {"accessibilityLabel", label}, {"timeOfDay", "day"}};
            if (file)
                a.insert("url-1080-H264", base + "/v/" + file);
            a.insert("url-4K-SDR", base + "/v/4k.mov");
            if (scene)
                a.insert("scene", scene);
            return a;
        };
        const QByteArray entries = QJsonDocument(QJsonObject{{"assets", QJsonArray{
            asset("AAAA1111-0000", "Dubai", "dubai.mov"),
            asset("BBBB2222-0000", "Palau Jellies", "jellies.mov"),
            asset("CCCC3333-0000", "Korea and Japan Night", "comp_GMT026_night.mov"),
            asset("DDDD4444-0000", "Antarctica", "antarctica.mov", "space"),
            [&] { QJsonObject y = asset("EEEE5555-0000", "Yosemite", "yosemite.mov");
                  y.insert("pointsOfInterest", QJsonObject{{"40", "A_40"}, {"0", "A_0"}, {"120", "L"}, {"300", "NOT_THERE"}}); return y; }(),
            asset("FFFF6666-0000", "HEVC only", nullptr),            // no 1080p H.264: left out
            asset("AAAA1111-0000", "Dubai again", "dubai2.mov"),     // the same id twice: once
        }}}).toJson();
        QByteArray tar(512, '\0');
        memcpy(tar.data(), "resources/entries.json", 22);
        const QByteArray size = QByteArray::number(entries.size(), 8).rightJustified(11, '0');
        memcpy(tar.data() + 124, size.constData(), 11);
        tar[156] = '0';
        tar += entries + QByteArray((512 - entries.size() % 512) % 512, '\0');
        // The texts, as Apple has them: a binary property list per language.
        const QByteArray texts = QByteArray::fromHex("62706c6973743030d4010203040506070853415f3054415f3430514c514e6f101500480061006c006600a00044006f006d006500200069006e000a0059006f00730065006d0069007400655b4e65766164612046616c6c6f101b004c00610067006f0020004e006f007200640065006e0073006b006a00f6006c0064002020130020201c004300680069006c0065201d5f101478787878787878787878787878787878787878780811151a1c1e4b579000000000000001010000000000000009000000000000000000000000000000a7");
        for (const char *lang : {"nl", "en"}) {
            QByteArray head(512, '\0');
            const QByteArray name = QByteArray("./TVIdleScreenStrings.bundle/") + lang + ".lproj/Localizable.nocache.strings";
            const QByteArray body = lang[0] == 'e' ? texts : QByteArray("not this one");
            memcpy(head.data(), name.constData(), size_t(name.size()));
            memcpy(head.data() + 124, QByteArray::number(body.size(), 8).rightJustified(11, '0').constData(), 11);
            head[156] = '0';
            tar += head + body + QByteArray((512 - body.size() % 512) % 512, '\0');
        }
        tar += QByteArray(1024, '\0');
        QCOMPARE(ScreensaverClips::strings(texts).size(), 4);
        for (qsizetype n = 0; n < texts.size(); ++n) {            // broken in any way: no crash
            QByteArray broken = texts;
            broken[n] = char(~broken.at(n));
            ScreensaverClips::strings(broken);
            ScreensaverClips::strings(texts.left(n));
        }

        QVERIFY(site.bind(&tcp));
        const QByteArray video(100 * 1024, 'v');
        int ranged = 0;
        QStringList fetched;
        site.route(QStringLiteral("/resources.tar"), QHttpServerRequest::Method::Get, [&] {
            return QHttpServerResponse("application/x-tar", tar);
        });
        site.route(QStringLiteral("/v/<arg>"), QHttpServerRequest::Method::Get,
                   [&](const QString &file, const QHttpServerRequest &req) {
            fetched << file;
            const QByteArray range = req.headers().value("range").toByteArray();
            if (range.startsWith("bytes=")) {
                ++ranged;
                const qint64 from = range.mid(6).chopped(1).toLongLong();
                return QHttpServerResponse("video/quicktime", video.mid(from), QHttpServerResponse::StatusCode::PartialContent);
            }
            return QHttpServerResponse("video/quicktime", video);
        });

        ScreensaverClips clips;
        clips.setFolder(dir.path());
        clips.setSpaceCheck(false);
        clips.setCatalogueUrls({base + "/missing.tar", base + "/resources.tar"}); // the first fails: the next is tried
        clips.setPinnedCa(pin);

        QScopedPointer<QNetworkReply> anon(request("/api/screensaver", "GET", {}, false));
        QCOMPARE(code(anon.data()), 401);
        QScopedPointer<QNetworkReply> st(request("/api/screensaver"));
        QCOMPARE(code(st.data()), 200);
        auto apple = [&] { return clips.status().value("sets").toList().first().toMap(); };
        QTRY_VERIFY_WITH_TIMEOUT(!apple().value("groups").toList().isEmpty(), 15000);
        QMap<QString, int> counts;
        for (const QVariant &g : apple().value("groups").toList())
            counts[g.toMap().value("id").toString()] = g.toMap().value("count").toInt();
        QCOMPARE(counts, (QMap<QString, int>{{"cities", 1}, {"nature", 1}, {"sea", 1}, {"space", 2}}));
        QVERIFY(QFile::exists(dir.filePath(".apple-aerials.json")));

        // Cities and the sea; the Yosemite file broke off last time.
        QFile part(dir.filePath(".apple-eeee55550000.mov.part"));
        QVERIFY(part.open(QIODevice::WriteOnly));
        part.write(video.left(40 * 1024));
        part.close();
        QScopedPointer<QNetworkReply> get(request("/api/screensaver/get", "POST", R"({"groups":["cities","sea","nature"]})"));
        QCOMPARE(code(get.data()), 200);
        QTRY_VERIFY_WITH_TIMEOUT(!apple().contains("downloading"), 15000);
        QVERIFY2(!apple().contains("error"), qPrintable(apple().value("error").toString()));
        QCOMPARE(QSet<QString>(fetched.cbegin(), fetched.cend()), (QSet<QString>{"dubai.mov", "jellies.mov", "yosemite.mov"}));
        QCOMPARE(ranged, 1);
        QCOMPARE(QFileInfo(dir.filePath("apple-eeee55550000.mov")).size(), video.size());
        QStringList names;
        for (const QVariant &c : clips.clips())
            names << c.toMap().value("name").toString();
        names.sort();
        QCOMPARE(names, (QStringList{"Dubai", "Palau Jellies", "Yosemite"}));
        QCOMPARE(clips.clips().first().toMap().value("set").toString(), QStringLiteral("apple"));
        const auto places = [&](ScreensaverClips &c, const char *name) {
            for (const QVariant &v : c.clips())
                if (v.toMap().value("name").toString() == QLatin1String(name))
                    return v.toMap().value("places").toList();
            return QVariantList{QStringLiteral("no such clip")};
        };
        ScreensaverClips later;                               // the next time reely starts
        later.setFolder(dir.path());
        for (ScreensaverClips *c : {&clips, &later}) {
            QCOMPARE(places(*c, "Dubai").size(), 0);
            const QVariantList y = places(*c, "Yosemite");
            QCOMPARE(y.size(), 3);
            QCOMPARE(y.at(0).toList().at(0).toInt(), 0);
            QCOMPARE(y.at(0).toList().at(1).toString(), QStringLiteral("Half Dome in Yosemite"));
            QCOMPARE(y.at(1).toList().at(0).toInt(), 40);
            QCOMPARE(y.at(2).toList().at(1).toString(), QStringLiteral("Lago Nordenskjöld – “Chile”"));
        }
        WebServer::setScreensaver(&clips);
        QScopedPointer<QNetworkReply> bad(request("/api/screensaver/get", "POST", R"({"groups":["nope"]})"));
        QCOMPARE(code(bad.data()), 400);

        // "A few of each": only as many as asked.
        fetched.clear();
        QScopedPointer<QNetworkReply> few(request("/api/screensaver/get", "POST", R"({"groups":["space"],"each":1})"));
        QCOMPARE(code(few.data()), 200);
        QTRY_VERIFY_WITH_TIMEOUT(!apple().contains("downloading"), 15000);
        QCOMPARE(fetched.size(), 1);
        QCOMPARE(clips.clips().size(), 4);

        // A chain without the pinned certificate is refused.
        QTemporaryDir other;
        ScreensaverClips strict;
        strict.setFolder(other.path());
        strict.setCatalogueUrls({base + "/resources.tar"});
        strict.setPinnedCa(QByteArray(64, '0'));
        WebServer::setScreensaver(&clips); // the web page stays with the first
        strict.refreshCatalogue(true);
        QTRY_VERIFY_WITH_TIMEOUT(strict.status().value("sets").toList().first().toMap().contains("error"), 15000);
        QVERIFY(strict.status().value("sets").toList().first().toMap().value("groups").toList().isEmpty());

        // Removing a group.
        QScopedPointer<QNetworkReply> rm(request("/api/screensaver/remove-set", "POST", R"({"set":"apple","groups":["cities"]})"));
        QCOMPARE(code(rm.data()), 200);
        QVERIFY(!QFile::exists(dir.filePath("apple-aaaa11110000.mov")));
        QCOMPARE(clips.clips().size(), 3);

        // The old NASA set: shown while it's there, removable.
        QFile nasa(dir.filePath("nasa-hurricane-irene.mov"));
        QVERIFY(nasa.open(QIODevice::WriteOnly));
        nasa.write("x");
        nasa.close();
        const QVariantMap old = clips.status().value("sets").toList().value(1).toMap();
        QVERIFY(old.value("retired").toBool());
        QCOMPARE(old.value("have").toInt(), 1);
        QScopedPointer<QNetworkReply> rmOld(request("/api/screensaver/remove-set", "POST", R"({"set":"nasa-earth"})"));
        QVERIFY(!nasa.exists());
        QCOMPARE(clips.status().value("sets").toList().size(), 1);
        removeEverything(dir.path());

        // Your own video, in pieces; out of order is refused with how far it got.
        QScopedPointer<QNetworkReply> p1(request("/api/screensaver-upload?file=my%20flight.mp4&offset=0&total=10", "POST", "01234"));
        QCOMPARE(code(p1.data()), 200);
        QScopedPointer<QNetworkReply> skip(request("/api/screensaver-upload?file=my%20flight.mp4&offset=7", "POST", "789"));
        QCOMPARE(code(skip.data()), 409);
        QCOMPARE(json(skip.data()).value("have").toInt(), 5);
        QScopedPointer<QNetworkReply> p2(request("/api/screensaver-upload?file=my%20flight.mp4&offset=5", "POST", "56789"));
        QCOMPARE(json(p2.data()).value("have").toInt(), 10);
        QVERIFY(clips.clips().isEmpty()); // not until it's whole
        QScopedPointer<QNetworkReply> done(request("/api/screensaver-upload?file=my%20flight.mp4&done=1", "POST"));
        QCOMPARE(json(done.data()).value("file").toString(), QStringLiteral("my flight.mp4"));
        QFile mine(dir.filePath("my flight.mp4"));
        QVERIFY(mine.open(QIODevice::ReadOnly));
        QCOMPARE(mine.readAll(), QByteArray("0123456789"));
        QCOMPARE(clips.clips().first().toMap().value("name").toString(), QStringLiteral("my flight"));
        QCOMPARE(clips.clips().first().toMap().value("set").toString(), QString());
        // The same name again never replaces it.
        QScopedPointer<QNetworkReply> q1(request("/api/screensaver-upload?file=my%20flight.mp4&offset=0", "POST", "x"));
        QScopedPointer<QNetworkReply> q2(request("/api/screensaver-upload?file=my%20flight.mp4&done=1", "POST"));
        QCOMPARE(json(q2.data()).value("file").toString(), QStringLiteral("my flight (2).mp4"));
        // Only plain video file names.
        for (const char *badName : {"notes.txt", ".hidden.mp4", "..%2Fescape.mp4", "a%2Fb.mp4", "nothing"}) {
            QScopedPointer<QNetworkReply> r(request(QStringLiteral("/api/screensaver-upload?file=%1&offset=0").arg(QLatin1String(badName)), "POST", "x"));
            QCOMPARE(code(r.data()), 400);
        }
        QVERIFY(!QFile::exists(dir.filePath("../escape.mp4")));

        QScopedPointer<QNetworkReply> del(request("/api/screensaver/remove", "POST", R"({"file":"my flight.mp4"})"));
        QCOMPARE(code(del.data()), 200);
        QVERIFY(!mine.exists());
        QScopedPointer<QNetworkReply> delBad(request("/api/screensaver/remove", "POST", R"({"file":"../../etc/passwd"})"));
        QCOMPARE(code(delBad.data()), 400);
        QCOMPARE(clips.clips().size(), 1);
    }

    // Sorting Apple's aerials into groups.
    void aerialGroups()
    {
        QCOMPARE(ScreensaverClips::groupOf("", "Hong Kong", "x"), QStringLiteral("cities"));
        QCOMPARE(ScreensaverClips::groupOf("", "Alaskan Jellies", "x"), QStringLiteral("sea"));
        QCOMPARE(ScreensaverClips::groupOf("", "California Dolphins", "x"), QStringLiteral("sea"));
        QCOMPARE(ScreensaverClips::groupOf("", "Caribbean", "https://a/comp_GMT329_x.mov"), QStringLiteral("space"));
        QCOMPARE(ScreensaverClips::groupOf("", "Caribbean", "https://a/comp_A105_x.mov"), QStringLiteral("nature"));
        QCOMPARE(ScreensaverClips::groupOf("", "Monument Valley, Utah", "x"), QStringLiteral("nature"));
        QCOMPARE(ScreensaverClips::groupOf("", "New York Night", "x"), QStringLiteral("cities"));
        QCOMPARE(ScreensaverClips::groupOf("space", "Antarctica", "x"), QStringLiteral("space"));
        QCOMPARE(ScreensaverClips::groupOf("city", "Somewhere", "x"), QStringLiteral("cities"));
        QCOMPARE(ScreensaverClips::groupOf("underwater", "Somewhere", "x"), QStringLiteral("sea"));
        QCOMPARE(ScreensaverClips::groupOf("landscape", "Somewhere", "x"), QStringLiteral("nature"));
    }

    void power()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());   // its setting is saved
        Power p;
        p.setTimings(3, 1500);   // a 3 s last minute; an "hour" of 1.5 s
        QSignalSpy off(&p, &Power::shutDownNow);

        QScopedPointer<QNetworkReply> anon(request("/api/power", "GET", {}, false));
        QCOMPARE(code(anon.data()), 401);
        QScopedPointer<QNetworkReply> st(request("/api/power"));
        QJsonObject o = json(st.data());
        QCOMPARE(o.value("sleep").toObject().value("mode").toString(), QString());
        QCOMPARE(o.value("idleHours").toInt(), 0);

        // The sleep timer: set, shown, off.
        QScopedPointer<QNetworkReply> set(request("/api/power/sleep", "POST", R"({"minutes":30})"));
        o = json(set.data());
        QCOMPARE(o.value("sleep").toObject().value("mode").toString(), QStringLiteral("timer"));
        QCOMPARE(o.value("sleep").toObject().value("minutesLeft").toInt(), 30);
        QScopedPointer<QNetworkReply> bad(request("/api/power/sleep", "POST", R"({"minutes":-5})"));
        QCOMPARE(code(bad.data()), 400);
        QScopedPointer<QNetworkReply> clear(request("/api/power/sleep", "POST", R"({"minutes":0})"));
        QCOMPARE(json(clear.data()).value("sleep").toObject().value("mode").toString(), QString());

        // When what's playing ends: the last minute starts when it ends; a
        // button press keeps the box on (and the timer is done).
        QScopedPointer<QNetworkReply> end(request("/api/power/sleep", "POST", R"({"end":true})"));
        QCOMPARE(json(end.data()).value("sleep").toObject().value("mode").toString(), QStringLiteral("end"));
        p.playbackEnded();
        QVERIFY(p.warning());
        QCOMPARE(p.warningReason(), QStringLiteral("sleep"));
        QScopedPointer<QNetworkReply> stay(request("/api/power/stay", "POST"));
        QCOMPARE(code(stay.data()), 200);
        QVERIFY(!p.warning());
        QCOMPARE(p.sleepMode(), QString());

        // Nobody presses: switched off at zero.
        p.setSleepAtEnd();
        p.playbackEnded();
        QTRY_COMPARE_WITH_TIMEOUT(off.count(), 1, 6000);
        QVERIFY(!p.warning());

        // When nothing happens: not while busy (watching), then the last minute.
        QScopedPointer<QNetworkReply> idle(request("/api/power/idle", "POST", R"({"hours":1})"));
        QCOMPARE(json(idle.data()).value("idleHours").toInt(), 1);
        QCOMPARE(QSettings().value("power/idleHours").toInt(), 1);
        QScopedPointer<QNetworkReply> badIdle(request("/api/power/idle", "POST", R"({"hours":99})"));
        QCOMPARE(code(badIdle.data()), 400);
        p.setBusy(true);
        QTest::qWait(2500);
        QVERIFY(!p.warning());
        p.setBusy(false);
        QTRY_VERIFY_WITH_TIMEOUT(p.warning(), 4000);
        QCOMPARE(p.warningReason(), QStringLiteral("idle"));
        p.activity();
        QVERIFY(!p.warning());
        QCOMPARE(off.count(), 1);
        QScopedPointer<QNetworkReply> never(request("/api/power/idle", "POST", R"({"hours":0})"));
        QCOMPARE(json(never.data()).value("idleHours").toInt(), 0);
        QTest::qWait(2000);
        QVERIFY(!p.warning());
        QScopedPointer<QNetworkReply> unknown(request("/api/power/explode", "POST"));
        QCOMPARE(code(unknown.data()), 404);
        qunsetenv("XDG_CONFIG_HOME");
    }

    // Backup: settings, saves, states and covers in one file; restoring
    // checks every name first (nothing outside those places), writes them
    // back and restarts reely.
    void backupAndRestore()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        QTemporaryDir home;
        const QByteArray oldHome = qgetenv("HOME"), oldConfig = qgetenv("XDG_CONFIG_HOME"), oldData = qgetenv("XDG_DATA_HOME");
        qputenv("HOME", home.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", home.filePath(".config").toUtf8());
        qputenv("XDG_DATA_HOME", home.filePath(".local/share").toUtf8());
        auto put = [&](const QString &rel, const QByteArray &data) {
            QDir().mkpath(QFileInfo(home.filePath(rel)).absolutePath());
            QFile f(home.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        auto get = [&](const QString &rel) {
            QFile f(home.filePath(rel));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        { QSettings s; s.setValue("test/server", "jellyfin.lan"); s.sync(); }
        put(".config/retroarch/saves/Mario.srm", "SAVE1");
        put(".config/retroarch/states/snes/Mario.state", "STATE1");
        // (Qt's test mode keeps settings and data in its own folders: ask it.)
        const QString artFile = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                                + "/reely/boxart/snes/Mario.png";
        const QString confFile = QSettings().fileName();
        QDir().mkpath(QFileInfo(artFile).absolutePath());
        { QFile f(artFile); QVERIFY(f.open(QIODevice::WriteOnly)); f.write("PNG1"); }
        auto read = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); };
        put("games/snes/Mario.sfc", "ROM: not in a backup");

        QScopedPointer<QNetworkReply> anon(request("/api/backup", "GET", {}, false));
        QCOMPARE(code(anon.data()), 401);
        QScopedPointer<QNetworkReply> dl(request("/api/backup"));
        QCOMPARE(code(dl.data()), 200);
        QVERIFY(dl->rawHeader("Content-Disposition").startsWith("attachment; filename=\"reely-backup-"));
        const QByteArray file = dl->readAll();
        const QJsonObject files = QJsonDocument::fromJson(file).object().value("files").toObject();
        const QStringList names = files.keys();
        QCOMPARE(QSet<QString>(names.cbegin(), names.cend()),
                 (QSet<QString>{"settings", "saves/Mario.srm", "states/snes/Mario.state", "boxart/snes/Mario.png"}));
        QVERIFY(QByteArray::fromBase64(files.value("settings").toString().toLatin1()).contains("jellyfin.lan"));

        // On a "new box": nothing there; restore it.
        QDir(home.filePath(".config")).removeRecursively();
        QFile::remove(artFile);
        QFile::remove(confFile);
        QSignalSpy restarting(m_server, &WebServer::restartRequested);
        QScopedPointer<QNetworkReply> back(request("/api/backup/restore", "POST", file));
        QCOMPARE(code(back.data()), 200);
        QCOMPARE(get(".config/retroarch/saves/Mario.srm"), QByteArray("SAVE1"));
        QCOMPARE(get(".config/retroarch/states/snes/Mario.state"), QByteArray("STATE1"));
        QCOMPARE(read(artFile), QByteArray("PNG1"));
        QVERIFY(read(confFile).contains("jellyfin.lan"));
        QVERIFY(restarting.wait(3000));

        // Refused, and nothing written: not a backup, damaged, or a name
        // outside the places a backup holds.
        auto refused = [&](const QByteArray &body) {
            QScopedPointer<QNetworkReply> r(request("/api/backup/restore", "POST", body));
            return code(r.data()) == 400;
        };
        QVERIFY(refused("not json"));
        QVERIFY(refused(R"({"files":{}})"));
        QVERIFY(refused(R"({"reely-backup":1,"files":{"saves/x.srm":"U0FWRQ=="}})"));          // no settings
        QVERIFY(refused(R"({"reely-backup":1,"files":{"settings":"eA==","saves/../../.bashrc":"eA=="}})"));
        QVERIFY(refused(R"({"reely-backup":1,"files":{"settings":"eA==","games/snes/x.sfc":"eA=="}})"));
        QVERIFY(refused(R"({"reely-backup":1,"files":{"settings":"eA==","saves":"eA=="}})"));
        QVERIFY(refused(R"({"reely-backup":1,"files":{"settings":"!!!not base64"}})"));
        QVERIFY(!QFile::exists(home.filePath(".bashrc")));
        QVERIFY(read(confFile).contains("jellyfin.lan"));   // untouched by the refused ones

        qputenv("HOME", oldHome);
        oldConfig.isEmpty() ? qunsetenv("XDG_CONFIG_HOME") : qputenv("XDG_CONFIG_HOME", oldConfig);
        oldData.isEmpty() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", oldData);
    }

    // The phone app's library: signed in only; answers that come later; a
    // picture only by a key the library handed out; play by a known id.
    void phoneLibrary()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        {
            QScopedPointer<QNetworkReply> none(request("/api/library/home"));
            QCOMPARE(code(none.data()), 503);
        }
        FakeLibrary lib;
        WebServer::setLibrary(&lib);
        {
            QScopedPointer<QNetworkReply> anon(request("/api/library/home", "GET", {}, false));
            QCOMPARE(code(anon.data()), 401);
            QScopedPointer<QNetworkReply> anonImage(request("/api/library/image/k1", "GET", {}, false));
            QCOMPARE(code(anonImage.data()), 401);
            QScopedPointer<QNetworkReply> anonPlay(request("/api/library/play", "POST", R"({"id":"e1"})", false));
            QCOMPARE(code(anonPlay.data()), 401);
            QVERIFY(lib.lastPlayed.isEmpty());
        }
        lib.signedIn = false;
        {
            QScopedPointer<QNetworkReply> out(request("/api/library/home"));
            QCOMPARE(code(out.data()), 409);
        }
        lib.signedIn = true;
        QScopedPointer<QNetworkReply> home(request("/api/library/home"));
        QCOMPARE(code(home.data()), 200);
        QCOMPARE(json(home.data()).value("rows").toArray().first().toObject().value("title").toString(), QStringLiteral("Next Up"));
        QScopedPointer<QNetworkReply> items(request("/api/library/items/lib-movies"));
        QCOMPARE(json(items.data()).value("parent").toString(), QStringLiteral("lib-movies"));
        QScopedPointer<QNetworkReply> item(request("/api/library/item/s1?season=2"));
        QCOMPARE(json(item.data()).value("season").toInt(), 2);
        QScopedPointer<QNetworkReply> itemDefault(request("/api/library/item/s1"));
        QCOMPARE(json(itemDefault.data()).value("season").toInt(), -1);
        QScopedPointer<QNetworkReply> search(request("/api/library/search?q=dune%20part"));
        QCOMPARE(json(search.data()).value("asked").toString(), QStringLiteral("dune part"));
        QScopedPointer<QNetworkReply> empty(request("/api/library/search?q=%20"));
        QVERIFY(json(empty.data()).value("movies").isArray());

        // Pictures: a key handed out, fetched from the server (here a
        // stand-in that serves a PNG); unknown keys are never fetched.
        QTcpServer pictures;
        QVERIFY(pictures.listen(QHostAddress::LocalHost));
        int fetched = 0;
        connect(&pictures, &QTcpServer::newConnection, &pictures, [&] {
            QTcpSocket *s = pictures.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [s, &fetched] {
                s->readAll();
                ++fetched;
                const QByteArray png("\x89PNG\r\n\x1a\nfake");
                s->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: " + QByteArray::number(png.size())
                         + "\r\nConnection: close\r\n\r\n" + png);
                s->disconnectFromHost();
            });
        });
        lib.pictureUrl = QStringLiteral("http://127.0.0.1:%1/p.png").arg(pictures.serverPort());
        QScopedPointer<QNetworkReply> picture(request("/api/library/image/k1"));
        QCOMPARE(code(picture.data()), 200);
        QVERIFY(picture->readAll().startsWith("\x89PNG"));
        QScopedPointer<QNetworkReply> again(request("/api/library/image/k1"));
        QCOMPARE(code(again.data()), 200);
        QCOMPARE(fetched, 1);                                  // the second came from the cache
        QScopedPointer<QNetworkReply> unknown(request("/api/library/image/http%3A%2F%2Fevil"));
        QCOMPARE(code(unknown.data()), 404);
        QCOMPARE(fetched, 1);

        // Play on the TV, watched, favourite: known ids only.
        QScopedPointer<QNetworkReply> play(request("/api/library/play", "POST", R"({"id":"e1","fromStart":true})"));
        QCOMPARE(code(play.data()), 200);
        QCOMPARE(lib.lastPlayed, QStringLiteral("e1"));
        QVERIFY(lib.fromStart);
        QScopedPointer<QNetworkReply> other(request("/api/library/play", "POST", R"({"id":"x9"})"));
        QCOMPARE(code(other.data()), 404);
        QScopedPointer<QNetworkReply> noId(request("/api/library/play", "POST", R"({})"));
        QCOMPARE(code(noId.data()), 400);
        QScopedPointer<QNetworkReply> watched(request("/api/library/played", "POST", R"({"id":"e1","played":true})"));
        QCOMPARE(code(watched.data()), 200);
        QScopedPointer<QNetworkReply> fav(request("/api/library/favorite", "POST", R"({"id":"e1","favorite":true})"));
        QCOMPARE(code(fav.data()), 200);
        QScopedPointer<QNetworkReply> bogus(request("/api/library/delete", "POST", R"({"id":"e1"})"));
        QCOMPARE(code(bogus.data()), 404);
        WebServer::setLibrary(nullptr);
    }

    // Updates: GET /api/update is the updater's status; check, install and
    // restart drop a request in its inbox; one at a time; not set up → 404.
    // The video apps from the phone page, YouTube played by a stand-in yt-dlp.
    void videoApps()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir dir;
        QFile::remove(VideoHub::storePath());
        QFile::remove(VideoHub::cachePath());   // a channel list left by an earlier run
        QFile f(dir.filePath("yt-dlp"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\necho '{\"id\":\"abcdefghijk\",\"title\":\"Night train\",\"url\":\"https://www.youtube.com/watch?v=abcdefghijk\","
                "\"channel\":\"Slow Rails\",\"channel_id\":\"UCabcdefghijklmnopqrstuv\",\"duration\":60}'\n");
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        f.close();
        VideoHub hub;
        hub.addSource(new YouTubeSource([&] { return f.fileName(); }));
        QScopedPointer<QNetworkReply> anon(request("/api/videos/search", "POST", R"({"app":"youtube","text":"x"})", false));
        QCOMPARE(code(anon.data()), 401);
        QScopedPointer<QNetworkReply> early(request("/api/videos/play", "POST", R"({"key":"youtube:abcdefghijk"})"));
        QCOMPARE(code(early.data()), 404);
        QScopedPointer<QNetworkReply> found(request("/api/videos/search", "POST", R"({"app":"youtube","text":"train"})"));
        QCOMPARE(json(found.data()).value("videos").toArray().first().toObject().value("title").toString(), QStringLiteral("Night train"));
        QSignalSpy play(&hub, &VideoHub::playRequested);
        QScopedPointer<QNetworkReply> go(request("/api/videos/play", "POST", R"({"key":"youtube:abcdefghijk"})"));
        QCOMPARE(code(go.data()), 200);
        QCOMPARE(play.size(), 1);
        QScopedPointer<QNetworkReply> follow(request("/api/videos/follow", "POST", R"({"app":"youtube","text":"@slowrails"})"));
        QCOMPARE(json(follow.data()).value("name").toString(), QStringLiteral("Slow Rails"));
        QScopedPointer<QNetworkReply> badFollow(request("/api/videos/follow", "POST", R"({"app":"youtube","text":"--exec x"})"));
        QCOMPARE(code(badFollow.data()), 502);
        QScopedPointer<QNetworkReply> later(request("/api/videos/later", "POST", R"({"key":"youtube:abcdefghijk","on":true})"));
        QJsonObject o = json(later.data());
        QCOMPARE(o.value("later").toArray().size(), 1);
        QCOMPARE(o.value("channels").toArray().size(), 1);
        QScopedPointer<QNetworkReply> off(request("/api/videos/app", "POST", R"({"app":"youtube","on":false})"));
        QVERIFY(!json(off.data()).value("apps").toArray().first().toObject().value("on").toBool());
        QSettings().remove("videos");
        // The TV's search page: the phone offers its keyboard.
        hub.setProperty("searchActive", true);
        QScopedPointer<QNetworkReply> state(request("/api/remote/state"));
        QVERIFY(json(state.data()).value("search").isObject());
        // Its search key: on to the results, not a key press on the TV.
        hub.setProperty("searchOpen", true);
        RemoteControl remote(nullptr);
        WebServer::setRemote(&remote);
        QSignalSpy submitted(&hub, &VideoHub::searchSubmitted);
        QScopedPointer<QNetworkReply> enter(request("/api/remote/key", "POST", R"({"key":"enter"})"));
        QCOMPARE(code(enter.data()), 200);
        QCOMPARE(submitted.size(), 1);
        WebServer::setRemote(nullptr);
        hub.setProperty("searchOpen", false);
        hub.setProperty("searchActive", false);
        // What's followed is in a backup.
        QScopedPointer<QNetworkReply> saved(request("/api/backup"));
        QVERIFY(json(saved.data()).value("files").toObject().contains("videos"));
        QFile::remove(VideoHub::storePath());
    }

    // The Sound check (where the sound goes, test tones, choosing an
    // output through the helper, unmuting) and admin logins, with the
    // helper played by the test.
    void soundAndAdmin()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir dir;
        auto write = [&](const QString &name, const QByteArray &text) {
            QDir().mkpath(QFileInfo(dir.filePath(name)).path());
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        };
        write("asound/cards", " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n                      HDA Intel PCH at 0xa1210000\n");
        write("asound/pcm", "00-00: ALC233 Analog : ALC233 Analog : playback 1 : capture 1\n"
                            "00-03: HDMI 0 : HDMI 0 : playback 1\n00-07: HDMI 1 : HDMI 1 : playback 1\n");
        write("asound/card0/eld#2.0", "monitor_present\t\t0\neld_valid\t\t0\n");
        write("asound/card0/eld#2.1", "monitor_present\t\t1\neld_valid\t\t1\nmonitor_name\t\tLG TV SSCR2\n");
        write("asound.conf", "pcm.reely_hdmi {\n type dmix\n slave { pcm \"hw:CARD=PCH,DEV=3\" }\n}\n");
        write("passwd", "root:x:0:0:root:/root:/bin/bash\nreely:x:1000:1000::/home/reely:/bin/bash\n"
                        "pat:x:1001:1001::/home/pat:/bin/bash\nnobody:x:65534:65534::/:/usr/sbin/nologin\n");
        write("sshd", "");
        QDir().mkpath(dir.filePath("upd/inbox"));
        qputenv("REEL_ASOUND", dir.filePath("asound").toUtf8());
        qputenv("REEL_ASOUND_CONF", dir.filePath("asound.conf").toUtf8());
        qputenv("REEL_UPDATE_DIR", dir.filePath("upd").toUtf8());
        qputenv("REEL_PASSWD", dir.filePath("passwd").toUtf8());
        qputenv("REEL_SSHD", dir.filePath("sshd").toUtf8());

        Updater up;
        QVERIFY(up.supported());
        SoundCheck sound(&up);
        QStringList tones;
        sound.setTonePlayer([&](const QString &device, std::function<void(const QString &)> done) {
            tones << device;
            QTimer::singleShot(50, [done, device] { done(device.contains("DEV=0") ? "no sound card there" : QString()); });
        });
        WebServer::setSound(&sound);

        // What it shows.
        AudioLevel::instance()->setMuted(true);
        QScopedPointer<QNetworkReply> st(request("/api/sound"));
        QJsonObject o = json(st.data());
        QVERIFY(o.value("muted").toBool());
        QCOMPARE(o.value("now").toObject().value("how").toString(), QStringLiteral("asound"));
        const QJsonArray outs = o.value("outputs").toArray();
        QCOMPARE(outs.size(), 3);
        QVERIFY(!outs.at(0).toObject().value("hdmi").toBool());
        QVERIFY(outs.at(1).toObject().value("current").toBool());
        QCOMPARE(outs.at(1).toObject().value("tv").toString(), QStringLiteral("LG TV SSCR2"));
        QCOMPARE(o.value("tvs").toArray().first().toObject().value("name").toString(), QStringLiteral("LG TV SSCR2"));
        QScopedPointer<QNetworkReply> un(request("/api/sound/unmute", "POST", "{}"));
        QVERIFY(!json(un.data()).value("muted").toBool());

        // Test tones: the output in use through the mixer, the others straight.
        QScopedPointer<QNetworkReply> t1(request("/api/sound/test", "POST", R"({"card":"PCH","dev":7})"));
        QCOMPARE(code(t1.data()), 200);
        QTRY_COMPARE(sound.status().value("test").toMap().value("state").toString(), QStringLiteral("done"));
        QScopedPointer<QNetworkReply> t2(request("/api/sound/test", "POST", R"({"card":"PCH","dev":3})"));
        QTRY_COMPARE(sound.status().value("test").toMap().value("state").toString(), QStringLiteral("done"));
        QScopedPointer<QNetworkReply> t3(request("/api/sound/test", "POST", R"({"card":"PCH","dev":0})"));
        QTRY_COMPARE(sound.status().value("test").toMap().value("state").toString(), QStringLiteral("failed"));
        QCOMPARE(sound.status().value("test").toMap().value("error").toString(), QStringLiteral("no sound card there"));
        QCOMPARE(tones, (QStringList{"alsa/plughw:CARD=PCH,DEV=7", "alsa/default", "alsa/plughw:CARD=PCH,DEV=0"}));
        QScopedPointer<QNetworkReply> t4(request("/api/sound/test", "POST", R"({"card":"PCH","dev":9})"));
        QCOMPARE(code(t4.data()), 400);

        // The helper plays along: it answers whatever request appears.
        QFile inbox(dir.filePath("upd/inbox/request"));
        QJsonObject asked;
        QFile::Permissions askedPerms;
        bool helperOk = true;
        QString helperSays = QStringLiteral("Done");
        QTimer helper;
        helper.setInterval(20);
        connect(&helper, &QTimer::timeout, this, [&] {
            if (!inbox.exists())
                return;
            askedPerms = inbox.permissions();
            QVERIFY(inbox.open(QIODevice::ReadOnly));
            asked = QJsonDocument::fromJson(inbox.readAll()).object();
            inbox.close();
            inbox.remove();
            QFile a(dir.filePath("upd/answer.json"));
            QVERIFY(a.open(QIODevice::WriteOnly));
            a.write(QJsonDocument(QJsonObject{{"id", asked.value("id")}, {"ok", helperOk}, {"message", helperSays}}).toJson());
        });
        helper.start();

        // Use HDMI 1: the helper is asked, reely restarts; an [audio] device in reely.conf goes.
        QSettings().setValue("audio/device", "alsa/plughw:CARD=PCH,DEV=0");
        QSignalSpy restart(&sound, &SoundCheck::restartRequested);
        QScopedPointer<QNetworkReply> use(request("/api/sound/use", "POST", R"({"card":"PCH","dev":7})"));
        QCOMPARE(code(use.data()), 200);
        QVERIFY(restart.wait(4000));
        QCOMPARE(asked.value("action").toString(), QStringLiteral("sound"));
        QCOMPARE(asked.value("card").toString(), QStringLiteral("PCH"));
        QCOMPARE(asked.value("dev").toInt(), 7);
        QCOMPARE(sound.status().value("use").toMap().value("state").toString(), QStringLiteral("done"));
        QVERIFY(!QSettings().contains("audio/device"));
        QScopedPointer<QNetworkReply> useBad(request("/api/sound/use", "POST", R"({"card":"PCH","dev":9})"));
        QCOMPARE(code(useBad.data()), 400);

        // Admin logins.
        QScopedPointer<QNetworkReply> list(request("/api/admin"));
        o = json(list.data());
        QCOMPARE(o.value("logins").toArray(), QJsonArray{"pat"});
        QVERIFY(o.value("ssh").toBool());
        QVERIFY(o.value("canAdd").toBool());
        QScopedPointer<QNetworkReply> anon(request("/api/admin", "POST", R"({"name":"sam","password":"secret12"})", false));
        QCOMPARE(code(anon.data()), 401);
        for (const char *bad : {R"({"name":"Sam!","password":"secret12"})", R"({"name":"sam"})",
                                R"({"name":"sam","password":"abc"})"}) {
            QScopedPointer<QNetworkReply> r(request("/api/admin", "POST", bad));
            QCOMPARE(code(r.data()), 400);
        }
        // A remembered phone gives the page's password too.
        QScopedPointer<QNetworkReply> pair(request("/api/remote/pair", "POST", R"({"name":"a phone"})"));
        const QByteArray phone = "Bearer " + json(pair.data()).value("token").toString().toUtf8();
        asked = {};
        QCOMPARE(statusOf("/api/admin", phone, "POST", R"({"name":"sam","password":"secret12"})"), 403);
        QCOMPARE(statusOf("/api/admin", phone, "POST", R"({"name":"sam","password":"secret12","webPassword":"wrong"})"), 403);
        QVERIFY(asked.isEmpty());
        const QString pass = QString::fromUtf8(QByteArray::fromBase64(m_auth.mid(6))).section(QLatin1Char(':'), 1);
        QCOMPARE(statusOf("/api/admin", phone, "POST",
                          QStringLiteral(R"({"name":"sam","password":"secret12","webPassword":"%1"})").arg(pass).toUtf8()), 200);
        QCOMPARE(asked.value("name").toString(), QStringLiteral("sam"));
        QVERIFY(!asked.contains("webPassword"));
        QCOMPARE(statusOf("/api/remote/pair", phone, "DELETE"), 200);      // gone again, for the other tests
        asked = {};
        QScopedPointer<QNetworkReply> add(request("/api/admin", "POST", R"({"name":"sam","password":"secret12","key":" "})"));
        QCOMPARE(code(add.data()), 200);
        QCOMPARE(json(add.data()).value("message").toString(), QStringLiteral("Done"));
        QCOMPARE(asked.value("action").toString(), QStringLiteral("admin"));
        QCOMPARE(asked.value("name").toString(), QStringLiteral("sam"));
        QCOMPARE(asked.value("password").toString(), QStringLiteral("secret12"));
        QCOMPARE(askedPerms & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
        helperOk = false;
        helperSays = QStringLiteral("That name belongs to the system.");
        QScopedPointer<QNetworkReply> refused(request("/api/admin", "POST", R"({"name":"svc","password":"secret12"})"));
        QCOMPARE(code(refused.data()), 400);
        QCOMPARE(json(refused.data()).value("error").toString(), helperSays);

        WebServer::setSound(nullptr);
        for (const char *v : {"REEL_ASOUND", "REEL_ASOUND_CONF", "REEL_UPDATE_DIR", "REEL_PASSWD", "REEL_SSHD"})
            qunsetenv(v);
    }

    // Standby: tried first, then offered; the helper is played by the test.
    void standby()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir dir;
        QDir().mkpath(dir.filePath("upd/inbox"));
        QDir().mkpath(dir.filePath("sys/power"));
        qputenv("REEL_UPDATE_DIR", dir.filePath("upd").toUtf8());
        qputenv("REEL_SYS", dir.filePath("sys").toUtf8());
        QSettings().remove("standby");
        Updater up;
        Power power;
        QJsonObject asked, reply{{"ok", true}, {"slept", 20.4}, {"by", "clock"}};
        bool trying = false;
        QTimer helper;
        connect(&helper, &QTimer::timeout, this, [&] {
            QFile r(dir.filePath("upd/inbox/request"));
            if (!r.open(QIODevice::ReadOnly))
                return;
            asked = QJsonDocument::fromJson(r.readAll()).object();
            r.remove();
            trying = QSettings().contains("standby/trying");
            QJsonObject a = reply;
            a.insert("id", asked.value("id"));
            QFile f(dir.filePath("upd/answer.json"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QJsonDocument(a).toJson());
        });
        helper.start(20);
        {
            Standby s;
            s.setDelay(10);
            s.setUpdater(&up);
            QVERIFY(!s.possible());                       // the kernel knows no standby here
            QVERIFY(!s.tryIt());
            QFile state(dir.filePath("sys/power/state"));
            QVERIFY(state.open(QIODevice::WriteOnly));
            state.write("freeze mem disk\n");
            state.close();
            QVERIFY(s.possible());
            QScopedPointer<QNetworkReply> early(request("/api/power/standby", "POST"));
            QCOMPARE(code(early.data()), 409);            // not tried yet
            QScopedPointer<QNetworkReply> earlyMode(request("/api/power/mode", "POST", R"({"standby":true})"));
            QCOMPARE(code(earlyMode.data()), 400);

            QSignalSpy going(&s, &Standby::aboutToSleep), back(&s, &Standby::woke), failed(&s, &Standby::failed);
            QVERIFY(s.tryIt());
            QVERIFY(!s.sleep());                          // already on its way
            QVERIFY(s.asleep());
            QTRY_COMPARE(back.count(), 1);
            QCOMPARE(going.count(), 1);
            QCOMPARE(asked.value("action").toString(), QStringLiteral("sleep"));
            QCOMPARE(asked.value("wake").toInt(), 20);
            QVERIFY(trying && !QSettings().contains("standby/trying"));
            QCOMPARE(back.at(0), (QVariantList{"try", 20, "clock"}));
            QVERIFY(!s.works() && !s.asleep());
            s.setWorks(true);
            reply.insert("by", "usb");
            QVERIFY(s.tryButton());
            QTRY_COMPARE(back.count(), 2);
            QCOMPARE(asked.value("wake").toInt(), 60);
            QCOMPARE(s.wakers(), QStringList{"usb"});

            QScopedPointer<QNetworkReply> mode(request("/api/power/mode", "POST", R"({"standby":true})"));
            QCOMPARE(json(mode.data()).value("standby").toObject(), (QJsonObject{{"possible", true}, {"works", true}, {"on", true}}));
            QScopedPointer<QNetworkReply> now(request("/api/power/standby", "POST"));
            QCOMPARE(code(now.data()), 200);
            QTRY_COMPARE(back.count(), 3);
            QCOMPARE(asked.value("wake").toInt(-1), 0);
            QVERIFY(!trying);
            reply = {{"ok", false}, {"message", "The box didn't go to sleep."}};
            QVERIFY(s.sleep());
            QTRY_COMPARE(failed.count(), 1);
            QVERIFY(!s.asleep());
        }
        {
            Standby again;                                // kept over a restart
            again.setUpdater(&up);
            QVERIFY(again.works() && again.on() && !again.lost());
        }
        QSettings().setValue("standby/trying", true);     // switched off by hand, halfway
        {
            Standby lost;
            QVERIFY(lost.lost() && !lost.works() && !lost.on());
            Standby next;
            QVERIFY(!next.lost());                        // said once
        }
        QSettings().remove("standby");
        qunsetenv("REEL_SYS");
        qunsetenv("REEL_UPDATE_DIR");
    }

    void updatesFromThePhone()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir dir;
        {
            qputenv("REEL_UPDATE_DIR", dir.filePath("none").toUtf8());
            Updater off;
            QScopedPointer<QNetworkReply> st(request("/api/update"));
            QCOMPARE(code(st.data()), 200);
            QVERIFY(!json(st.data()).value("supported").toBool());
            QScopedPointer<QNetworkReply> go(request("/api/update/install", "POST"));
            QCOMPARE(code(go.data()), 404);
        }
        qputenv("REEL_UPDATE_DIR", dir.path().toUtf8());
        QDir().mkpath(dir.filePath("inbox"));
        QFile status(dir.filePath("status.json"));
        auto answer = [&](const QJsonObject &o) {
            QVERIFY(status.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QJsonObject full = o;
            full.insert("updated", QDateTime::currentSecsSinceEpoch());
            status.write(QJsonDocument(full).toJson());
            status.close();
        };
        // What the daily check found.
        answer({{"id", "daily"}, {"action", "check"}, {"state", "done"}, {"step", "checked"}, {"current", "0.18.0"},
                {"available", "0.19.0"}, {"notes", "reely 0.19.0\nUpdates from the TV."}, {"others", 3},
                {"packages", QJsonArray{"libc6", "openssl", "tzdata"}}, {"reboot", false}, {"checked", 1700000000}});
        Updater up;
        QVERIFY(up.supported());
        QVERIFY(up.any());
        {
            QScopedPointer<QNetworkReply> anon(request("/api/update", "GET", {}, false));
            QCOMPARE(code(anon.data()), 401);
            QScopedPointer<QNetworkReply> anonGo(request("/api/update/install", "POST", {}, false));
            QCOMPARE(code(anonGo.data()), 401);
            QVERIFY(!QFile::exists(dir.filePath("inbox/request")));
        }
        QScopedPointer<QNetworkReply> st(request("/api/update"));
        QJsonObject o = json(st.data());
        QVERIFY(o.value("supported").toBool());
        QCOMPARE(o.value("current").toString(), QStringLiteral("0.18.0"));
        QCOMPARE(o.value("available").toString(), QStringLiteral("0.19.0"));
        QCOMPARE(o.value("others").toInt(), 3);
        QVERIFY(o.value("any").toBool());
        QCOMPARE(o.value("state").toString(), QString());
        QScopedPointer<QNetworkReply> unknown(request("/api/update/everything", "POST"));
        QCOMPARE(code(unknown.data()), 404);

        // Install: a request in the inbox, then busy until the updater answers.
        QScopedPointer<QNetworkReply> go(request("/api/update/install", "POST"));
        QCOMPARE(code(go.data()), 200);
        QFile req(dir.filePath("inbox/request"));
        QVERIFY(req.open(QIODevice::ReadOnly));
        const QJsonObject asked = QJsonDocument::fromJson(req.readAll()).object();
        req.close();
        QCOMPARE(asked.value("action").toString(), QStringLiteral("install"));
        QCOMPARE(up.state(), QStringLiteral("working"));
        QScopedPointer<QNetworkReply> twice(request("/api/update/check", "POST"));
        QCOMPARE(code(twice.data()), 409);
        QFile::remove(dir.filePath("inbox/request"));
        answer({{"id", asked.value("id")}, {"action", "install"}, {"state", "working"}, {"step", "installing"},
                {"percent", 55}, {"current", "0.18.0"}, {"available", "0.19.0"}, {"others", 3}});
        QTRY_COMPARE_WITH_TIMEOUT(up.percent(), 55, 3000);
        QScopedPointer<QNetworkReply> during(request("/api/update"));
        o = json(during.data());
        QCOMPARE(o.value("state").toString(), QStringLiteral("working"));
        QCOMPARE(o.value("step").toString(), QStringLiteral("installing"));
        QScopedPointer<QNetworkReply> busy(request("/api/update/install", "POST"));
        QCOMPARE(code(busy.data()), 409);
        // No shutting down while updates install.
        QScopedPointer<QNetworkReply> offNow(request("/api/power/shutdown", "POST"));
        QCOMPARE(code(offNow.data()), 409);
        answer({{"id", asked.value("id")}, {"action", "install"}, {"state", "done"}, {"step", "installed"},
                {"percent", 100}, {"current", "0.19.0"}, {"available", ""}, {"others", 0}, {"reboot", true},
                {"installedAt", QDateTime::currentSecsSinceEpoch()}});
        QTRY_COMPARE_WITH_TIMEOUT(up.state(), QStringLiteral("done"), 3000);
        QVERIFY(!up.any());
        QVERIFY(up.reboot());
        // Once the box runs the new kernel, or has started again since (a
        // note from before "bootInto"), no restart is asked for any more.
        const auto installed = [&](const QJsonObject &more) {
            QJsonObject o{{"id", asked.value("id")}, {"action", "install"}, {"state", "done"}, {"step", "installed"},
                          {"percent", 100}, {"current", "0.19.0"}, {"available", ""}, {"others", 0}, {"reboot", true}};
            for (auto it = more.begin(); it != more.end(); ++it)
                o.insert(it.key(), it.value());
            answer(o);
        };
        installed({{"bootInto", QSysInfo::kernelVersion()}, {"installedAt", QDateTime::currentSecsSinceEpoch()}});
        QVERIFY(!Updater().reboot());                             // a fresh one reads the file at once
        installed({{"bootInto", "1.2.3-another"}, {"installedAt", QDateTime::currentSecsSinceEpoch()}});
        QVERIFY(Updater().reboot());
        installed({{"installedAt", 1000}});                       // installed long before this start
        QVERIFY(!Updater().reboot());
        installed({{"installedAt", QDateTime::currentSecsSinceEpoch() + 60}});
        QVERIFY(Updater().reboot());
        installed({{"installedAt", QDateTime::currentSecsSinceEpoch()}});
        // reely, started again by the new package, says it was updated.
        {
            Updater next;
            QCOMPARE(next.justUpdated(), QStringLiteral("0.19.0"));
        }
        WebServer::setUpdater(&up);                  // reely has one; this test had two
        QScopedPointer<QNetworkReply> restart(request("/api/update/restart", "POST"));
        QCOMPARE(code(restart.data()), 200);
        QVERIFY(req.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(req.readAll()).object().value("action").toString(), QStringLiteral("reboot"));
        req.close();

        // Shut down: said at once (the player stops), asked two seconds later.
        QVERIFY(req.open(QIODevice::ReadOnly));
        const QString restartId = QJsonDocument::fromJson(req.readAll()).object().value("id").toString();
        req.close();
        QFile::remove(dir.filePath("inbox/request"));
        answer({{"id", restartId}, {"action", "reboot"}, {"state", "done"}, {"step", "restarting"}, {"current", "0.19.0"}});
        QTRY_VERIFY_WITH_TIMEOUT(up.state() != QLatin1String("working"), 3000);
        QSignalSpy aboutToGo(&up, &Updater::aboutToShutDown);
        QScopedPointer<QNetworkReply> anonOff(request("/api/power/shutdown", "POST", {}, false));
        QCOMPARE(code(anonOff.data()), 401);
        QCOMPARE(aboutToGo.count(), 0);
        QScopedPointer<QNetworkReply> off(request("/api/power/shutdown", "POST"));
        QCOMPARE(code(off.data()), 200);
        QCOMPARE(aboutToGo.count(), 1);
        QVERIFY(!QFile::exists(dir.filePath("inbox/request")));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("inbox/request")), 4000);
        QVERIFY(req.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(req.readAll()).object().value("action").toString(), QStringLiteral("poweroff"));
        req.close();
        QScopedPointer<QNetworkReply> twiceOff(request("/api/power/shutdown", "POST"));
        QCOMPARE(code(twiceOff.data()), 409);   // once is enough

        // An updater that never picks the request up: said, not stuck.
        QFile::remove(dir.filePath("inbox/request"));
        qputenv("REEL_UPDATE_PICKUP_MS", "300");
        Updater slow;
        QVERIFY(slow.check());
        QTRY_COMPARE_WITH_TIMEOUT(slow.state(), QStringLiteral("failed"), 5000);
        QVERIFY(!QFile::exists(dir.filePath("inbox/request")));
        QVERIFY(slow.check());                       // and can be asked again
        qunsetenv("REEL_UPDATE_PICKUP_MS");
        qunsetenv("REEL_UPDATE_DIR");
    }

    // Installing from the live stick: nothing off the stick; on it, the
    // disks through the installer's inbox and status, the admin login
    // checked, installing only with "confirm": "erase" and a known disk.
    void installFromStick()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QTemporaryDir medium, dir;
        qputenv("REEL_INSTALL_PICKUP_MS", "60000");
        {
            qputenv("REEL_LIVE_MEDIUM", medium.filePath("none").toUtf8());
            Installer off;
            QScopedPointer<QNetworkReply> st(request("/api/install"));
            QVERIFY(!json(st.data()).value("live").toBool());
            QScopedPointer<QNetworkReply> go(request("/api/install/disks", "POST"));
            QCOMPARE(code(go.data()), 404);
        }
        qputenv("REEL_LIVE_MEDIUM", medium.path().toUtf8());
        qputenv("REEL_INSTALL_DIR", dir.path().toUtf8());
        QDir().mkpath(dir.filePath("inbox"));
        Installer live;
        QVERIFY(live.live());
        QVERIFY(live.webPassword().size() > 0);
        {
            QScopedPointer<QNetworkReply> anon(request("/api/install/disks", "POST", {}, false));
            QCOMPARE(code(anon.data()), 401);
        }
        QScopedPointer<QNetworkReply> ask(request("/api/install/disks", "POST"));
        QCOMPARE(code(ask.data()), 200);
        QFile req(dir.filePath("inbox/request"));
        QVERIFY(req.open(QIODevice::ReadOnly));
        const QJsonObject asked = QJsonDocument::fromJson(req.readAll()).object();
        req.close();
        QCOMPARE(asked.value("action").toString(), QStringLiteral("disks"));
        QVERIFY(live.disksLoading());
        // The installer answers.
        QFile::remove(dir.filePath("inbox/request"));
        QFile status(dir.filePath("status.json"));
        QVERIFY(status.open(QIODevice::WriteOnly));
        status.write(QJsonDocument(QJsonObject{
            {"id", asked.value("id")}, {"action", "disks"}, {"state", "done"}, {"step", "disks"}, {"percent", 100},
            {"updated", QDateTime::currentSecsSinceEpoch()},
            {"disks", QJsonArray{QJsonObject{{"path", "/dev/nvme0n1"}, {"name", "nvme0n1"}, {"size", 256060514304.0},
                                             {"sizeText", "256 GB"}, {"kind", "NVMe SSD"}, {"model", "Fast SSD"},
                                             {"contents", "Windows"}}}}}).toJson());
        status.close();
        QTRY_VERIFY_WITH_TIMEOUT(!live.disksLoading(), 3000);
        QScopedPointer<QNetworkReply> st(request("/api/install"));
        const QJsonObject o = json(st.data());
        QVERIFY(o.value("live").toBool());
        QCOMPARE(o.value("disks").toArray().first().toObject().value("kind").toString(), QStringLiteral("NVMe SSD"));

        // The admin login: checked like the installer checks it.
        for (const QByteArray &bad : {QByteArray(R"({"name":"root","password":"secret1"})"),
                                      QByteArray(R"({"name":"Bad Name","password":"secret1"})"),
                                      QByteArray(R"({"name":"sam"})"),
                                      QByteArray(R"({"name":"sam","password":"123"})"),
                                      QByteArray(R"({"name":"sam","key":"not a key"})")}) {
            QScopedPointer<QNetworkReply> r(request("/api/install/admin", "POST", bad));
            QCOMPARE(code(r.data()), 400);
        }
        QScopedPointer<QNetworkReply> admin(request("/api/install/admin", "POST",
            R"({"name":"sam","password":"secret1","key":"ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl me@laptop"})"));
        QCOMPARE(code(admin.data()), 200);
        QCOMPARE(live.adminName(), QStringLiteral("sam"));
        QVERIFY(live.adminHasKey());
        // From the TV: same checks; the phone's SSH key stays, and an empty
        // password for the same name keeps the one set before.
        QVERIFY(!live.setAdminLogin(QStringLiteral("root"), QStringLiteral("secret1")).isEmpty());
        QVERIFY(!live.setAdminLogin(QStringLiteral("sam"), QStringLiteral("123")).isEmpty());
        QCOMPARE(live.adminName(), QStringLiteral("sam"));
        QCOMPARE(live.setAdminLogin(QStringLiteral("sam"), QString()), QString());
        QVERIFY(live.adminHasKey());

        // Installing: only confirmed, only a listed disk.
        QScopedPointer<QNetworkReply> unconfirmed(request("/api/install/start", "POST", R"({"disk":"/dev/nvme0n1"})"));
        QCOMPARE(code(unconfirmed.data()), 400);
        QScopedPointer<QNetworkReply> other(request("/api/install/start", "POST", R"({"disk":"/dev/sda","confirm":"erase"})"));
        QCOMPARE(code(other.data()), 400);
        QVERIFY(!QFile::exists(dir.filePath("inbox/request")));
        QScopedPointer<QNetworkReply> go(request("/api/install/start", "POST", R"({"disk":"/dev/nvme0n1","confirm":"erase"})"));
        QCOMPARE(code(go.data()), 200);
        QVERIFY(req.open(QIODevice::ReadOnly));
        const QJsonObject install = QJsonDocument::fromJson(req.readAll()).object();
        req.close();
        QCOMPARE(install.value("action").toString(), QStringLiteral("install"));
        QCOMPARE(install.value("disk").toString(), QStringLiteral("/dev/nvme0n1"));
        QCOMPARE(install.value("admin").toObject().value("name").toString(), QStringLiteral("sam"));
        QCOMPARE(install.value("admin").toObject().value("password").toString(), QStringLiteral("secret1"));
        QCOMPARE(live.state(), QStringLiteral("working"));
        QScopedPointer<QNetworkReply> twice(request("/api/install/start", "POST", R"({"disk":"/dev/nvme0n1","confirm":"erase"})"));
        QCOMPARE(code(twice.data()), 409);
        // Progress, then done.
        QFile::remove(dir.filePath("inbox/request"));
        auto answer = [&](const char *state, const char *step, int percent) {
            QVERIFY(status.open(QIODevice::WriteOnly | QIODevice::Truncate));
            status.write(QJsonDocument(QJsonObject{{"id", install.value("id")}, {"action", "install"}, {"state", state},
                                                   {"step", step}, {"percent", percent},
                                                   {"updated", QDateTime::currentSecsSinceEpoch()}}).toJson());
            status.close();
        };
        answer("working", "copying", 40);
        QTRY_COMPARE_WITH_TIMEOUT(live.percent(), 40, 3000);
        QCOMPARE(live.step(), QStringLiteral("copying"));
        answer("done", "installed", 100);
        QTRY_COMPARE_WITH_TIMEOUT(live.state(), QStringLiteral("done"), 3000);
        QScopedPointer<QNetworkReply> restart(request("/api/install/restart", "POST"));
        QCOMPARE(code(restart.data()), 200);
        QVERIFY(req.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(req.readAll()).object().value("action").toString(), QStringLiteral("reboot"));
        req.close();
        qunsetenv("REEL_LIVE_MEDIUM");
        qunsetenv("REEL_INSTALL_DIR");
        qunsetenv("REEL_INSTALL_PICKUP_MS");
    }

    // Phones as game controllers, end to end: the real gamepad helper (its
    // uinput side logged), a stand-in RetroArch that logs the commands on
    // its stdin, one real controller plugged in, and a phone on the WebSocket.
    void phonePlaysAlong()
    {
        QTemporaryDir t;
        QDir().mkpath(t.filePath("games/snes"));
        QFile rom(t.filePath("games/snes/Puzzle Quest.sfc"));
        QVERIFY(rom.open(QIODevice::WriteOnly));
        rom.write("x");
        rom.close();
        QDir().mkpath(t.filePath("cores"));
        QFile core(t.filePath("cores/snes9x_libretro.so"));
        QVERIFY(core.open(QIODevice::WriteOnly));
        core.close();
        // RetroArch: logs what it's told; answers GET_STATUS; QUIT ends it.
        const QString ra = t.filePath("retroarch");
        QFile script(ra);
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write(QStringLiteral("#!/bin/sh\npaused=PLAYING\nwhile read -r line; do echo \"$line\" >> '%1'\n"
                                    "case \"$line\" in GET_STATUS) echo \"GET_STATUS $paused snes,x,crc32=0\" ;;\n"
                                    "PAUSE_TOGGLE) [ $paused = PLAYING ] && paused=PAUSED || paused=PLAYING ;;\n"
                                    "QUIT) exit 0 ;; esac; done\n").arg(t.filePath("ra.log")).toUtf8());
        script.close();
        script.setPermissions(script.permissions() | QFileDevice::ExeOwner);
        // One controller plugged in: the phone is player 2.
        QFile devices(t.filePath("devices"));
        QVERIFY(devices.open(QIODevice::WriteOnly));
        devices.write("I: Bus=0003\nN: Name=\"8BitDo Pro 2\"\nH: Handlers=event5 js0\n\n"
                      "I: Bus=0011\nN: Name=\"AT Translated Set 2 keyboard\"\nH: Handlers=sysrq kbd event0\n\n");
        devices.close();
        qputenv("REEL_GAMES_DIR", t.filePath("games").toUtf8());
        qputenv("REEL_LIBRETRO_DIR", t.filePath("cores").toUtf8());
        qputenv("REEL_RETROARCH", ra.toUtf8());
        qputenv("REEL_INPUT_DEVICES", t.filePath("devices").toUtf8());
        qputenv("REEL_GAMEPAD_SOCKET", t.filePath("pad.sock").toUtf8());

        QProcess helper;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("REEL_GAMEPAD_LISTEN", t.filePath("pad.sock"));
        env.insert("REEL_GAMEPAD_FAKE", t.filePath("uinput.log"));
        helper.setProcessEnvironment(env);
        helper.start("python3", {"-I", QStringLiteral(REEL_SOURCE_DIR "/deploy/reely-gamepad-helper")});
        QTRY_VERIFY(QFile::exists(t.filePath("pad.sock")));

        GameLibrary games;
        auto readLog = [&t](const char *name) {
            QFile f(t.filePath(QString::fromLatin1(name)));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QUrl wsUrl(QStringLiteral("ws://127.0.0.1:%1/api/pad?auth=%2")
                             .arg(m_server->port()).arg(QString::fromLatin1(QUrl::toPercentEncoding(m_auth))));

        // Not signed in: no connection.
        {
            QWebSocket anon;
            QSignalSpy err(&anon, &QWebSocket::errorOccurred);
            anon.open(QUrl(QStringLiteral("ws://127.0.0.1:%1/api/pad").arg(m_server->port())));
            QVERIFY(err.wait(3000));
        }

        QWebSocket ws;
        QStringList got;
        connect(&ws, &QWebSocket::textMessageReceived, this, [&got](const QString &m) { got << m; });
        QSignalSpy connected(&ws, &QWebSocket::connected);
        ws.open(wsUrl);
        QVERIFY(connected.wait(3000));
        auto last = [&got] { return got.isEmpty() ? QJsonObject() : QJsonDocument::fromJson(got.last().toUtf8()).object(); };

        // No game yet.
        ws.sendTextMessage(R"({"t":"join","name":"iPhone"})");
        QTRY_COMPARE(last().value("t").toString(), QStringLiteral("error"));

        games.play("snes", "Puzzle Quest.sfc");
        QVERIFY(games.running());
        ws.sendTextMessage(R"({"t":"join","name":"iPhone <script>"})");
        QTRY_COMPARE(last().value("t").toString(), QStringLiteral("joined"));
        QCOMPARE(last().value("player").toInt(), 2);
        QCOMPARE(last().value("title").toString(), QStringLiteral("Puzzle Quest"));
        QCOMPARE(last().value("buttons").toArray().size(), 6);   // SNES: A B X Y L R
        const QString key = last().value("key").toString();
        QTRY_VERIFY(readLog("ra.log").contains("SHOW_MSG Player 2 joined · iPhone script"));

        // The remote's state shows the game and both players.
        {
            QScopedPointer<QNetworkReply> st(request("/api/remote/state"));
            const QJsonObject game = QJsonDocument::fromJson(st->readAll()).object().value("game").toObject();
            QCOMPARE(game.value("system").toString(), QStringLiteral("snes"));
            QCOMPARE(game.value("players").toArray().size(), 2);
        }

        // Buttons: up + A down, then up.
        ws.sendTextMessage(R"({"t":"s","m":17})");
        QTRY_VERIFY(readLog("uinput.log").contains("0x220=1 0x131=1"));
        ws.sendTextMessage(R"({"t":"s","m":0})");
        QTRY_VERIFY(readLog("uinput.log").contains("0x220=0 0x131=0"));

        // Menu pauses for everyone, once; resume goes on.
        ws.sendTextMessage(R"({"t":"menu"})");
        QTRY_COMPARE(last().value("paused").toBool(), true);
        QCOMPARE(readLog("ra.log").count("PAUSE_TOGGLE"), 1);
        ws.sendTextMessage(R"({"t":"menu"})");      // paused already: no second toggle
        QTest::qWait(700);
        QCOMPARE(readLog("ra.log").count("PAUSE_TOGGLE"), 1);
        ws.sendTextMessage(R"({"t":"resume"})");
        QTRY_COMPARE(last().value("paused").toBool(), false);
        ws.sendTextMessage(R"({"t":"save"})");
        QTRY_VERIFY(readLog("ra.log").contains("SAVE_STATE"));

        // The phone drops (screen locked) and comes back: same pad, same player.
        ws.sendTextMessage(R"({"t":"s","m":32})");     // B held when it went
        QTRY_VERIFY(readLog("uinput.log").contains("0x130=1"));
        ws.close();
        QTRY_VERIFY(readLog("uinput.log").contains("0x130=0"));   // let go
        QWebSocket again;
        QStringList got2;
        connect(&again, &QWebSocket::textMessageReceived, this, [&got2](const QString &m) { got2 << m; });
        QSignalSpy connected2(&again, &QWebSocket::connected);
        again.open(wsUrl);
        QVERIFY(connected2.wait(3000));
        again.sendTextMessage(QStringLiteral(R"({"t":"join","name":"iPhone","key":"%1"})").arg(key));
        QTRY_VERIFY(!got2.isEmpty());
        const QJsonObject back = QJsonDocument::fromJson(got2.last().toUtf8()).object();
        QCOMPARE(back.value("t").toString(), QStringLiteral("joined"));
        QCOMPARE(back.value("player").toInt(), 2);
        QCOMPARE(readLog("uinput.log").count("create"), 1);     // no second pad

        // Exit ends the game for everyone: the pad goes, the phone hears so.
        again.sendTextMessage(R"({"t":"exit"})");
        QTRY_VERIFY(!games.running());
        QTRY_VERIFY(got2.last().contains("ended"));
        QTRY_VERIFY(readLog("uinput.log").contains("destroy"));

        helper.kill();
        helper.waitForFinished();
        for (const char *v : {"REEL_GAMES_DIR", "REEL_LIBRETRO_DIR", "REEL_RETROARCH", "REEL_INPUT_DEVICES", "REEL_GAMEPAD_SOCKET"})
            qunsetenv(v);
    }

    void searchFromThePhone()
    {
        FakeJellyfin jf;
        FakeJellyfin *fake = &jf;
        WebServer::setJellyfin(&jf);
        {
            QScopedPointer<QNetworkReply> st(request("/api/remote/state"));
            QVERIFY(QJsonDocument::fromJson(st->readAll()).object().value("search").isNull());
        }
        fake->searchActive = true;
        fake->searchText = "arr";
        {
            QScopedPointer<QNetworkReply> st(request("/api/remote/state"));
            const QJsonObject search = QJsonDocument::fromJson(st->readAll()).object().value("search").toObject();
            QCOMPARE(search.value("text").toString(), QStringLiteral("arr"));
            QCOMPARE(search.value("results").toArray().at(0).toObject().value("title").toString(), QStringLiteral("Arrival"));
        }
        fake->searchActive = false;
        QScopedPointer<QNetworkReply> bad(request("/api/remote/open", "POST", R"({"id":"../x"})"));
        QCOMPARE(bad->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        QScopedPointer<QNetworkReply> anon(request("/api/remote/open", "POST", R"({"id":"abc123"})", false));
        QCOMPARE(anon->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
        QScopedPointer<QNetworkReply> ok(request("/api/remote/open", "POST", R"({"id":"abc123"})"));
        QCOMPARE(ok->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QVERIFY(fake->calls.contains("open abc123"));
        WebServer::setJellyfin(nullptr);
    }

    void statusWorks()
    {
        QScopedPointer<QNetworkReply> r(request("/api/status"));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        QVERIFY(o.value("listening").toBool());
        QCOMPARE(o.value("port").toInt(), int(m_server->port()));
    }

    void restartEndpointAnswers()
    {
        QSignalSpy restart(m_server, &WebServer::restartRequested);
        QScopedPointer<QNetworkReply> r(request("/api/actions/restart", "POST"));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QVERIFY(QJsonDocument::fromJson(r->readAll()).object().value("restarting").toBool());
        // Asked for after the answer went out, not before.
        QCOMPARE(restart.count(), 0);
        QVERIFY(restart.wait(3000));
    }

    void indexPageIsServed()
    {
        QScopedPointer<QNetworkReply> r(request("/", "GET", {}, false));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QByteArray body = r->readAll();
        QVERIFY2(body.contains("<title>reely</title>"),
                 qPrintable(QStringLiteral("unexpected body: %1")
                                .arg(QString::fromUtf8(body.left(200)))));
    }

    // ------------------------------------------------------------ the phone remote

    QByteArray pair()
    {
        QScopedPointer<QNetworkReply> r(request("/api/remote/pair", "POST", R"({"name":"Test phone <x>"})"));
        if (r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            return {};
        return QJsonDocument::fromJson(r->readAll()).object().value("token").toString().toLatin1();
    }

    int statusOf(const QString &path, const QByteArray &auth, const QByteArray &method = "GET",
                 const QByteArray &body = {})
    {
        const QByteArray saved = m_auth;
        m_auth = auth;
        QScopedPointer<QNetworkReply> r(request(path, method, body));
        m_auth = saved;
        return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    }

    void remoteRequiresAuth()
    {
        QScopedPointer<QNetworkReply> r(request("/api/remote/state", "GET", {}, false));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
        QCOMPARE(statusOf("/api/remote/state", "Bearer 0123456789abcdef0123456789abcdef0123"), 401);
        QCOMPARE(statusOf("/api/remote/key", "Bearer nonsense", "POST", R"({"key":"up"})"), 401);
    }

    void phoneTokenIsRememberedAndForgotten()
    {
        const QByteArray token = pair();
        QVERIFY(token.size() >= 40);
        const QByteArray bearer = "Bearer " + token;
        QCOMPARE(statusOf("/api/remote/state", bearer), 200);
        QCOMPARE(statusOf("/api/config", bearer), 200);   // the settings drawer too

        // Only a hash is kept, and the name can't break reely.conf.
        QSettings s;
        s.beginGroup("phones");
        const QStringList hashes = s.childGroups();
        QCOMPARE(hashes.size(), 1);
        QVERIFY(!hashes.first().contains(QString::fromLatin1(token)));
        QCOMPARE(s.value(hashes.first() + "/name").toString(), QStringLiteral("Test phone x"));
        s.endGroup();

        // Still valid after a restart of reely.
        delete m_server;
        m_server = new WebServer(this);
        QCOMPARE(statusOf("/api/remote/state", bearer), 200);

        // A token can't make more tokens; only the password can.
        QCOMPARE(statusOf("/api/remote/pair", bearer, "POST", "{}"), 401);

        QCOMPARE(statusOf("/api/remote/pair", bearer, "DELETE"), 200);
        QCOMPARE(statusOf("/api/remote/state", bearer), 401);
        QVERIFY(!QSettings().childGroups().contains("phones"));
    }

    void newPasswordForgetsPhones()
    {
        QVERIFY(!pair().isEmpty());
        QVERIFY(QSettings().childGroups().contains("phones"));
        QScopedPointer<QNetworkReply> r(request("/api/config", "PUT", R"({"web":{"password":"another-one"}})"));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QVERIFY(!QSettings().childGroups().contains("phones"));
        QSettings().remove("web/password");
    }

    void volumeAndMute()
    {
        auto post = [this](const QByteArray &body) {
            QScopedPointer<QNetworkReply> r(request("/api/remote/volume", "POST", body));
            const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
            o.insert("_status", code);
            return o;
        };
        QJsonObject o = post(R"({"volume": 40})");
        QCOMPARE(o.value("_status").toInt(), 200);
        QCOMPARE(o.value("volume").toInt(), 40);
        QVERIFY(!o.value("muted").toBool());
        QVERIFY(o.value("playing").isNull());

        o = post(R"({"muted": true})");
        QVERIFY(o.value("muted").toBool());
        QCOMPARE(AudioLevel::instance()->volume(), 40);

        // Turning it up again unmutes, like a TV; out of range is clamped.
        o = post(R"({"delta": 500})");
        QCOMPARE(o.value("volume").toInt(), 100);
        QVERIFY(!o.value("muted").toBool());
        o = post(R"({"volume": -3})");
        QCOMPARE(o.value("volume").toInt(), 0);

        QCOMPARE(QSettings().value("state/volume").toInt(), 0);   // kept for the next start
        QCOMPARE(post(R"({"loud": 1})").value("_status").toInt(), 400);
        QCOMPARE(post("not json").value("_status").toInt(), 400);
    }

    // The TV's tiles on the phone.
    void apps()
    {
        struct Guard { ~Guard() { WebServer::setShelf(nullptr); } } guard;
        QCOMPARE(statusOf("/api/remote/apps", m_auth, "POST", R"({"key":"music"})"), 404);
        ShelfStandIn shelf;
        shelf.apps = {QVariantMap{{"key", "music"}, {"name", "Music"}, {"sub", ""}, {"enabled", true}},
                      QVariantMap{{"key", "games"}, {"name", "Games"}, {"sub", "RetroArch not installed"}, {"enabled", false}}};
        WebServer::setShelf(&shelf);
        QScopedPointer<QNetworkReply> anon(request("/api/remote/apps", "GET", {}, false));
        QCOMPARE(anon->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 401);
        QScopedPointer<QNetworkReply> list(request("/api/remote/apps"));
        const QJsonArray apps = QJsonDocument::fromJson(list->readAll()).object().value("apps").toArray();
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps.first().toObject().value("name").toString(), QStringLiteral("Music"));
        QCOMPARE(statusOf("/api/remote/apps", m_auth, "POST", R"({"key":"music"})"), 200);
        QCOMPARE(statusOf("/api/remote/apps", m_auth, "POST", R"({"key":"games"})"), 409);
        QCOMPARE(statusOf("/api/remote/apps", m_auth, "POST", R"({"key":"../x"})"), 404);
        QCOMPARE(shelf.opened, QStringList{"music"});
        QCOMPARE(statusOf("/api/remote/app-icon/nothere", m_auth), 404);

        // The Apps manager: on or off the home screen, and the order.
        shelf.all = {QVariantMap{{"key", "music"}, {"name", "Music"}, {"about", "Albums"}, {"on", true}},
                     QVariantMap{{"key", "weather"}, {"name", "Weather"}, {"about", "Now"}, {"on", false}}};
        QScopedPointer<QNetworkReply> all(request("/api/apps"));
        QCOMPARE(QJsonDocument::fromJson(all->readAll()).object().value("apps").toArray().size(), 2);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"key":"weather","on":true})"), 200);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"key":"nope","on":true})"), 404);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"key":"weather"})"), 400);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"order":["weather","music"]})"), 200);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"key":"weather","erase":true})"), 200);
        QCOMPARE(statusOf("/api/apps", m_auth, "POST", R"({"key":"music","erase":true})"), 404);
        QCOMPARE(statusOf("/api/apps", "Basic bm9wZTpub3Bl", "POST", R"({"key":"weather","erase":true})"), 401);
        QCOMPARE(shelf.done, (QStringList{"weather+", "nope+", "weather,music", "weather!", "music!"}));
    }

    // Music on the TV: the phone sees songs, skips them, and types in its search.
    void music()
    {
        MusicStandIn player;
        NowPlaying::player() = &player;
        WebServer::setMusic(&player);
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        QScopedPointer<QNetworkReply> state(request("/api/remote/state"));
        QJsonObject o = json(state.data());
        QVERIFY(o.value("playing").toObject().value("music").toBool());
        QVERIFY(o.value("search").isNull());
        for (const char *action : {"next", "previous", "stop"})
            QCOMPARE(statusOf("/api/remote/player", m_auth, "POST", QByteArray(R"({"action":")") + action + "\"}"), 200);
        QCOMPARE(player.done, (QStringList{"next", "previous", "stop"}));
        player.setProperty("searchActive", true);
        player.setProperty("searchText", "vale");
        QScopedPointer<QNetworkReply> typing(request("/api/remote/state"));
        QCOMPARE(json(typing.data()).value("search").toObject().value("text").toString(), QStringLiteral("vale"));
        // The weather's search for a place, the same way.
        WebServer::setWeather(&player);
        WebServer::setMusic(nullptr);
        QScopedPointer<QNetworkReply> place(request("/api/remote/state"));
        QVERIFY(json(place.data()).value("search").isObject());
        WebServer::setWeather(nullptr);
        NowPlaying::player() = nullptr;
    }

    // The phone's microphone: signed in only, and from the button to the answer.
    void voice()
    {
        auto code = [](QNetworkReply *r) { return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); };
        auto json = [](QNetworkReply *r) { return QJsonDocument::fromJson(r->readAll()).object(); };
        for (const char *path : {"/api/voice/start", "/api/voice/sound", "/api/voice/stop", "/api/voice/switch"}) {
            QScopedPointer<QNetworkReply> anon(request(path, "POST", "{}", false));
            QCOMPARE(code(anon.data()), 401);
        }
        QScopedPointer<QNetworkReply> none(request("/api/voice"));
        QCOMPARE(code(none.data()), 503);
        QTemporaryDir dir;
        const QByteArray before = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", dir.path().toUtf8());
        qputenv("REEL_VOICE_HELPER", REEL_TEST_DIR "/fake_voice.py");
        {
            Voice v;
            QScopedPointer<QNetworkReply> off(request("/api/voice/start", "POST", R"({"rate":16000})"));
            QCOMPARE(code(off.data()), 409);
            QScopedPointer<QNetworkReply> on(request("/api/voice/switch", "POST", R"({"on":true})"));
            QCOMPARE(json(on.data()).value("state").toString(), "installing");
            QTRY_COMPARE(v.state(), "on");
            QScopedPointer<QNetworkReply> start(request("/api/voice/start", "POST", R"({"rate":16000})"));
            const int id = json(start.data()).value("id").toInt();
            QVERIFY(id > 0);
            const QByteArray said = QJsonDocument(QJsonObject{{"id", id}, {"sound", QString::fromLatin1(QByteArray("volume up").toBase64())}}).toJson();
            QScopedPointer<QNetworkReply> sound(request("/api/voice/sound", "POST", said));
            QCOMPARE(code(sound.data()), 200);
            QScopedPointer<QNetworkReply> stop(request("/api/voice/stop", "POST", QJsonDocument(QJsonObject{{"id", id}}).toJson()));
            const QJsonObject o = json(stop.data());
            QVERIFY(o.value("ok").toBool());
            QCOMPARE(o.value("did").toString(), "Louder");
            v.setOn(false);
        }
        qunsetenv("REEL_VOICE_HELPER");
        if (before.isNull()) qunsetenv("XDG_DATA_HOME"); else qputenv("XDG_DATA_HOME", before);
    }
    void keysAndText()
    {
        // No window here: the presses are accepted and go nowhere.
        QCOMPARE(statusOf("/api/remote/key", m_auth, "POST", R"({"key":"up"})"), 503);
        RemoteControl remote(nullptr);
        WebServer::setRemote(&remote);
        QCOMPARE(statusOf("/api/remote/key", m_auth, "POST", R"({"key":"up"})"), 200);
        QCOMPARE(statusOf("/api/remote/key", m_auth, "POST", R"({"key":"down","count":5})"), 200);
        QCOMPARE(statusOf("/api/remote/key", m_auth, "POST", R"({"key":"rm -rf"})"), 400);
        QCOMPARE(statusOf("/api/remote/text", m_auth, "POST", R"({"text":"abc"})"), 200);
        QCOMPARE(statusOf("/api/remote/text", m_auth, "POST", R"({"text":""})"), 400);
        QCOMPARE(statusOf("/api/remote/text", m_auth, "POST", "{\"text\":\"" + QByteArray(201, 'x') + "\"}"), 400);
        WebServer::setRemote(nullptr);
    }

    void watchingInABrowser()
    {
        QHttpServer media;
        QByteArray token;
        media.route("/v/start.m3u8", [&](const QHttpServerRequest &r) {
            token = r.value("X-Token");
            return QHttpServerResponse("application/vnd.apple.mpegurl",
                "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n#EXTINF:4,\nseg/1.ts?token=geheim\n"
                "#EXTINF:4,\nhttp://192.0.2.7/elsewhere.ts\n");
        });
        media.route("/v/seg/1.ts", [] { return QHttpServerResponse("video/mp2t", "PIECE"); });
        media.route("/sub.srt", [] { return QHttpServerResponse("text/plain", "1\r\n00:00:01,500 --> 00:00:03,000\r\nHallo\r\n"); });
        QTcpServer port;
        QVERIFY(port.listen(QHostAddress::LocalHost) && media.bind(&port));
        FakeLibrary lib;
        lib.mediaUrl = QStringLiteral("http://127.0.0.1:%1").arg(port.serverPort());
        WebServer::setLibrary(&lib);
        const auto post = [&](const QString &path, const QByteArray &body, bool auth = false) {
            QScopedPointer<QNetworkReply> r(request(path, "POST", body, auth));
            QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
            o["status"] = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            return o;
        };
        const auto get = [&](const QString &path) {
            QScopedPointer<QNetworkReply> r(request(path, "GET", {}, false));
            return qMakePair(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), r->readAll());
        };

        // Starting takes being signed in; the session's address is a key from then on.
        QCOMPARE(post("/api/watch", R"({"id":"e1"})")["status"].toInt(), 401);
        QVERIFY(post("/api/watch", R"({"id":"nope"})", true)["status"].toInt() >= 400);
        const QJsonObject started = post("/api/watch", R"({"id":"e1"})", true);
        QCOMPARE(started["status"].toInt(), 200);
        const QString session = started["session"].toString(), at = "/w/" + session;
        QCOMPARE(session.size(), 32);
        QCOMPARE(started["url"].toString(), "/watch/" + session);
        QCOMPARE(get("/watch/" + session).first, 200);
        QVERIFY(get("/w/" + QString(32, '0') + "/index.m3u8").first >= 400);

        // Nothing of the media server's address or sign-in reaches the browser.
        const auto info = get(at + "/info");
        QCOMPARE(info.first, 200);
        QVERIFY(!info.second.contains("geheim") && !info.second.contains(lib.mediaUrl.toUtf8()));
        const auto list = get(at + "/index.m3u8");
        QCOMPARE(list.first, 200);
        QCOMPARE(token, QByteArray("geheim"));
        QVERIFY(!list.second.contains("geheim") && !list.second.contains("192.0.2.7"));
        QVERIFY(list.second.contains("URI=\"/w/"));
        const QStringList lines = QString::fromUtf8(list.second).split('\n');
        QCOMPARE(get(lines.at(3)), qMakePair(200, QByteArray("PIECE")));
        QCOMPARE(lines.at(5), QStringLiteral("/w/elsewhere"));             // another host: never
        QCOMPARE(get(at + "/p/0123456789abcdef0123").first, 404);         // only what a playlist named
        QCOMPARE(get(at + "/subtitles/0").second, QByteArray("WEBVTT\n\n1\n00:00:01.500 --> 00:00:03.000\nHallo\n"));
        QCOMPARE(get(at + "/subtitles/3").first, 404);

        // How far it is goes to the media server; the next episode keeps the address.
        lib.reports.clear();
        QCOMPARE(post(at + "/progress", R"({"position":55,"paused":false})")["status"].toInt(), 200);
        QCOMPARE(post(at + "/next", R"({"position":290})")["status"].toInt(), 200);
        QCOMPARE(lib.reports, QStringList({"e1 progress 55", "e1 stopped 290", "open e2"}));
        QCOMPARE(post(at + "/next", R"({"position":300})")["status"].toInt(), 404);

        // Back to the TV, at the same second.
        const QString again = "/w/" + post("/api/watch", R"({"id":"e1","position":12})", true)["session"].toString();
        lib.reports.clear();
        QCOMPARE(post(again + "/tv", R"({"position":77})")["status"].toInt(), 200);
        QCOMPARE(lib.reports, QStringList({"e1 stopped 77", "tv e1 77"}));
        QVERIFY(get(again + "/index.m3u8").first >= 400);                  // over
        WebServer::setLibrary(nullptr);
    }

    void configTellsKinds()
    {
        QScopedPointer<QNetworkReply> r(request("/api/config"));
        const QJsonObject kinds = QJsonDocument::fromJson(r->readAll()).object().value("kinds").toObject();
        QCOMPARE(kinds["audio"].toObject()["delayMs"].toObject()["kind"].toString(), QStringLiteral("int"));
        QCOMPARE(kinds["audio"].toObject()["delayMs"].toObject()["min"].toInt(), -2000);
        QCOMPARE(kinds["web"].toObject()["enabled"].toObject()["kind"].toString(), QStringLiteral("bool"));
    }

    void jellyfinServers()
    {
        // Without the TV app (no Jellyfin client): 503, not a crash.
        QScopedPointer<QNetworkReply> none(request("/api/servers"));
        QCOMPARE(none->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 503);

        FakeJellyfin jf;
        WebServer::setJellyfin(&jf);
        delete m_server;                 // made again: it connects to the client when made
        m_server = new WebServer(this);

        QScopedPointer<QNetworkReply> r(request("/api/servers?check=1"));
        QCOMPARE(r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        QCOMPARE(o.value("servers").toArray().size(), 2);
        QCOMPARE(o.value("servers").toArray().at(1).toObject().value("name").toString(), QStringLiteral("Grandma"));
        QVERIFY(jf.calls.contains("check"));

        QCOMPARE(statusOf("/api/servers/bbb/use", m_auth, "POST"), 200);
        QVERIFY(jf.calls.contains("use bbb"));
        QCOMPARE(statusOf("/api/servers/zzz/use", m_auth, "POST"), 404);
        QCOMPARE(statusOf("/api/servers/bbb", m_auth, "DELETE"), 200);
        QVERIFY(jf.calls.contains("remove bbb"));
        QCOMPARE(statusOf("/api/servers", "Basic bm9wZTpub3Bl"), 401);

        // Adding: answered at once, the outcome comes with the list later.
        QCOMPARE(statusOf("/api/servers", m_auth, "POST", R"({"url":"not a url!","user":"x"})"), 400);
        QCOMPARE(statusOf("/api/servers", m_auth, "POST", R"({"url":"192.168.1.10:8096","user":""})"), 400);
        QCOMPARE(statusOf("/api/servers", m_auth, "POST",
                          R"({"url":"192.168.1.10:8096","user":"tester","password":"wrong"})"), 200);
        QVERIFY(jf.calls.contains("add 192.168.1.10:8096 tester wrong"));
        auto adding = [this] {
            QScopedPointer<QNetworkReply> r(request("/api/servers"));
            return QJsonDocument::fromJson(r->readAll()).object().value("adding").toObject();
        };
        QCOMPARE(adding().value("state").toString(), QStringLiteral("pending"));
        QTRY_COMPARE(adding().value("state").toString(), QStringLiteral("failed"));
        QVERIFY(adding().value("message").toString().contains("password"));
        QCOMPARE(statusOf("/api/servers", m_auth, "POST",
                          "{\"url\":\"https://jf.example.org\",\"user\":\"tester\",\"password\":\"right\"}"), 200);
        QTRY_COMPARE(adding().value("state").toString(), QStringLiteral("ok"));

        WebServer::setJellyfin(nullptr);
    }
};

QTEST_GUILESS_MAIN(TestWeb)
#include "test_web.moc"
