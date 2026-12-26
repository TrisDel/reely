#pragma once

#include <QPointer>
#include <QObject>
#include <QHttpServerResponse>
#include <QCache>
#include <QFuture>
#include <QSet>
#include <functional>

class QHttpServer;
class QHttpServerRequest;
class QTcpServer;
class GameLibrary;
class Installer;
class Updater;
class LibraryApi;
class Power;
class Standby;
class ScreensaverClips;
class SoundCheck;
class Voice;
class VideoHub;
class Finder;
class PadHub;
class WebWatch;
class RemoteControl;

// The web management interface: a phone/browser on the LAN configures the
// box at http://reely:8080 (user reely, password reely by default). Serves a
// single-page UI out of a bundled resource plus a small JSON API. Started
// from main.cpp when [web] enabled=true in reely.conf; a missing Qt HTTP
// server module disables the whole feature at build time (REEL_WEB).
//
// Everything here is LAN-trust by design: HTTP Basic auth against
// [web] user/password (default reely/reely) in reely.conf, or a phone's
// own token (see pairPhone). Plaintext on the
// local network is accepted for now; don't expose the port beyond it.
class WebServer : public QObject
{
    Q_OBJECT
public:
    explicit WebServer(QObject *parent = nullptr);
    ~WebServer() override;

    // A new web password set on the TV ("Connect a phone"): the running
    // server reads its login and remembered phones again, so it takes
    // effect at once (the page's own Save waits for a restart).
    static void reloadLogin();

    // The pairing code in the TV's QR code ("Connect a phone"): a phone or
    // browser that scans it pairs without the password (POST
    // /api/remote/pair {"code"}). Valid for 10 minutes and 10 wrong tries;
    // a new one replaces it.
    static QString newPairingCode();
    static void dropPairingCode();

    bool isListening() const;
    quint16 port() const;

    // The games library registers itself here (same process); the web UI
    // then manages ROMs through /api/games. Never owned by WebServer.
    static void setGames(GameLibrary *games) { s_games = games; }
    static GameLibrary *games() { return s_games; }
    // The live stick's installer (/api/install); registers itself likewise.
    static void setInstaller(Installer *installer) { s_installer = installer; }
    static Installer *installer() { return s_installer; }
    static void setPower(Power *power) { s_power = power; }
    static Power *power() { return s_power; }
    static void setStandby(Standby *standby) { s_standby = standby; }
    static Standby *standby() { return s_standby; }
    static void setVideos(VideoHub *videos) { s_videos = videos; }
    // The music player (its search page and the found covers' folder).
    static void setMusic(QObject *music) { s_music = music; }
    static void setWeather(QObject *weather) { s_weather = weather; }   // likewise its search page
    // The home screen's tiles (AppShelf: apps, openRequested).
    static void setShelf(QObject *shelf) { s_shelf = shelf; }
    static void setFinder(Finder *finder) { s_finder = finder; }   // searching every app
    static void setVoice(Voice *voice) { s_voice = voice; }
    static void setSound(SoundCheck *sound) { s_sound = sound; }
    static void setScreensaver(ScreensaverClips *clips) { s_screensaver = clips; }
    static ScreensaverClips *screensaver() { return s_screensaver; }
    static void setLibrary(LibraryApi *library) { s_library = library; }
    static LibraryApi *library() { return s_library; }
    static void setUpdater(Updater *updater) { s_updater = updater; }
    static Updater *updater() { return s_updater; }
    // Phones playing along (the WebSocket /api/pad).
    PadHub *pads() const { return m_pads; }
    // The phone remote's buttons go to the TV through this (main.cpp).
    static void setRemote(RemoteControl *remote) { s_remote = remote; }
    static RemoteControl *remote() { return s_remote; }
    // The Jellyfin servers (/api/servers): reely's LibraryClient, used
    // through its property `servers` and its methods addServer,
    // switchServer, removeServer and checkServers by name, so this file
    // doesn't depend on it. Set before the WebServer is made.
    static void setJellyfin(QObject *jellyfin) { s_jellyfin = jellyfin; }

    static constexpr int kMaxPhones = 50;

private slots:
    void onAddServerFinished(bool ok, const QString &message);

signals:
    // The page's Restart button, after the answer has gone out. main.cpp
    // quits the app on it; systemd starts reely again (Restart=always).
    void restartRequested();

private:
    QHttpServerResponse authed(const QHttpServerRequest &request,
                               const std::function<QHttpServerResponse()> &handler) const;
    QHttpServerResponse indexPage() const;
    QHttpServerResponse status() const;
    QHttpServerResponse getConfig() const;
    QHttpServerResponse putConfig(const QHttpServerRequest &request) const;
    QHttpServerResponse restartReely();
    QHttpServerResponse gamesList() const;
    QHttpServerResponse setUpGames(const QHttpServerRequest &request) const;
    // Installing from the live stick (/api/install...).
    QHttpServerResponse updateAction(const QString &action) const;
    QHttpServerResponse powerStatus() const;
    QHttpServerResponse backup() const;
    QHttpServerResponse restoreBackup(const QHttpServerRequest &request);
    QHttpServerResponse powerAction(const QString &action, const QHttpServerRequest &request) const;
    QHttpServerResponse screensaverAction(const QString &action, const QHttpServerRequest &request) const;
    QHttpServerResponse screensaverUpload(const QHttpServerRequest &request) const;
    QFuture<QHttpServerResponse> voiceAction(const QString &action, const QHttpServerRequest &request) const;
    QHttpServerResponse soundAction(const QString &action, const QHttpServerRequest &request) const;
    // The video apps: which have a tile, followed channels, search, play.
    QHttpServerResponse videosAction(const QString &action, const QHttpServerRequest &request) const;
    QFuture<QHttpServerResponse> videosAsk(const QHttpServerRequest &request, bool follow);
    QHttpServerResponse adminLogins(const QHttpServerRequest &request) const;
    QFuture<QHttpServerResponse> addAdmin(const QHttpServerRequest &request);
    // /api/library/...: answered once the media server has (a future).
    using LibraryCall = std::function<void(std::function<void(int, QJsonObject)>)>;
    QFuture<QHttpServerResponse> libraryCall(const QHttpServerRequest &request, LibraryCall call);
    // A picture by its key, from an address that was handed out ("": unknown).
    QFuture<QHttpServerResponse> pictureByKey(const QHttpServerRequest &request, const QString &key, const QString &url);
    QFuture<QHttpServerResponse> findIn(const QHttpServerRequest &request, const QString &app);
    QHttpServerResponse findAction(const QHttpServerRequest &request, bool all) const;
    QFuture<QHttpServerResponse> libraryAction(const QHttpServerRequest &request, const QString &action);
    QHttpServerResponse installStatus() const;
    QHttpServerResponse installAction(const QString &action, const QHttpServerRequest &request) const;
    QHttpServerResponse importRom(const QString &systemId, const QString &fileName,
                                  const QHttpServerRequest &request) const;
    QHttpServerResponse deleteRom(const QString &systemId, const QString &fileName) const;
    QHttpServerResponse importArchive(const QString &fileName, const QHttpServerRequest &request) const;
    QHttpServerResponse boxArt(const QString &systemId, const QString &fileName) const;
    QHttpServerResponse setBoxArt(const QString &systemId, const QString &fileName, const QHttpServerRequest &request) const;
    QHttpServerResponse searchBoxArt(const QString &systemId, const QHttpServerRequest &request) const;
    // The phone remote (/api/remote/...).
    QHttpServerResponse remoteKey(const QHttpServerRequest &request) const;
    QHttpServerResponse remoteText(const QHttpServerRequest &request) const;
    QHttpServerResponse remoteState() const;
    QHttpServerResponse remoteVolume(const QHttpServerRequest &request) const;
    // The phone app: what's playing (play, pause, seek, stop, tracks), its
    // picture, and who this box is (unauthenticated, for finding boxes).
    QHttpServerResponse remotePlayer(const QHttpServerRequest &request) const;
    QHttpServerResponse remoteArtwork();
    QHttpServerResponse info() const;
    void fetchArtwork(const QString &url) const;
    // A remembered phone: signing in once gives it a token of its own, sent
    // as "Authorization: Bearer <token>" from then on. Only a hash of each
    // token is kept, in reely.conf under [phones].
    QHttpServerResponse pairPhone(const QHttpServerRequest &request);
    QHttpServerResponse forgetPhone(const QHttpServerRequest &request);
    // Jellyfin servers (/api/servers).
    QHttpServerResponse listServers(const QHttpServerRequest &request) const;
    QHttpServerResponse addServer(const QHttpServerRequest &request);
    QHttpServerResponse useServer(const QString &id) const;
    QHttpServerResponse deleteServer(const QString &id) const;
    bool knownServer(const QString &id) const;
    bool basicAuthOk(const QHttpServerRequest &request) const;
    void readLogin();
    static QByteArray bearerHash(const QHttpServerRequest &request);
    // An Authorization value ("Basic ..." / "Bearer ...") that signs in.
    bool authValueOk(const QByteArray &value) const;

    QHttpServer *m_server = nullptr;   // owned; parented to m_tcp
    PadHub *m_pads = nullptr;
    WebWatch *m_watch = nullptr;
    void addWatchRoutes();
    QFuture<QHttpServerResponse> startWatching(const QHttpServerRequest &request);
    QTcpServer *m_tcp = nullptr;
    static GameLibrary *s_games;
    static Installer *s_installer;
    static LibraryApi *s_library;
    static Power *s_power;
    static Standby *s_standby;
    static ScreensaverClips *s_screensaver;
    static SoundCheck *s_sound;
    static Voice *s_voice;
    static VideoHub *s_videos;
    static Finder *s_finder;
    static QPointer<QObject> s_music, s_weather, s_shelf;
    QHttpServerResponse remoteApps() const;
    QHttpServerResponse allApps() const;
    QHttpServerResponse changeApps(const QHttpServerRequest &request) const;
    QHttpServerResponse openApp(const QHttpServerRequest &request) const;
    QHttpServerResponse appIcon(const QString &key) const;
    static QVariantMap shelfApp(const QString &key);
    static Updater *s_updater;
    static WebServer *s_current;
    static QString s_pairCode;
    static qint64 s_pairUntil;
    static int s_pairMisses;
    // The playing item's picture, fetched by reely (the server may need its
    // token) and handed to the phone app from here.
    mutable class QNetworkAccessManager *m_net = nullptr;
    mutable QString m_artUrl;          // the picture asked for
    mutable QByteArray m_art, m_artType;
    // Library pictures for the phone: type + bytes, by key (cost: KB).
    struct Picture { QByteArray type, data; };
    QCache<QString, Picture> m_pictures{48 * 1024};
    static RemoteControl *s_remote;
    static QObject *s_jellyfin;
    // The last "add a server" from the phone: state pending/ok/failed.
    QString m_addState, m_addMessage;
    QSet<QByteArray> m_phones;   // sha256 (hex) of each phone's token
    QString m_user = QStringLiteral("reely");
    QString m_password = QStringLiteral("reely");
};
