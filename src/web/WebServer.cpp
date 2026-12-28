#include "WebServer.h"

#include "core/AudioLevel.h"
#include "core/NowPlaying.h"
#include "games/BoxArt.h"
#include "games/GameLibrary.h"
#include "core/Installer.h"
#include "core/Updater.h"
#include "LibraryApi.h"
#include "core/Power.h"
#include "core/Standby.h"
#include "core/ScreensaverClips.h"
#include "core/SoundCheck.h"
#include "voice/Voice.h"
#include "videos/VideoHub.h"
#include "WebWatch.h"
#include "search/Finder.h"
#include "input/RemoteControl.h"
#include "PadHub.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QStandardPaths>
#include <QRandomGenerator>
#include <QBuffer>
#include <QHash>
#include <QImage>
#include <QFile>
#include <QHttpServer>
#include <QTcpServer>
#include <QHttpServerRequest>
#include <QHttpServerWebSocketUpgradeResponse>
#include <QWebSocket>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPromise>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QNetworkInterface>
#include <QSaveFile>
#include <QSettings>
#include <QCoreApplication>
#include <QSysInfo>
#include <QNetworkReply>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace {

// Every configuration key the management UI may read or change, with what
// a value must look like. Values are stored as strings; the app converts
// when it reads them. Everything is read at startup, so any change needs a
// restart (the PUT response says so).
enum class Kind { Bool, Int, Codecs, User, Password, AudioDevice };
struct ConfigKey {
    const char *section;
    const char *key;
    Kind kind;
    const char *standard = "";   // what it is until somebody sets it (as the code that reads it has it)
    int min = 0;    // Int only
    int max = 0;
};
constexpr ConfigKey kConfigKeys[] = {
    {"audio", "device", Kind::AudioDevice},
    {"audio", "delayMs", Kind::Int, "0", -2000, 2000},
    {"audio", "passthrough", Kind::Codecs},
    {"audio", "maxChannels", Kind::Int, "0", 0, 8},
    {"home", "recentlyAdded", Kind::Bool, "false"},
    {"display", "matchFrameRate", Kind::Bool, "true"},
    {"display", "switchDelayMs", Kind::Int, "2000", 0, 10000},
    {"display", "intro", Kind::Bool, "true"},
    {"highlights", "updateMinutes", Kind::Int, "15", 0, 1440},
    {"web", "enabled", Kind::Bool, "true"},
    {"web", "port", Kind::Int, "8080", 1024, 65535},   // reely isn't root: no ports below 1024
    {"web", "user", Kind::User, "reely"},
    {"web", "password", Kind::Password},
};

// The value as it will be stored, or a null string when it doesn't fit.
// An empty string clears a setting (back to its default), except for the
// login, which can't be emptied from the page.
QString normalized(const ConfigKey &k, const QJsonValue &v)
{
    QString text = v.isBool() ? QString::fromLatin1(v.toBool() ? "true" : "false")
                 : v.isDouble() ? QString::number(v.toDouble(), 'g', 10)
                 : v.isString() ? v.toString().trimmed()
                 : QString();
    if (!v.isBool() && !v.isDouble() && !v.isString())
        return {};
    if (text.isEmpty())
        return (k.kind == Kind::User || k.kind == Kind::Password) ? QString() : QStringLiteral("");
    switch (k.kind) {
    case Kind::Bool:
        text = text.toLower();
        return text == QLatin1String("true") || text == QLatin1String("false") ? text : QString();
    case Kind::Int: {
        bool ok = false;
        const int n = text.toInt(&ok);
        return ok && n >= k.min && n <= k.max ? QString::number(n) : QString();
    }
    case Kind::Codecs: {
        static const QRegularExpression list(QStringLiteral("^[a-z0-9-]+(\\s*,\\s*[a-z0-9-]+)*$"));
        text = text.toLower();
        return list.match(text).hasMatch() ? text : QString();
    }
    case Kind::AudioDevice: {
        // An mpv audio-device: "auto", "alsa/plughw:CARD=sofessx8336,DEV=5"...
        static const QRegularExpression device(QStringLiteral("^[A-Za-z0-9/_:=,.-]{1,120}$"));
        return device.match(text).hasMatch() ? text : QString();
    }
    case Kind::User:
        // Basic auth splits "user:password" at the first colon.
        return !text.contains(QLatin1Char(':')) && text.size() <= 64 ? text : QString();
    case Kind::Password:
        return v.isString() && text.size() >= 6 && text.size() <= 128 ? v.toString() : QString();
    }
    return {};
}

QString kindName(Kind kind)
{
    switch (kind) {
    case Kind::Bool: return QStringLiteral("bool");
    case Kind::Int: return QStringLiteral("int");
    case Kind::Codecs: return QStringLiteral("codecs");
    case Kind::User: return QStringLiteral("user");
    case Kind::Password: return QStringLiteral("password");
    case Kind::AudioDevice: return QStringLiteral("audioDevice");
    }
    return QStringLiteral("text");
}

QString fullKey(const ConfigKey &k)
{
    return QStringLiteral("%1/%2").arg(QString::fromLatin1(k.section), QString::fromLatin1(k.key));
}

const ConfigKey *findKey(const QString &section, const QString &key)
{
    for (const ConfigKey &k : kConfigKeys)
        if (section == QLatin1String(k.section) && key == QLatin1String(k.key))
            return &k;
    return nullptr;
}

} // namespace

WebServer::WebServer(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    if (!s.value(QStringLiteral("web/enabled"), true).toBool()) {
        qInfo("reely: web management is off (web/enabled=false in reely.conf)");
        return;
    }
    s_current = this;
    readLogin();
    const quint16 port = quint16(s.value(QStringLiteral("web/port"), 8080).toUInt());

    m_server = new QHttpServer(this);

    // The page itself is open; only the API is behind the login.
    m_server->route(QStringLiteral("/"), [this] { return indexPage(); });

    m_server->route(QStringLiteral("/api/status"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return status(); });
                    });
    m_server->route(QStringLiteral("/api/config"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return getConfig(); });
                    });
    m_server->route(QStringLiteral("/api/games"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return gamesList(); });
                    });
    m_server->route(QStringLiteral("/api/games/setup"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return setUpGames(request); });
                    });
    // Backup: settings and sign-ins, game saves, chosen covers, as one file;
    // restoring writes them back and restarts reely.
    m_server->route(QStringLiteral("/api/backup"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return backup(); });
                    });
    m_server->route(QStringLiteral("/api/backup/restore"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return restoreBackup(request); });
                    });
    // Power: the sleep timer, "when nothing happens", the last minute's
    // "stay on", and switching the box off (what plays stops first).
    m_server->route(QStringLiteral("/api/power"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return powerStatus(); });
                    });
    m_server->route(QStringLiteral("/api/power/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return powerAction(action, request); });
                    });
    // The TV's home screen on the phone: its tiles, their pictures, and
    // opening one on the TV.
    m_server->route(QStringLiteral("/api/remote/apps"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) { return authed(request, [this] { return remoteApps(); }); });
    m_server->route(QStringLiteral("/api/remote/apps"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return authed(request, [&] { return openApp(request); }); });
    m_server->route(QStringLiteral("/api/remote/app-icon/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &key, const QHttpServerRequest &request) {
                        return authed(request, [&] { return appIcon(key); });
                    });
    // The Apps manager: every app, on the home screen or not.
    m_server->route(QStringLiteral("/api/apps"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) { return authed(request, [this] { return allApps(); }); });
    m_server->route(QStringLiteral("/api/apps"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return authed(request, [&] { return changeApps(request); }); });
    // The video apps. Searching and following ask YouTube first (a future).
    m_server->route(QStringLiteral("/api/videos"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return videosAction(QString(), request); });
                    });
    m_server->route(QStringLiteral("/api/videos/search"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return videosAsk(request, false); });
    m_server->route(QStringLiteral("/api/videos/follow"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return videosAsk(request, true); });
    m_server->route(QStringLiteral("/api/videos/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return videosAction(action, request); });
                    });
    // Sound check: where the sound goes, test tones, choosing the output.
    m_server->route(QStringLiteral("/api/sound"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return soundAction(QString(), request); });
                    });
    m_server->route(QStringLiteral("/api/sound/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return soundAction(action, request); });
                    });
    // Voice control: the phone's microphone.
    m_server->route(QStringLiteral("/api/voice"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) { return voiceAction({}, request); });
    m_server->route(QStringLiteral("/api/voice/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) { return voiceAction(action, request); });
    // Admin logins (SSH): which there are, and adding one. The web
    // password only: a paired phone's token isn't enough for this.
    m_server->route(QStringLiteral("/api/admin"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return adminLogins(request); });
                    });
    m_server->route(QStringLiteral("/api/admin"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return addAdmin(request); });
    // Screensaver videos kept on the box: the ready-made set, the viewer's
    // own (uploaded in pieces), removing them.
    m_server->route(QStringLiteral("/api/screensaver"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return screensaverAction(QString(), request); });
                    });
    m_server->route(QStringLiteral("/api/screensaver/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return screensaverAction(action, request); });
                    });
    m_server->route(QStringLiteral("/api/screensaver-upload"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return screensaverUpload(request); });
                    });
    // Updates: what's there, look now, install, restart the box.
    m_server->route(QStringLiteral("/api/update"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return updateAction(QString()); });
                    });
    m_server->route(QStringLiteral("/api/update/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return updateAction(action); });
                    });
    // Installing from the live stick.
    m_server->route(QStringLiteral("/api/install"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return installStatus(); });
                    });
    m_server->route(QStringLiteral("/api/install/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return authed(request, [&] { return installAction(action, request); });
                    });
    // Box art: the picture itself, a search, and the phone's choice.
    m_server->route(QStringLiteral("/api/games-art/<arg>/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &systemId, const QString &fileName, const QHttpServerRequest &request) {
                        return authed(request, [&] { return boxArt(systemId, fileName); });
                    });
    m_server->route(QStringLiteral("/api/games-art/<arg>/<arg>"), QHttpServerRequest::Method::Post | QHttpServerRequest::Method::Put,
                    [this](const QString &systemId, const QString &fileName, const QHttpServerRequest &request) {
                        return authed(request, [&] { return setBoxArt(systemId, fileName, request); });
                    });
    m_server->route(QStringLiteral("/api/games-art-search/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &systemId, const QHttpServerRequest &request) {
                        return authed(request, [&] { return searchBoxArt(systemId, request); });
                    });
    m_server->route(QStringLiteral("/api/games-zip/<arg>"), QHttpServerRequest::Method::Put,
                    [this](const QString &fileName, const QHttpServerRequest &request) {
                        return authed(request, [&] { return importArchive(fileName, request); });
                    });
    m_server->route(QStringLiteral("/api/games/<arg>/<arg>"), QHttpServerRequest::Method::Put,
                    [this](const QString &systemId, const QString &fileName,
                           const QHttpServerRequest &request) {
                        return authed(request, [&] { return importRom(systemId, fileName, request); });
                    });
    m_server->route(QStringLiteral("/api/games/<arg>/<arg>"), QHttpServerRequest::Method::Delete,
                    [this](const QString &systemId, const QString &fileName,
                           const QHttpServerRequest &request) {
                        return authed(request, [&] { return deleteRom(systemId, fileName); });
                    });
    m_server->route(QStringLiteral("/api/actions/restart"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return restartReely(); });
                    });
    m_server->route(QStringLiteral("/api/config"), QHttpServerRequest::Method::Put,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return putConfig(request); });
                    });

    // The phone remote.
    m_server->route(QStringLiteral("/api/remote/key"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return remoteKey(request); });
                    });
    m_server->route(QStringLiteral("/api/remote/text"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return remoteText(request); });
                    });
    m_server->route(QStringLiteral("/api/remote/state"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return remoteState(); });
                    });
    m_server->route(QStringLiteral("/api/remote/open"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&request] {
                            // {"id": "<a search result's id>"}: the TV opens its details.
                            const QString id = QJsonDocument::fromJson(request.body()).object()
                                                   .value(QStringLiteral("id")).toString();
                            static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9-]{1,64}$"));
                            if (!s_jellyfin || !ok.match(id).hasMatch())
                                return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "expected {\"id\": ...}"}},
                                                           QHttpServerResponse::StatusCode::BadRequest);
                            QMetaObject::invokeMethod(s_jellyfin, "requestOpen", Q_ARG(QString, id));
                            return QHttpServerResponse(QJsonObject{{"ok", true}});
                        });
                    });
    m_server->route(QStringLiteral("/api/remote/volume"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return remoteVolume(request); });
                    });
    m_server->route(QStringLiteral("/api/remote/player"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return remotePlayer(request); });
                    });
    m_server->route(QStringLiteral("/api/remote/artwork"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this] { return remoteArtwork(); });
                    });
    // The library, for the phone app: browse, search, play on the TV.
    m_server->route(QStringLiteral("/api/library/home"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return libraryCall(request, [](auto reply) { s_library->home(reply); });
                    });
    m_server->route(QStringLiteral("/api/library/items/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &id, const QHttpServerRequest &request) {
                        return libraryCall(request, [id](auto reply) { s_library->items(id, reply); });
                    });
    m_server->route(QStringLiteral("/api/library/item/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &id, const QHttpServerRequest &request) {
                        bool ok = false;
                        int season = request.query().queryItemValue(QStringLiteral("season")).toInt(&ok);
                        if (!ok) season = -1;
                        return libraryCall(request, [id, season](auto reply) { s_library->item(id, season, reply); });
                    });
    m_server->route(QStringLiteral("/api/library/search"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        const QString text = request.query().queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded)
                                                 .trimmed().left(100);
                        return libraryCall(request, [text](auto reply) {
                            if (text.isEmpty())
                                reply(200, QJsonObject{{"movies", QJsonArray()}, {"shows", QJsonArray()},
                                                       {"episodes", QJsonArray()}});
                            else
                                s_library->search(text, reply);
                        });
                    });
    m_server->route(QStringLiteral("/api/library/image/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &key, const QHttpServerRequest &request) {
                        return pictureByKey(request, key, s_library ? s_library->imageUrl(key) : QString());
                    });
    // Searching every app: which there are, what one finds, its pictures,
    // opening something (or the app's own search) on the TV.
    m_server->route(QStringLiteral("/api/search"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [] {
                            return s_finder ? QHttpServerResponse(s_finder->apps())
                                            : QHttpServerResponse(QHttpServerResponse::StatusCode::ServiceUnavailable);
                        });
                    });
    m_server->route(QStringLiteral("/api/search/image/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &key, const QHttpServerRequest &request) {
                        return pictureByKey(request, key, s_finder ? s_finder->pictureUrl(key) : QString());
                    });
    m_server->route(QStringLiteral("/api/search/in/<arg>"), QHttpServerRequest::Method::Get,
                    [this](const QString &app, const QHttpServerRequest &request) { return findIn(request, app); });
    m_server->route(QStringLiteral("/api/search/open"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return findAction(request, false); });
                    });
    m_server->route(QStringLiteral("/api/search/all"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [&] { return findAction(request, true); });
                    });
    m_server->route(QStringLiteral("/api/library/<arg>"), QHttpServerRequest::Method::Post,
                    [this](const QString &action, const QHttpServerRequest &request) {
                        return libraryAction(request, action);
                    });
    addWatchRoutes();
    // Who this is, without signing in: the phone app's list of boxes.
    m_server->route(QStringLiteral("/api/info"), QHttpServerRequest::Method::Get, [this] { return info(); });
    m_server->route(QStringLiteral("/api/remote/pair"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) { return pairPhone(request); });
    m_server->route(QStringLiteral("/api/remote/pair"), QHttpServerRequest::Method::Delete,
                    [this](const QHttpServerRequest &request) { return forgetPhone(request); });

    // Jellyfin servers.
    m_server->route(QStringLiteral("/api/servers"), QHttpServerRequest::Method::Get,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return listServers(request); });
                    });
    m_server->route(QStringLiteral("/api/servers"), QHttpServerRequest::Method::Post,
                    [this](const QHttpServerRequest &request) {
                        return authed(request, [this, &request] { return addServer(request); });
                    });
    m_server->route(QStringLiteral("/api/servers/<arg>/use"), QHttpServerRequest::Method::Post,
                    [this](const QString &id, const QHttpServerRequest &request) {
                        return authed(request, [this, &id] { return useServer(id); });
                    });
    m_server->route(QStringLiteral("/api/servers/<arg>"), QHttpServerRequest::Method::Delete,
                    [this](const QString &id, const QHttpServerRequest &request) {
                        return authed(request, [this, &id] { return deleteServer(id); });
                    });
    if (s_jellyfin)
        connect(s_jellyfin, SIGNAL(addServerFinished(bool,QString)), this, SLOT(onAddServerFinished(bool,QString)));

    // Phones as game controllers: a WebSocket. Browsers can't add headers
    // to one, so the sign-in rides in the address (?auth=Bearer%20...).
    m_pads = new PadHub(this);
    m_server->addWebSocketUpgradeVerifier(this, [this](const QHttpServerRequest &request) {
        if (request.url().path() != QLatin1String("/api/pad"))
            return QHttpServerWebSocketUpgradeResponse::passToNext();
        const QString auth = QUrlQuery(request.url()).queryItemValue(QStringLiteral("auth"), QUrl::FullyDecoded);
        return authValueOk(auth.toUtf8()) ? QHttpServerWebSocketUpgradeResponse::accept()
                                          : QHttpServerWebSocketUpgradeResponse::deny();
    });
    connect(m_server, &QAbstractHttpServer::newWebSocketConnection, this, [this] {
        while (m_server->hasPendingWebSocketConnections())
            m_pads->add(m_server->nextPendingWebSocketConnection());
    });

    m_tcp = new QTcpServer(this);
    if (!m_tcp->listen(QHostAddress::Any, port)) {
        qWarning("reely: web management couldn't listen on port %u", unsigned(port));
        return;
    }
    m_server->bind(m_tcp);
    qInfo("reely: web management on port %u (user '%s'; password from reely.conf or its default)",
          unsigned(m_tcp->serverPort()), qPrintable(m_user));
}

WebServer::~WebServer()
{
    if (s_current == this)
        s_current = nullptr;
}

void WebServer::readLogin()
{
    QSettings s;
    m_user = s.value(QStringLiteral("web/user"), QStringLiteral("reely")).toString();
    m_password = s.value(QStringLiteral("web/password"), QStringLiteral("reely")).toString();
    m_phones.clear();
    s.beginGroup(QStringLiteral("phones"));
    for (const QString &hash : s.childGroups())
        m_phones.insert(hash.toLatin1());
    s.endGroup();
}

void WebServer::reloadLogin()
{
    if (s_current)
        s_current->readLogin();
}

bool WebServer::isListening() const { return m_tcp && m_tcp->isListening(); }
quint16 WebServer::port() const { return m_tcp ? m_tcp->serverPort() : 0; }

GameLibrary *WebServer::s_games = nullptr;
Installer *WebServer::s_installer = nullptr;
Updater *WebServer::s_updater = nullptr;
LibraryApi *WebServer::s_library = nullptr;
Power *WebServer::s_power = nullptr;
Standby *WebServer::s_standby = nullptr;
ScreensaverClips *WebServer::s_screensaver = nullptr;
SoundCheck *WebServer::s_sound = nullptr;
Voice *WebServer::s_voice = nullptr;
VideoHub *WebServer::s_videos = nullptr;
Finder *WebServer::s_finder = nullptr;
QPointer<QObject> WebServer::s_music, WebServer::s_weather, WebServer::s_shelf;
WebServer *WebServer::s_current = nullptr;
QString WebServer::s_pairCode;
qint64 WebServer::s_pairUntil = 0;
int WebServer::s_pairMisses = 0;
RemoteControl *WebServer::s_remote = nullptr;
QObject *WebServer::s_jellyfin = nullptr;

bool WebServer::basicAuthOk(const QHttpServerRequest &request) const
{
    const QByteArray expected = "Basic "
        + QStringLiteral("%1:%2").arg(m_user, m_password).toUtf8().toBase64();
    // Compared as hashes: equally long, and a compare that stops at the
    // first difference tells nothing about the password.
    const auto digest = [](const QByteArray &b) {
        return QCryptographicHash::hash(b, QCryptographicHash::Sha256);
    };
    return digest(request.value("Authorization")) == digest(expected);
}

QByteArray WebServer::bearerHash(const QHttpServerRequest &request)
{
    const QByteArray auth = request.value("Authorization");
    if (!auth.startsWith("Bearer "))
        return {};
    const QByteArray token = auth.mid(7).trimmed();
    if (token.size() < 32 || token.size() > 128)
        return {};
    return QCryptographicHash::hash(token, QCryptographicHash::Sha256).toHex();
}

bool WebServer::authValueOk(const QByteArray &value) const
{
    const QByteArray expected = "Basic "
        + QStringLiteral("%1:%2").arg(m_user, m_password).toUtf8().toBase64();
    const auto digest = [](const QByteArray &b) {
        return QCryptographicHash::hash(b, QCryptographicHash::Sha256);
    };
    if (digest(value) == digest(expected))
        return true;
    if (!value.startsWith("Bearer "))
        return false;
    const QByteArray token = value.mid(7).trimmed();
    return token.size() >= 32 && token.size() <= 128
        && m_phones.contains(QCryptographicHash::hash(token, QCryptographicHash::Sha256).toHex());
}

QHttpServerResponse WebServer::authed(const QHttpServerRequest &request,
                                      const std::function<QHttpServerResponse()> &handler) const
{
    // A set lookup of the token's hash: the token itself is never compared.
    if (basicAuthOk(request) || m_phones.contains(bearerHash(request)))
        return handler();
    // No WWW-Authenticate header on purpose: Qt 6.8's QHttpServerResponse has
    // no header API at all (6.9 had one briefly, 6.10 replaced it), so the
    // page sends credentials itself; this 401 alone drives its sign-in form.
    return QHttpServerResponse(QStringLiteral("Sign in required"),
                               QHttpServerResponse::StatusCode::Unauthorized);
}

QHttpServerResponse WebServer::indexPage() const
{
    // fromFile: infers the content type, streams from the qrc resource.
    if (!QFile::exists(QStringLiteral(":/web/index.html")))
        return QHttpServerResponse(QStringLiteral("page missing"),
                                   QHttpServerResponse::StatusCode::NotFound);
    // no-cache: the phone asks again each time, so after an update it never
    // runs the old page against the new box (0.24.0 showed "undefined").
    QHttpServerResponse response = QHttpServerResponse::fromFile(QStringLiteral(":/web/index.html"));
    QHttpHeaders headers = response.headers();
    headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::CacheControl, "no-cache");
    response.setHeaders(std::move(headers));
    return response;
}

QHttpServerResponse WebServer::status() const
{
    return QHttpServerResponse(QJsonObject{
        {"version", QStringLiteral(REEL_VERSION)},
        {"qt", QStringLiteral(QT_VERSION_STR)},
        {"listening", isListening()},
        {"port", port()},
    });
}

QHttpServerResponse WebServer::getConfig() const
{
    QSettings s;
    QJsonObject grouped;
    QJsonObject kinds;   // how the page shows each value
    for (const ConfigKey &k : kConfigKeys) {
        QJsonObject kindSection = kinds[QString::fromLatin1(k.section)].toObject();
        QJsonObject kind{{"kind", kindName(k.kind)}, {"standard", QString::fromLatin1(k.standard)}};
        if (k.kind == Kind::Int) {
            kind[QStringLiteral("min")] = k.min;
            kind[QStringLiteral("max")] = k.max;
        }
        kindSection[QString::fromLatin1(k.key)] = kind;
        kinds[QString::fromLatin1(k.section)] = kindSection;
        QJsonObject section = grouped[QString::fromLatin1(k.section)].toObject();
        // The password is never sent back: the page leaves it blank, and a
        // blank password in a change means "keep it".
        // A value with commas written by hand without quotes reads as a list.
        const QVariant v = s.value(fullKey(k));
        const QString text = v.typeId() == QMetaType::QStringList
            ? v.toStringList().join(QLatin1Char(',')) : v.toString();
        // Never set: what it is then, not an empty field.
        section[QString::fromLatin1(k.key)] = k.kind == Kind::Password ? QString()
            : text.isEmpty() ? QString::fromLatin1(k.standard) : text;
        grouped[QString::fromLatin1(k.section)] = section;
    }
    return QHttpServerResponse(QJsonObject{{"values", grouped}, {"kinds", kinds}});
}

QHttpServerResponse WebServer::gamesList() const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"retroarch", false}, {"systems", QJsonArray{}}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    return QHttpServerResponse(QJsonObject{{"retroarch", s_games->available()},
                                           {"systems", QJsonArray::fromVariantList(
                                                           s_games->installedSystems())},
                                           {"consoles", QJsonArray::fromVariantList(s_games->consoles())},
                                           {"setup", QJsonObject::fromVariantMap(s_games->setupStatus())}});
}

QHttpServerResponse WebServer::installStatus() const
{
    if (!s_installer)
        return QHttpServerResponse(QJsonObject{{"live", false}});
    QJsonObject out = QJsonObject::fromVariantMap(s_installer->status());
    return QHttpServerResponse(out);
}

// POST /api/install/disks            list the disks again
// POST /api/install/admin            {"name", "password", "key"} ({} clears it)
// POST /api/install/start            {"disk": "/dev/...", "confirm": "erase"}
// POST /api/install/restart          after installing
QHttpServerResponse WebServer::installAction(const QString &action, const QHttpServerRequest &request) const
{
    auto error = [](const QString &why, QHttpServerResponse::StatusCode code) {
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", why}}, code);
    };
    if (!s_installer || !s_installer->live())
        return error(QStringLiteral("reely isn't running from its USB stick"), QHttpServerResponse::StatusCode::NotFound);
    const QJsonObject body = QJsonDocument::fromJson(request.body()).object();
    if (action == QLatin1String("disks")) {
        s_installer->refreshDisks();
    } else if (action == QLatin1String("admin")) {
        const QString name = body.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) {
            s_installer->clearAdmin();
        } else {
            const QString why = s_installer->setAdmin(name, body.value(QStringLiteral("password")).toString(),
                                                      body.value(QStringLiteral("key")).toString());
            if (!why.isEmpty())
                return error(why, QHttpServerResponse::StatusCode::BadRequest);
        }
    } else if (action == QLatin1String("start")) {
        if (body.value(QStringLiteral("confirm")).toString() != QLatin1String("erase"))
            return error(QStringLiteral("say {\"confirm\": \"erase\"}: the disk is erased"),
                         QHttpServerResponse::StatusCode::BadRequest);
        if (s_installer->state() == QLatin1String("working"))
            return error(QStringLiteral("installing already"), QHttpServerResponse::StatusCode::Conflict);
        if (!s_installer->install(body.value(QStringLiteral("disk")).toString()))
            return error(QStringLiteral("that disk isn't one of the box's disks (list them again)"),
                         QHttpServerResponse::StatusCode::BadRequest);
    } else if (action == QLatin1String("restart")) {
        if (!s_installer->restart())
            return error(QStringLiteral("can't restart now"), QHttpServerResponse::StatusCode::Conflict);
    } else {
        return error(QStringLiteral("unknown action"), QHttpServerResponse::StatusCode::NotFound);
    }
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

// {"consoles": ["nes", ...]}: install those (and only those); [] removes Games.
QHttpServerResponse WebServer::setUpGames(const QHttpServerRequest &request) const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "games unavailable"}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonValue list = QJsonDocument::fromJson(request.body()).object().value(QStringLiteral("consoles"));
    if (!list.isArray())
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "consoles: a list of console ids"}},
                                   QHttpServerResponse::StatusCode::BadRequest);
    QStringList ids;
    for (const QJsonValue &v : list.toArray())
        ids << v.toString();
    if (!s_games->canSetUp())
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "this box has no Games installer (sudo reely-setup adds it)"}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    if (s_games->setupState() == QLatin1String("working"))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "Games is being set up already"}},
                                   QHttpServerResponse::StatusCode::Conflict);
    if (!s_games->setUp(ids))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "not accepted: " + ids.join(QLatin1String(", "))}},
                                   QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::importRom(const QString &systemId, const QString &fileName,
                                         const QHttpServerRequest &request) const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "games unavailable"}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    if (!s_games->importRom(systemId, fileName, request.body()))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", s_games->lastError()}},
                                   QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::importArchive(const QString &fileName, const QHttpServerRequest &request) const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "games unavailable"}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    QJsonObject result = QJsonObject::fromVariantMap(s_games->importArchive(fileName, request.body()));
    if (result.contains(QStringLiteral("error"))) {
        result.insert(QStringLiteral("ok"), false);
        return QHttpServerResponse(result, QHttpServerResponse::StatusCode::BadRequest);
    }
    result.insert(QStringLiteral("ok"), true);
    return QHttpServerResponse(result);
}

QHttpServerResponse WebServer::boxArt(const QString &systemId, const QString &fileName) const
{
    if (!s_games || !s_games->hasRom(systemId, fileName))
        return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
    QFile f(BoxArt::pathFor(systemId, fileName));
    if (!f.open(QIODevice::ReadOnly))
        return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
    return QHttpServerResponse(QByteArrayLiteral("image/png"), f.readAll());
}

// POST {"name": "<a picture's name from the search>"} or {"keep": true}
// (the name tile); PUT with an image (a photo from the phone).
QHttpServerResponse WebServer::setBoxArt(const QString &systemId, const QString &fileName,
                                         const QHttpServerRequest &request) const
{
    if (!s_games || !s_games->hasRom(systemId, fileName))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "no such game"}},
                                   QHttpServerResponse::StatusCode::NotFound);
    BoxArt *art = s_games->boxArt();
    if (request.method() == QHttpServerRequest::Method::Put) {
        if (!art->useImage(systemId, fileName, request.body()))
            return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "not a picture reely can read (PNG or JPEG)"}},
                                       QHttpServerResponse::StatusCode::BadRequest);
        return QHttpServerResponse(QJsonObject{{"ok", true}});
    }
    const QJsonObject body = QJsonDocument::fromJson(request.body()).object();
    if (body.value(QStringLiteral("keep")).toBool()) {
        art->keepNameTile(systemId, fileName);
        return QHttpServerResponse(QJsonObject{{"ok", true}});
    }
    if (!art->useName(systemId, fileName, body.value(QStringLiteral("name")).toString()))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "expected {\"name\": ...} or {\"keep\": true}"}},
                                   QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::searchBoxArt(const QString &systemId, const QHttpServerRequest &request) const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"results", QJsonArray()}}, QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QString q = QUrlQuery(request.url()).queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded).left(100);
    bool loading = false;
    QJsonArray results;
    for (const QString &name : s_games->boxArt()->search(systemId, q, 6, &loading))
        results.append(QJsonObject{{"name", name}, {"url", BoxArt::urlFor(systemId, name)}});
    return QHttpServerResponse(QJsonObject{{"results", results}, {"loading", loading}});
}

QHttpServerResponse WebServer::deleteRom(const QString &systemId, const QString &fileName) const
{
    if (!s_games)
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "games unavailable"}},
                                   QHttpServerResponse::StatusCode::ServiceUnavailable);
    if (!s_games->deleteRom(systemId, fileName))
        return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", "no such ROM"}},
                                   QHttpServerResponse::StatusCode::NotFound);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::restartReely()
{
    // Answer first, restart a beat later: the response has to flush before
    // this very process goes down. reely runs as a plain user, which may not
    // restart services; it simply quits (see main.cpp), and systemd starts it
    // again (Restart=always in reely.service). Quitting normally also puts
    // the TV's display mode back. On a desktop the window just closes.
    QTimer::singleShot(800, this, [this] {
        qInfo("reely: quitting to restart with the new settings");
        emit restartRequested();
    });
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"restarting", true}});
}

QHttpServerResponse WebServer::putConfig(const QHttpServerRequest &request) const
{
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(request.body(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return QHttpServerResponse(QStringLiteral("expected a JSON object {section: {key: value}}"),
                                   QHttpServerResponse::StatusCode::BadRequest);

    // Everything is checked first; only a change that is right as a whole is
    // written (a half-applied change could lock the page out).
    const QJsonObject incoming = doc.object();
    QJsonArray rejected;
    QJsonArray invalid;
    QList<QPair<QString, QString>> writes;
    for (const QString &section : incoming.keys()) {
        if (!incoming.value(section).isObject()) {
            rejected << section;
            continue;
        }
        const QJsonObject keys = incoming.value(section).toObject();
        for (const QString &key : keys.keys()) {
            const ConfigKey *k = findKey(section, key);
            const QString name = QStringLiteral("%1/%2").arg(section, key);
            if (!k) {
                rejected << name;
                continue;
            }
            if (k->kind == Kind::Password && keys.value(key).isString()
                && keys.value(key).toString().isEmpty())
                continue; // blank: keep the current password (anything else not text is invalid)
            const QString value = normalized(*k, keys.value(key));
            if (value.isNull())
                invalid << name;
            else       // what it is by itself needs no setting
                writes << qMakePair(name, value == QLatin1String(k->standard) ? QStringLiteral("") : value);
        }
    }
    if (!rejected.isEmpty() || !invalid.isEmpty())
        return QHttpServerResponse(
            QJsonObject{{"ok", false}, {"unknownKeys", rejected}, {"invalidValues", invalid}},
            QHttpServerResponse::StatusCode::BadRequest);

    QSettings s;
    QJsonArray changed;
    for (const auto &[name, value] : std::as_const(writes)) {
        if (value.isEmpty())
            s.remove(name); // back to the default
        else
            s.setValue(name, value);
        changed << name;
        // A new password signs every remembered phone out (after the
        // restart, when the new password is in use too).
        if (name == QLatin1String("web/password"))
            s.remove(QStringLiteral("phones"));
    }
    s.sync();
    // Everything is read at startup: any change needs a restart to take effect.
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"restartRequired", changed}});
}

// ---------------------------------------------------------------------------
// The phone remote

namespace {

QJsonObject bodyObject(const QHttpServerRequest &request)
{
    const QJsonDocument doc = QJsonDocument::fromJson(request.body());
    return doc.isObject() ? doc.object() : QJsonObject();
}

QHttpServerResponse jsonError(const char *message, QHttpServerResponse::StatusCode code)
{
    return QHttpServerResponse(QJsonObject{{"ok", false}, {"error", QString::fromLatin1(message)}}, code);
}

} // namespace

// GET /api/update: the status; POST /api/update/check | install | restart.
QHttpServerResponse WebServer::updateAction(const QString &action) const
{
    if (!s_updater || !s_updater->supported())
        return action.isEmpty() ? QHttpServerResponse(QJsonObject{{"supported", false}})
                                : jsonError("updates aren't set up on this box (sudo reely-setup)",
                                            QHttpServerResponse::StatusCode::NotFound);
    if (action.isEmpty())
        return QHttpServerResponse(QJsonObject::fromVariantMap(s_updater->status()));
    bool ok = false;
    if (action == QLatin1String("check"))
        ok = s_updater->check();
    else if (action == QLatin1String("install"))
        ok = s_updater->install();
    else if (action == QLatin1String("restart"))
        ok = s_updater->restartBox();
    else if (action == QLatin1String("shutdown"))
        ok = s_updater->shutDownBox();
    else
        return jsonError("unknown action", QHttpServerResponse::StatusCode::NotFound);
    if (!ok)
        return jsonError("busy: the updater is already at work", QHttpServerResponse::StatusCode::Conflict);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

// ---------------------------------------------------------------- backup

namespace {

constexpr qint64 kBackupMax = 64 * 1024 * 1024;

// What a backup holds, by the name it has in the file: "settings" is
// reely.conf; the others are folders whose files (no deeper than a few
// levels) go in by their relative path.
struct BackupPlace { const char *name; QString path; bool folder; };

QList<BackupPlace> backupPlaces()
{
    const QString retro = QDir::home().filePath(QStringLiteral(".config/retroarch"));
    return {
        {"settings", QSettings().fileName(), false},
        {"saves", retro + QStringLiteral("/saves"), true},
        {"states", retro + QStringLiteral("/states"), true},
        {"boxart", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/boxart"), true},
        {"videos", VideoHub::storePath(), false},
        {"app-memory", QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/app-memory"), true},
    };
}

// "saves/Super Mario World.srm": a known place and a plain relative path.
bool backupNameOk(const QString &name, QString *place, QString *rest)
{
    const qsizetype slash = name.indexOf(QLatin1Char('/'));
    *place = slash < 0 ? name : name.left(slash);
    *rest = slash < 0 ? QString() : name.mid(slash + 1);
    if (name.size() > 300 || name.contains(QLatin1Char('\\')) || name.contains(QChar(0)))
        return false;
    for (const QString &part : rest->split(QLatin1Char('/'), Qt::KeepEmptyParts))
        if (!rest->isEmpty() && (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..")))
            return false;
    for (const BackupPlace &p : backupPlaces())
        if (*place == QLatin1String(p.name))
            return p.folder ? !rest->isEmpty() : rest->isEmpty();
    return false;
}

} // namespace

QHttpServerResponse WebServer::backup() const
{
    QSettings().sync();   // what's set is in the file
    QJsonObject files;
    qint64 total = 0;
    for (const BackupPlace &p : backupPlaces()) {
        auto add = [&](const QString &name, const QString &path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly) || f.size() > kBackupMax - total)
                return;
            const QByteArray data = f.readAll();
            total += data.size();
            files.insert(name, QString::fromLatin1(data.toBase64()));
        };
        if (!p.folder) {
            add(QString::fromLatin1(p.name), p.path);
            continue;
        }
        QDirIterator it(p.path, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            add(QString::fromLatin1(p.name) + QLatin1Char('/') + QDir(p.path).relativeFilePath(path), path);
        }
    }
    const QJsonObject out{
        {"reely-backup", 1},
        {"version", QStringLiteral(REEL_VERSION)},
        {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"files", files},
    };
    QHttpServerResponse response("application/json", QJsonDocument(out).toJson(QJsonDocument::Compact));
    QHttpHeaders headers = response.headers();
    headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::ContentDisposition,
                            QByteArray("attachment; filename=\"reely-backup-")
                                + QDate::currentDate().toString(Qt::ISODate).toLatin1() + "\".json\"");
    headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    response.setHeaders(std::move(headers));
    return response;
}

// POST /api/backup/restore  (the backup file as it was downloaded)
QHttpServerResponse WebServer::restoreBackup(const QHttpServerRequest &request)
{
    if (request.body().size() > kBackupMax * 4 / 3 + 65536)
        return jsonError("that file is too large to be a reely backup", QHttpServerResponse::StatusCode::PayloadTooLarge);
    QJsonParseError err;
    const QJsonObject doc = QJsonDocument::fromJson(request.body(), &err).object();
    if (err.error != QJsonParseError::NoError || doc.value(QStringLiteral("reely-backup")).toInt() != 1
        || !doc.value(QStringLiteral("files")).isObject())
        return jsonError("that isn't a reely backup", QHttpServerResponse::StatusCode::BadRequest);
    const QJsonObject files = doc.value(QStringLiteral("files")).toObject();
    if (!files.contains(QStringLiteral("settings")))
        return jsonError("that backup has no settings in it", QHttpServerResponse::StatusCode::BadRequest);
    // Everything checked first: a bad name changes nothing.
    QList<QPair<QString, QByteArray>> writes;
    for (auto it = files.begin(); it != files.end(); ++it) {
        QString place, rest;
        if (!backupNameOk(it.key(), &place, &rest) || !it.value().isString())
            return jsonError("that backup holds something reely doesn't restore", QHttpServerResponse::StatusCode::BadRequest);
        QString path;
        for (const BackupPlace &p : backupPlaces())
            if (place == QLatin1String(p.name))
                path = p.folder ? p.path + QLatin1Char('/') + rest : p.path;
        auto data = QByteArray::fromBase64Encoding(it.value().toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (!data)
            return jsonError("that backup is damaged", QHttpServerResponse::StatusCode::BadRequest);
        writes.append({path, *data});
    }
    for (const auto &[path, data] : writes) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
            return jsonError("couldn't write it all back (disk full?)", QHttpServerResponse::StatusCode::InternalServerError);
    }
    qInfo("reely: restored a backup (%lld files, made by reely %s)", qlonglong(writes.size()),
          qPrintable(doc.value(QStringLiteral("version")).toString()));
    // The settings file changed under this process: start again with it.
    QTimer::singleShot(800, this, [this] { emit restartRequested(); });
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"restarting", true}, {"files", int(writes.size())}});
}

QHttpServerResponse WebServer::powerStatus() const
{
    QJsonObject out = s_power ? QJsonObject::fromVariantMap(s_power->status()) : QJsonObject();
    out.insert(QStringLiteral("canShutDown"), s_updater && s_updater->supported());
    if (s_standby)
        out.insert(QStringLiteral("standby"), QJsonObject::fromVariantMap(s_standby->status()));
    return QHttpServerResponse(out);
}

// POST /api/power/shutdown                       now (what plays stops first)
// POST /api/power/sleep   {"minutes": 30} | {"minutes": 0} (off) | {"end": true}
// POST /api/power/idle    {"hours": 0 | 1 … 24}
// POST /api/power/standby                        now; only once it was tried on the TV
// POST /api/power/mode    {"standby": true}      what the two above do: standby, or shut down
// POST /api/power/stay                           stop the last minute's countdown
QHttpServerResponse WebServer::powerAction(const QString &action, const QHttpServerRequest &request) const
{
    if (action == QLatin1String("shutdown"))
        return updateAction(QStringLiteral("shutdown"));
    if (action == QLatin1String("standby")) {
        if (!s_standby || !s_standby->works() || !s_standby->sleep())
            return jsonError("not now: standby has to be tried on the TV first, or the box is busy with updates",
                             QHttpServerResponse::StatusCode::Conflict);
        return QHttpServerResponse(QJsonObject{{"ok", true}});
    }
    if (!s_power)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    if (action == QLatin1String("sleep")) {
        if (body.value(QStringLiteral("end")).toBool())
            s_power->setSleepAtEnd();
        else if (!body.value(QStringLiteral("minutes")).isDouble()
                 || !s_power->setSleepMinutes(body.value(QStringLiteral("minutes")).toInt()))
            return jsonError("expected {\"minutes\": 0 … 600} or {\"end\": true}",
                             QHttpServerResponse::StatusCode::BadRequest);
    } else if (action == QLatin1String("idle")) {
        if (!body.value(QStringLiteral("hours")).isDouble()
            || !s_power->setIdleHours(body.value(QStringLiteral("hours")).toInt()))
            return jsonError("expected {\"hours\": 0 … 24}", QHttpServerResponse::StatusCode::BadRequest);
    } else if (action == QLatin1String("mode")) {
        const QJsonValue to = body.value(QStringLiteral("standby"));
        if (!to.isBool() || !s_standby || (to.toBool() && !s_standby->works()))
            return jsonError("expected {\"standby\": true | false}, on a box where standby was tried",
                             QHttpServerResponse::StatusCode::BadRequest);
        s_standby->setOn(to.toBool());
    } else if (action == QLatin1String("stay")) {
        s_power->activity();
    } else {
        return jsonError("unknown action", QHttpServerResponse::StatusCode::NotFound);
    }
    return powerStatus();
}

namespace {
QFuture<QHttpServerResponse> ready(QHttpServerResponse response); // below
}

// GET  /api/sound                            {volume, muted, now, outputs, tvs, test, use}
// POST /api/sound/test   {"card": "PCH", "dev": 3}   a two-second tone there
// POST /api/sound/use    {"card": "PCH", "dev": 3}   the sound there for good (reely restarts)
// POST /api/sound/unmute                           reely's own volume back on
QHttpServerResponse WebServer::soundAction(const QString &action, const QHttpServerRequest &request) const
{
    if (!s_sound)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    const QString card = body.value(QStringLiteral("card")).toString();
    const int dev = body.value(QStringLiteral("dev")).toInt(-1);
    QString error;
    if (action.isEmpty())
        ;
    else if (action == QLatin1String("test"))
        error = s_sound->test(card, dev);
    else if (action == QLatin1String("use"))
        error = s_sound->use(card, dev);
    else if (action == QLatin1String("unmute"))
        s_sound->unmute();
    else
        return jsonError("unknown action", QHttpServerResponse::StatusCode::NotFound);
    if (!error.isEmpty())
        return QHttpServerResponse(QJsonObject{{"error", error}}, QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject::fromVariantMap(s_sound->status()));
}

// GET  /api/videos                                {apps: [{id, name, on}], channels, later}
// POST /api/videos/app       {"app", "on"}        its tile on the TV
// POST /api/videos/play      {"key"}              a video handed out before, on the TV
// POST /api/videos/later     {"key", "on"}
// POST /api/videos/unfollow  {"app", "id"}
// POST /api/videos/import    {"app", "channels": [{id, name}]}   {added, already, full, wrong} and the status
QHttpServerResponse WebServer::videosAction(const QString &action, const QHttpServerRequest &request) const
{
    if (!s_videos)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    const QString app = body.value(QStringLiteral("app")).toString();
    const QString key = body.value(QStringLiteral("key")).toString();
    const bool on = body.value(QStringLiteral("on")).toBool();
    bool ok = true;
    if (action.isEmpty())
        ;
    else if (action == QLatin1String("app"))
        ok = s_videos->setAppOn(app, on);
    else if (action == QLatin1String("play"))
        ok = s_videos->playOnTv(key);
    else if (action == QLatin1String("later") && !s_videos->known(key).isEmpty())
        s_videos->setLater(s_videos->known(key), on);
    else if (action == QLatin1String("unfollow"))
        s_videos->setFollowed(app, body.value(QStringLiteral("id")).toString(), {}, false);
    else if (action == QLatin1String("import")) {
        const QJsonArray list = body.value(QStringLiteral("channels")).toArray();
        if (list.isEmpty() || list.size() > 2000)
            return jsonError("send the channels as a list of {id, name}", QHttpServerResponse::StatusCode::BadRequest);
        QVariantMap out = s_videos->status();
        out.insert(QStringLiteral("imported"), s_videos->followMany(app, list.toVariantList()));
        return QHttpServerResponse(QJsonObject::fromVariantMap(out));
    } else
        ok = false;
    if (!ok)
        return jsonError("reely doesn't know that one: search again", QHttpServerResponse::StatusCode::NotFound);
    return QHttpServerResponse(QJsonObject::fromVariantMap(s_videos->status()));
}

// POST /api/videos/search  {"app", "text"}                 {videos: [...]}
// POST /api/videos/follow  {"app", "text": "@name" | address}  {name}
QFuture<QHttpServerResponse> WebServer::videosAsk(const QHttpServerRequest &request, bool follow)
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"),
                                         QHttpServerResponse::StatusCode::Unauthorized));
    if (!s_videos)
        return ready(jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable));
    const QJsonObject body = bodyObject(request);
    const QString app = body.value(QStringLiteral("app")).toString();
    const QString text = body.value(QStringLiteral("text")).toString().left(200);
    auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
    QFuture<QHttpServerResponse> future = promise->future();
    promise->start();
    auto answer = [promise](const QJsonObject &o, const QString &error) {
        promise->addResult(error.isEmpty()
            ? QHttpServerResponse(o)
            : QHttpServerResponse(QJsonObject{{"error", error}}, QHttpServerResponse::StatusCode::BadGateway));
        promise->finish();
    };
    if (follow)
        s_videos->followText(app, text, [answer](const QString &name, const QString &error) {
            answer({{"name", name}}, error);
        });
    else
        s_videos->webSearch(app, text, [answer](const QVariantList &videos, const QString &error) {
            answer({{"videos", QJsonArray::fromVariantList(videos)}}, error);
        });
    return future;
}

// GET  /api/voice                          {state: off | installing | on | failed, percent, error}
// POST /api/voice/switch {"on": true}       (fetches the speech software, about 50 MB)
// POST /api/voice/start  {"rate": 16000}    {id}: somebody holds the button
// POST /api/voice/sound  {"id", "sound"}    a piece of it: 16 bit, mono, base64, in order
// POST /api/voice/stop   {"id"}             {ok, heard, did, ms}: they let go
// POST /api/voice/drop   {"id"}             never mind
// POST /api/voice/room   {"rate": 16000}    {id}: hands-free. Sound comes all the time, until drop,
//                                           and each piece is answered with Voice::roomStatus
QFuture<QHttpServerResponse> WebServer::voiceAction(const QString &action, const QHttpServerRequest &request) const
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"), QHttpServerResponse::StatusCode::Unauthorized));
    if (!s_voice)
        return ready(jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable));
    const QJsonObject body = bodyObject(request);
    const int id = body.value(QStringLiteral("id")).toInt();
    if (action == QLatin1String("switch")) {
        s_voice->setOn(body.value(QStringLiteral("on")).toBool());
    } else if (action == QLatin1String("start") || action == QLatin1String("room")) {
        if (s_standby && s_standby->asleep())
            return ready(jsonError("the box is going to standby", QHttpServerResponse::StatusCode::Conflict));
        const double rate = body.value(QStringLiteral("rate")).toDouble(16000);
        const int now = action == QLatin1String("room") ? s_voice->room(rate) : s_voice->begin(rate);
        if (!now)
            return ready(jsonError("voice control isn't switched on", QHttpServerResponse::StatusCode::Conflict));
        return ready(QHttpServerResponse(QJsonObject{{"id", now}}));
    } else if (action == QLatin1String("sound")) {
        s_voice->sound(id, body.value(QStringLiteral("sound")).toString().toLatin1());
        return ready(QHttpServerResponse(s_voice->roomStatus(id)));
    } else if (action == QLatin1String("stop")) {
        auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
        QFuture<QHttpServerResponse> future = promise->future();
        promise->start();
        s_voice->finish(id, [promise](const QJsonObject &answer) {
            promise->addResult(QHttpServerResponse(answer));
            promise->finish();
        });
        return future;
    } else if (action == QLatin1String("drop")) {
        s_voice->drop(id);
    } else if (!action.isEmpty()) {
        return ready(jsonError("unknown action", QHttpServerResponse::StatusCode::NotFound));
    }
    return ready(QHttpServerResponse(s_voice->status()));
}

// GET /api/admin: {logins: [names], ssh: SSH is on this box, canAdd}
QHttpServerResponse WebServer::adminLogins(const QHttpServerRequest &) const
{
    QJsonArray logins;
    QFile passwd(qEnvironmentVariable("REEL_PASSWD", QStringLiteral("/etc/passwd")));
    if (passwd.open(QIODevice::ReadOnly))
        for (const QByteArray &line : passwd.readAll().split('\n')) {
            const QList<QByteArray> f = line.split(':');
            bool ok = false;
            const int uid = f.value(2).toInt(&ok);
            if (f.size() >= 7 && ok && uid >= 1000 && uid < 60000 && f.first() != "reely"
                && !f.at(6).endsWith("nologin") && !f.at(6).endsWith("false"))
                logins.append(QString::fromUtf8(f.first()));
        }
    return QHttpServerResponse(QJsonObject{
        {"logins", logins},
        {"ssh", QFile::exists(qEnvironmentVariable("REEL_SSHD", QStringLiteral("/usr/sbin/sshd")))},
        {"canAdd", s_updater && s_updater->supported()},
    });
}

// POST /api/admin {"name", "password", "key", "webPassword"}: a login that can use sudo,
// for SSH, made by the root helper (which checks everything again). The
// answer waits for the helper (a few seconds).
QFuture<QHttpServerResponse> WebServer::addAdmin(const QHttpServerRequest &request)
{
    // More than being signed in: a remembered phone has to give the web
    // page's password as well (webPassword). 403, not 401: signing in again
    // wouldn't help.
    const bool withPassword = basicAuthOk(request);
    if (!withPassword && !m_phones.contains(bearerHash(request)))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"), QHttpServerResponse::StatusCode::Unauthorized));
    if (!withPassword && bodyObject(request).value(QStringLiteral("webPassword")).toString() != m_password)
        return ready(jsonError("that isn't this web page's password (the one you sign in here with; reely, unless you changed it)",
                               QHttpServerResponse::StatusCode::Forbidden));
    if (!s_updater || !s_updater->supported())
        return ready(jsonError("this box can't add logins from here (no updater helper)",
                               QHttpServerResponse::StatusCode::ServiceUnavailable));
    const QJsonObject body = bodyObject(request);
    static const QRegularExpression name(QStringLiteral("[a-z][a-z0-9_-]{0,31}"));
    const QString user = body.value(QStringLiteral("name")).toString();
    const QString password = body.value(QStringLiteral("password")).toString();
    const QString key = body.value(QStringLiteral("key")).toString().trimmed();
    if (!name.match(user).hasMatch() || name.match(user).capturedLength() != user.size())
        return ready(jsonError("the name: lower-case letters, digits, - and _, starting with a letter",
                               QHttpServerResponse::StatusCode::BadRequest));
    if (password.isEmpty() && key.isEmpty())
        return ready(jsonError("give a password, an SSH key, or both", QHttpServerResponse::StatusCode::BadRequest));
    if (!password.isEmpty() && password.size() < 6)
        return ready(jsonError("the password needs 6 characters or more", QHttpServerResponse::StatusCode::BadRequest));
    const QString id = s_updater->ask(QStringLiteral("admin"),
                                      QJsonObject{{"name", user}, {"password", password}, {"key", key}});
    if (id.isEmpty())
        return ready(jsonError("the box is busy with updates; try again in a moment",
                               QHttpServerResponse::StatusCode::Conflict));
    auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
    QFuture<QHttpServerResponse> future = promise->future();
    promise->start();
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(s_updater, &Updater::answered, this,
                          [promise, connection, id](const QString &answered, bool ok, const QString &message) {
        if (answered != id)
            return;
        QObject::disconnect(*connection);
        promise->addResult(QHttpServerResponse(QJsonObject{{"ok", ok}, {ok ? "message" : "error", message}},
                                               ok ? QHttpServerResponse::StatusCode::Ok
                                                  : QHttpServerResponse::StatusCode::BadRequest));
        promise->finish();
    });
    return future;
}

// GET  /api/screensaver                       {sets, clips, freeBytes}
// POST /api/screensaver/get         {"groups": ["cities", …], "each": 5}  Apple's aerials (each 0 = all)
// POST /api/screensaver/refresh                 read Apple's list again
// POST /api/screensaver/cancel                  stop (it carries on next time)
// POST /api/screensaver/remove-set  {"set": "apple" [, "groups": […]] | "nasa-earth"}
// POST /api/screensaver/remove      {"file": name}
QHttpServerResponse WebServer::screensaverAction(const QString &action, const QHttpServerRequest &request) const
{
    if (!s_screensaver)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    QString error;
    if (action.isEmpty())
        ;
    else if (action == QLatin1String("get"))
        error = s_screensaver->getAerials(body.value(QStringLiteral("groups")).toVariant().toStringList(),
                                          qBound(0, body.value(QStringLiteral("each")).toInt(), 1000));
    else if (action == QLatin1String("refresh"))
        s_screensaver->refreshCatalogue(true);
    else if (action == QLatin1String("cancel"))
        s_screensaver->cancel();
    else if (action == QLatin1String("remove-set"))
        error = s_screensaver->removeSet(body.value(QStringLiteral("set")).toString(),
                                         body.value(QStringLiteral("groups")).toVariant().toStringList());
    else if (action == QLatin1String("remove"))
        error = s_screensaver->remove(body.value(QStringLiteral("file")).toString());
    else
        return jsonError("unknown action", QHttpServerResponse::StatusCode::NotFound);
    if (!error.isEmpty())
        return QHttpServerResponse(QJsonObject{{"error", error}}, QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject::fromVariantMap(s_screensaver->status()));
}

// POST /api/screensaver-upload?file=NAME&offset=N[&total=BYTES]   a piece
// POST /api/screensaver-upload?file=NAME&done=1                     finish
// Pieces of at most 16 MB, in order; {"have": bytes} says how far it got.
QHttpServerResponse WebServer::screensaverUpload(const QHttpServerRequest &request) const
{
    if (!s_screensaver)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QUrlQuery q = request.query();
    const QString file = q.queryItemValue(QStringLiteral("file"), QUrl::FullyDecoded);
    if (q.queryItemValue(QStringLiteral("done")) == QLatin1String("1")) {
        QString saved;
        const QString error = s_screensaver->uploadDone(file, &saved);
        if (!error.isEmpty())
            return QHttpServerResponse(QJsonObject{{"error", error}}, QHttpServerResponse::StatusCode::BadRequest);
        return QHttpServerResponse(QJsonObject{{"ok", true}, {"file", saved}});
    }
    bool okOffset = false;
    const qint64 offset = q.queryItemValue(QStringLiteral("offset")).toLongLong(&okOffset);
    const qint64 total = q.queryItemValue(QStringLiteral("total")).toLongLong();
    if (!okOffset || offset < 0)
        return jsonError("expected ?file=…&offset=…", QHttpServerResponse::StatusCode::BadRequest);
    if (request.body().size() > ScreensaverClips::kPieceMax)
        return jsonError("piece too large (16 MB at most)", QHttpServerResponse::StatusCode::PayloadTooLarge);
    qint64 have = 0;
    const QString error = s_screensaver->uploadPiece(file, offset, total, request.body(), &have);
    if (!error.isEmpty())
        return QHttpServerResponse(QJsonObject{{"error", error}, {"have", have}},
                                   have != offset ? QHttpServerResponse::StatusCode::Conflict
                                                  : QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"have", have}});
}

QHttpServerResponse WebServer::remoteKey(const QHttpServerRequest &request) const
{
    if (!s_remote)
        return jsonError("the remote isn't available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    const int count = body.value(QStringLiteral("count")).toInt(1);
    // The search key on the phone's keyboard while the TV's search page is
    // up: typing is done, on to the results. (As a plain Enter it pressed
    // whatever letter was highlighted on the TV.)
    if (body.value(QStringLiteral("key")).toString() == QLatin1String("enter"))
        for (QObject *search : {static_cast<QObject *>(s_jellyfin), static_cast<QObject *>(s_videos), s_music.data(), s_weather.data(),
                                static_cast<QObject *>(s_finder)})
            if (search && search->property("searchOpen").toBool()) {
                QMetaObject::invokeMethod(search, "searchSubmitted");
                return QHttpServerResponse(QJsonObject{{"ok", true}});
            }
    if (!s_remote->press(body.value(QStringLiteral("key")).toString(), count))
        return jsonError("unknown key", QHttpServerResponse::StatusCode::BadRequest);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::remoteText(const QHttpServerRequest &request) const
{
    if (!s_remote)
        return jsonError("the remote isn't available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QString text = bodyObject(request).value(QStringLiteral("text")).toString();
    if (text.isEmpty() || text.size() > 200)
        return jsonError("expected {\"text\": \"...\"} of 1 to 200 characters",
                         QHttpServerResponse::StatusCode::BadRequest);
    s_remote->type(text);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::remoteState() const
{
    const AudioLevel *level = AudioLevel::instance();
    QJsonObject state{{"volume", level->volume()}, {"muted", level->muted()}};
    const QObject *player = NowPlaying::player();
    if (player && player->property("active").toBool()) {
        auto tracks = [](const QVariantList &list) {
            QJsonArray out;
            for (const QVariant &v : list) {
                const QVariantMap t = v.toMap();
                out.append(QJsonObject{{"id", t.value("id").toInt()}, {"label", t.value("label").toString()},
                                       {"detail", t.value("detail").toString()},
                                       {"selected", t.value("selected").toBool()}});
            }
            return out;
        };
        const QString art = player->property("artwork").toString();
        fetchArtwork(art);
        state[QStringLiteral("playing")] = QJsonObject{
            {"title", player->property("title").toString()},
            {"position", player->property("position").toDouble()},
            {"duration", player->property("duration").toDouble()},
            {"paused", player->property("paused").toBool()},
            {"music", player->property("isMusic").toBool()},   // songs: previous and next
            {"canWatch", !player->property("itemId").toString().isEmpty()},     // here instead (POST /api/watch)
            {"webPage", player->property("webPage").toString()},                 // or on YouTube
            // A key for the picture (/api/remote/artwork): changes with it.
            {"artwork", art.isEmpty() ? QString()
                                      : QString::fromLatin1(QCryptographicHash::hash(art.toUtf8(), QCryptographicHash::Sha1).toHex().left(12))},
            {"audio", tracks(player->property("audioTracks").toList())},
            {"subtitles", tracks(player->property("subtitleTracks").toList())},
        };
    } else {
        state[QStringLiteral("playing")] = QJsonValue::Null;
    }
    // The TV's search page is open: the phone offers its keyboard, and what
    // the TV found so far (tap one to open it there).
    if (s_jellyfin && s_jellyfin->property("searchActive").toBool()) {
        QVariantList results;
        QMetaObject::invokeMethod(s_jellyfin, "searchSummary", Q_RETURN_ARG(QVariantList, results));
        state[QStringLiteral("search")] = QJsonObject{
            {"text", s_jellyfin->property("searchText").toString()},
            {"searching", s_jellyfin->property("searching").toBool()},
            {"results", QJsonArray::fromVariantList(results)}};
    } else if (s_videos && s_videos->property("searchActive").toBool()) {
        // A video app's search page: the phone's keyboard types there too.
        state[QStringLiteral("search")] = QJsonObject{
            {"text", s_videos->searchText()}, {"searching", s_videos->searching()}, {"results", QJsonArray()}};
    } else if (const QObject *page = s_music && s_music->property("searchActive").toBool() ? s_music.data()
                                     : s_weather && s_weather->property("searchActive").toBool() ? s_weather.data() : nullptr) {
        state[QStringLiteral("search")] = QJsonObject{
            {"text", page->property("searchText").toString()}, {"searching", false}, {"results", QJsonArray()}};
    } else if (s_finder && s_finder->property("searchActive").toBool()) {
        state[QStringLiteral("search")] = QJsonObject{
            {"text", s_finder->searchText()}, {"searching", s_finder->searching()}, {"results", QJsonArray()}};
    } else {
        state[QStringLiteral("search")] = QJsonValue::Null;
    }
    // A game on the TV: what, and who plays (the phone's "Play along").
    const QJsonObject game = m_pads ? m_pads->gameState() : QJsonObject();
    state[QStringLiteral("game")] = game.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(game);
    // The last minute before switching off: the app offers "Stay on".
    if (s_power && s_power->warning())
        state.insert(QStringLiteral("power"), QJsonObject{{"warningSeconds", s_power->warningSeconds()},
                                                           {"warningReason", s_power->warningReason()},
                                                           {"standby", s_standby && s_standby->on()}});
    return QHttpServerResponse(state);
}

QVariantMap WebServer::shelfApp(const QString &key)
{
    if (s_shelf)
        for (const QVariant &a : s_shelf->property("apps").toList())
            if (a.toMap().value(QStringLiteral("key")).toString() == key)
                return a.toMap();
    return {};
}

QHttpServerResponse WebServer::remoteApps() const
{
    return QHttpServerResponse(QJsonObject{{"apps", s_shelf ? QJsonArray::fromVariantList(s_shelf->property("apps").toList()) : QJsonArray()}});
}

QHttpServerResponse WebServer::allApps() const
{
    if (!s_shelf)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    return QHttpServerResponse(QJsonObject{{"apps", QJsonArray::fromVariantList(s_shelf->property("all").toList())}});
}

// {"key", "on"}: onto the home screen or off it. {"key", "erase": true}: off
// it, with everything it keeps (those with "kept"). {"key", "allow": true}: yes
// to an update that connects to more websites. {"order": [keys]}: their order.
QHttpServerResponse WebServer::changeApps(const QHttpServerRequest &request) const
{
    if (!s_shelf)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    if (body.value(QStringLiteral("order")).isArray()) {
        QStringList keys;
        for (const QJsonValue &v : body.value(QStringLiteral("order")).toArray())
            keys << v.toString();
        QMetaObject::invokeMethod(s_shelf, "setOrder", Q_ARG(QStringList, keys.mid(0, 200)));
        return allApps();
    }
    if (body.value(QStringLiteral("erase")).toBool()) {
        bool gone = false;
        QMetaObject::invokeMethod(s_shelf, "erase", Q_RETURN_ARG(bool, gone), Q_ARG(QString, body.value(QStringLiteral("key")).toString()));
        return gone ? allApps() : jsonError("that one can't be removed completely", QHttpServerResponse::StatusCode::NotFound);
    }
    if (body.value(QStringLiteral("allow")).toBool()) {
        bool fine = false;
        QMetaObject::invokeMethod(s_shelf, "allow", Q_RETURN_ARG(bool, fine), Q_ARG(QString, body.value(QStringLiteral("key")).toString()));
        return fine ? allApps() : jsonError("there's no update waiting for that app", QHttpServerResponse::StatusCode::NotFound);
    }
    if (!body.value(QStringLiteral("on")).isBool())
        return jsonError("expected {\"key\", \"on\"} or {\"order\": [...]}", QHttpServerResponse::StatusCode::BadRequest);
    bool ok = false;
    QMetaObject::invokeMethod(s_shelf, "setOn", Q_RETURN_ARG(bool, ok), Q_ARG(QString, body.value(QStringLiteral("key")).toString()),
                              Q_ARG(bool, body.value(QStringLiteral("on")).toBool()));
    return ok ? allApps() : jsonError("there's no such app", QHttpServerResponse::StatusCode::NotFound);
}

// {"key": "youtube"}: as if OK was pressed on that tile. What plays stops.
QHttpServerResponse WebServer::openApp(const QHttpServerRequest &request) const
{
    const QVariantMap app = shelfApp(bodyObject(request).value(QStringLiteral("key")).toString());
    if (app.isEmpty())
        return jsonError("there's no such app on the TV", QHttpServerResponse::StatusCode::NotFound);
    if (!app.value(QStringLiteral("enabled")).toBool())
        return jsonError(app.value(QStringLiteral("sub")).toString().toUtf8().constData(), QHttpServerResponse::StatusCode::Conflict);
    if (m_pads && !m_pads->gameState().isEmpty())
        return jsonError("a game is on: leave it first", QHttpServerResponse::StatusCode::Conflict);
    QMetaObject::invokeMethod(s_shelf, "openRequested", Q_ARG(QString, app.value(QStringLiteral("key")).toString()));
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

// The tile's picture, at the size a phone shows it.
QHttpServerResponse WebServer::appIcon(const QString &key) const
{
    static QHash<QString, QByteArray> kept;
    bool known = !shelfApp(key).isEmpty();
    QString file = QStringLiteral(":/qt/qml/Reely/icons/wide/%1.png").arg(key);
    for (const QVariant &a : s_shelf ? s_shelf->property("all").toList() : QVariantList())   // removed ones too
        if (a.toMap().value(QStringLiteral("key")).toString() == key) {
            known = true;
            if (const QUrl own(a.toMap().value(QStringLiteral("icon")).toString()); !own.isEmpty())     // from outside reely
                file = own.isLocalFile() ? own.toLocalFile() : QLatin1Char(':') + own.path();
        }
    if (!known)
        return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
    QByteArray &png = kept[file];
    if (png.isEmpty()) {
        const QImage tile(file);
        if (tile.isNull())
            return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
        QBuffer out(&png);
        out.open(QIODevice::WriteOnly);
        tile.scaledToWidth(416, Qt::SmoothTransformation).save(&out, "PNG");
    }
    QHttpServerResponse response("image/png", png);
    QHttpHeaders headers = response.headers();
    headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::CacheControl, "private, max-age=86400");
    response.setHeaders(std::move(headers));
    return response;
}

QHttpServerResponse WebServer::remoteVolume(const QHttpServerRequest &request) const
{
    const QJsonObject body = bodyObject(request);
    AudioLevel *level = AudioLevel::instance();
    const QJsonValue volume = body.value(QStringLiteral("volume"));
    const QJsonValue delta = body.value(QStringLiteral("delta"));
    const QJsonValue muted = body.value(QStringLiteral("muted"));
    if (!volume.isDouble() && !delta.isDouble() && !muted.isBool())
        return jsonError("expected {\"volume\": 0-100} or {\"delta\": n} or {\"muted\": true/false}",
                         QHttpServerResponse::StatusCode::BadRequest);
    if (volume.isDouble())
        level->setVolume(qRound(volume.toDouble()));
    else if (delta.isDouble())
        level->step(qBound(-100, qRound(delta.toDouble()), 100));
    if (muted.isBool())
        level->setMuted(muted.toBool());
    return remoteState();
}

// {"action": "pause" | "play" | "toggle" | "stop"}, for music also "next" | "previous"
// {"action": "seek", "delta": seconds} or {"action": "seek", "position": seconds}
// {"action": "audio" | "subtitles", "id": n}   (subtitles 0 = off)
// Watching in a browser. Starting takes a sign-in; the rest goes by the
// session's id (see WebWatch).
void WebServer::addWatchRoutes()
{
    using Request = QHttpServerRequest;
    m_watch = new WebWatch(this);
    connect(m_watch, &WebWatch::used, this, [] { if (s_power) s_power->activity(); });
    m_server->route(QStringLiteral("/api/watch"), Request::Method::Post, [this](const Request &r) { return startWatching(r); });
    m_server->route(QStringLiteral("/watch/hls.js"), Request::Method::Get, [] {
        QFile f(QStringLiteral(":/web/hls.js"));
        if (!f.open(QIODevice::ReadOnly))
            return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
        QHttpServerResponse r("text/javascript; charset=utf-8", f.readAll());
        QHttpHeaders h = r.headers();
        h.append(QHttpHeaders::WellKnownHeader::CacheControl, "max-age=86400");
        r.setHeaders(std::move(h));
        return r;
    });
    m_server->route(QStringLiteral("/watch/<arg>"), Request::Method::Get, [this](const QString &id) { return m_watch->page(id); });
    m_server->route(QStringLiteral("/w/<arg>/info"), Request::Method::Get, [this](const QString &id) { return m_watch->info(s_library, id); });
    m_server->route(QStringLiteral("/w/<arg>/index.m3u8"), Request::Method::Get, [this](const QString &id) { return m_watch->playlist(id); });
    m_server->route(QStringLiteral("/w/<arg>/p/<arg>"), Request::Method::Get,
                    [this](const QString &id, const QString &key) { return m_watch->piece(id, key); });
    m_server->route(QStringLiteral("/w/<arg>/subtitles/<arg>"), Request::Method::Get,
                    [this](const QString &id, int n) { return m_watch->subtitles(id, n); });
    m_server->route(QStringLiteral("/w/<arg>/<arg>"), Request::Method::Post,
                    [this](const QString &id, const QString &action, const Request &r) {
                        if (!s_library)
                            return ready(QHttpServerResponse(QHttpServerResponse::StatusCode::ServiceUnavailable));
                        if (action == QLatin1String("tv") && m_pads && !m_pads->gameState().isEmpty())
                            return ready(jsonError("a game is on: leave it first", QHttpServerResponse::StatusCode::Conflict));
                        return m_watch->act(s_library, id, action, bodyObject(r));
                    });
}

// POST /api/watch {"id", "position"?}: {session, url}
//      {"takeOver": true}: what the TV plays, from this second on; the TV stops.
QFuture<QHttpServerResponse> WebServer::startWatching(const QHttpServerRequest &request)
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"), QHttpServerResponse::StatusCode::Unauthorized));
    QJsonObject wish = bodyObject(request);
    if (wish.value(QStringLiteral("takeOver")).toBool()) {
        const QObject *player = NowPlaying::player();
        const QString id = player && player->property("active").toBool() ? player->property("itemId").toString() : QString();
        if (id.isEmpty())
            return ready(jsonError("the TV isn't playing a film or show now", QHttpServerResponse::StatusCode::Conflict));
        wish = {{"id", id}, {"position", player->property("position").toDouble()}};
        if (s_remote)
            s_remote->press(QStringLiteral("stop"));       // it keeps its place, as always
    }
    return m_watch->start(s_library, wish);
}

QHttpServerResponse WebServer::remotePlayer(const QHttpServerRequest &request) const
{
    QObject *player = NowPlaying::player();
    if (!player || !player->property("active").toBool())
        return jsonError("nothing is playing", QHttpServerResponse::StatusCode::Conflict);
    const QJsonObject body = bodyObject(request);
    const QString action = body.value(QStringLiteral("action")).toString();
    if (action == QLatin1String("pause") || action == QLatin1String("play")) {
        QMetaObject::invokeMethod(player, "setPaused", Q_ARG(bool, action == QLatin1String("pause")));
    } else if (action == QLatin1String("toggle")) {
        QMetaObject::invokeMethod(player, "togglePause");
    } else if (player->property("isMusic").toBool()
               && (action == QLatin1String("next") || action == QLatin1String("previous") || action == QLatin1String("stop"))) {
        QMetaObject::invokeMethod(player, action.toLatin1().constData());
    } else if (action == QLatin1String("stop")) {
        // As the remote's Stop: the player closes and reports where it was.
        if (!s_remote || !s_remote->press(QStringLiteral("stop")))
            return jsonError("can't stop now", QHttpServerResponse::StatusCode::ServiceUnavailable);
    } else if (action == QLatin1String("seek")) {
        const QJsonValue delta = body.value(QStringLiteral("delta"));
        const QJsonValue position = body.value(QStringLiteral("position"));
        if (delta.isDouble())
            QMetaObject::invokeMethod(player, "seek", Q_ARG(double, qBound(-86400.0, delta.toDouble(), 86400.0)));
        else if (position.isDouble())
            QMetaObject::invokeMethod(player, "seekTo",
                                      Q_ARG(double, qBound(0.0, position.toDouble(), player->property("duration").toDouble())));
        else
            return jsonError("expected {\"action\": \"seek\", \"delta\" or \"position\": seconds}",
                             QHttpServerResponse::StatusCode::BadRequest);
    } else if (action == QLatin1String("audio") || action == QLatin1String("subtitles")) {
        const int id = body.value(QStringLiteral("id")).toInt(-1);
        const QVariantList list = player->property(action == QLatin1String("audio") ? "audioTracks" : "subtitleTracks").toList();
        const bool known = std::any_of(list.cbegin(), list.cend(),
                                       [id](const QVariant &v) { return v.toMap().value("id").toInt() == id; });
        if (!known && !(action == QLatin1String("subtitles") && id == 0))
            return jsonError("no such track", QHttpServerResponse::StatusCode::BadRequest);
        QMetaObject::invokeMethod(player, action == QLatin1String("audio") ? "pickAudioTrack" : "pickSubtitleTrack",
                                  Q_ARG(int, id));
    } else {
        return jsonError("unknown action", QHttpServerResponse::StatusCode::BadRequest);
    }
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

void WebServer::fetchArtwork(const QString &url) const
{
    if (url == m_artUrl)
        return;
    m_artUrl = url;
    m_art.clear();
    m_artType.clear();
    // A cover the music player looked up and kept.
    static const QString covers = QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                                                      + QStringLiteral("/reely/covers/")).toString();
    if (url.startsWith(covers) && !url.contains(QLatin1String(".."))) {
        QFile f(QUrl(url).toLocalFile());
        if (f.size() <= 4 * 1024 * 1024 && f.open(QIODevice::ReadOnly)) {
            m_art = f.readAll();
            m_artType = m_art.startsWith("\x89PNG") ? "image/png" : "image/jpeg";
        }
        return;
    }
    if (url.isEmpty() || !(url.startsWith(QLatin1String("http://")) || url.startsWith(QLatin1String("https://"))))
        return;
    if (!m_net)
        m_net = new QNetworkAccessManager(const_cast<WebServer *>(this));
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        // Pictures only, and not huge; a later picture wins.
        const QByteArray type = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
        if (url != m_artUrl || reply->error() != QNetworkReply::NoError || !type.startsWith("image/"))
            return;
        const QByteArray body = reply->read(4 * 1024 * 1024 + 1);
        if (body.size() > 4 * 1024 * 1024)
            return;
        m_art = body;
        m_artType = type;
    });
}

QHttpServerResponse WebServer::remoteArtwork()
{
    if (m_art.isEmpty())
        return QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound);
    QHttpServerResponse response(m_artType, m_art);
    QHttpHeaders headers = response.headers();
    headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::CacheControl, "private, max-age=86400");
    response.setHeaders(std::move(headers));
    return response;
}

// ---------------------------------------------------------------- library

namespace {
QFuture<QHttpServerResponse> ready(QHttpServerResponse response)
{
    QPromise<QHttpServerResponse> promise;
    QFuture<QHttpServerResponse> future = promise.future();
    promise.start();
    promise.addResult(std::move(response));
    promise.finish();
    return future;
}
} // namespace

QFuture<QHttpServerResponse> WebServer::libraryCall(const QHttpServerRequest &request, LibraryCall call)
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"),
                                         QHttpServerResponse::StatusCode::Unauthorized));
    if (!s_library)
        return ready(jsonError("the library isn't available", QHttpServerResponse::StatusCode::ServiceUnavailable));
    if (!s_library->available())
        return ready(jsonError("reely isn't signed in to a media server yet: sign in on the TV first",
                               QHttpServerResponse::StatusCode::Conflict));
    auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
    QFuture<QHttpServerResponse> future = promise->future();
    promise->start();
    auto done = std::make_shared<bool>(false);
    auto reply = [promise, done](int status, QJsonObject body) {
        if (*done)
            return;   // answered already (or timed out)
        *done = true;
        promise->addResult(QHttpServerResponse(body, QHttpServerResponse::StatusCode(status)));
        promise->finish();
    };
    // A server that never answers mustn't keep the phone waiting.
    QTimer::singleShot(20000, this, [reply] {
        reply(504, QJsonObject{{"ok", false}, {"error", "the media server didn't answer"}});
    });
    call(reply);
    return future;
}

QFuture<QHttpServerResponse> WebServer::pictureByKey(const QHttpServerRequest &request, const QString &key, const QString &url)
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QHttpServerResponse::StatusCode::Unauthorized));
    auto picture = [](const Picture &p) {
        QHttpServerResponse response(p.type, p.data);
        QHttpHeaders headers = response.headers();
        headers.replaceOrAppend(QHttpHeaders::WellKnownHeader::CacheControl, "private, max-age=604800");
        response.setHeaders(std::move(headers));
        return response;
    };
    if (const Picture *p = m_pictures.object(key))
        return ready(picture(*p));
    // Only pictures that were listed: never an address a phone made up.
    if (url.isEmpty())
        return ready(QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound));
    // On the box itself: a game's box, a cover that was looked up.
    if (const QUrl local(url); local.isLocalFile()) {
        QFile file(local.toLocalFile());
        const QByteArray type = QMimeDatabase().mimeTypeForFile(file.fileName()).name().toLatin1();
        if (!type.startsWith("image/") || file.size() > 4 * 1024 * 1024 || !file.open(QIODevice::ReadOnly))
            return ready(QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound));
        return ready(picture({type, file.readAll()}));
    }
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net->get(req);
    auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
    QFuture<QHttpServerResponse> future = promise->future();
    promise->start();
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, promise, picture] {
        reply->deleteLater();
        const QByteArray type = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
        const QByteArray body = reply->read(4 * 1024 * 1024 + 1);
        if (reply->error() != QNetworkReply::NoError || !type.startsWith("image/") || body.size() > 4 * 1024 * 1024) {
            promise->addResult(QHttpServerResponse(QHttpServerResponse::StatusCode::NotFound));
        } else {
            auto *p = new Picture{type, body};
            promise->addResult(picture(*p));
            m_pictures.insert(key, p, std::max<qsizetype>(1, body.size() / 1024));
        }
        promise->finish();
    });
    return future;
}

// GET /api/search/in/<app>?q=moon: {items: [{id, title, sub, shape, pic}],
// summary, more} (error: that app couldn't say).
QFuture<QHttpServerResponse> WebServer::findIn(const QHttpServerRequest &request, const QString &app)
{
    if (!(basicAuthOk(request) || m_phones.contains(bearerHash(request))))
        return ready(QHttpServerResponse(QStringLiteral("Sign in required"),
                                         QHttpServerResponse::StatusCode::Unauthorized));
    const QString text = request.query().queryItemValue(QStringLiteral("q"), QUrl::FullyDecoded).trimmed().left(100);
    auto promise = std::make_shared<QPromise<QHttpServerResponse>>();
    QFuture<QHttpServerResponse> future = promise->future();
    promise->start();
    auto done = std::make_shared<bool>(false);
    auto reply = [promise, done](const QJsonObject &body) {
        if (std::exchange(*done, true))
            return;
        promise->addResult(QHttpServerResponse(body));
        promise->finish();
    };
    if (!s_finder || !s_finder->ask(app, text, reply))
        return ready(jsonError("there's no such app on the TV", QHttpServerResponse::StatusCode::NotFound));
    QTimer::singleShot(30000, this, [reply] {
        reply(QJsonObject{{"items", QJsonArray()}, {"summary", QString()}, {"error", "It didn't answer."}});
    });
    return future;
}

// POST /api/search/open  {"id"}: on the TV, as if OK was pressed on it there.
// POST /api/search/all   {"app", "text"}: that app's own search page.
QHttpServerResponse WebServer::findAction(const QHttpServerRequest &request, bool all) const
{
    if (!s_finder)
        return jsonError("not available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    if (m_pads && !m_pads->gameState().isEmpty())
        return jsonError("a game is on: leave it first", QHttpServerResponse::StatusCode::Conflict);
    const QJsonObject body = bodyObject(request);
    const auto field = [&body](const char *name) { return body.value(QLatin1String(name)).toString().left(200); };
    if (!(all ? s_finder->openAll(field("app"), field("text")) : s_finder->openOnTv(field("id"))))
        return jsonError("reely doesn't know that one: search again", QHttpServerResponse::StatusCode::NotFound);
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

// POST /api/library/play      {"id", "fromStart": bool}
// POST /api/library/played    {"id", "played": bool}
// POST /api/library/favorite  {"id", "favorite": bool}
QFuture<QHttpServerResponse> WebServer::libraryAction(const QHttpServerRequest &request, const QString &action)
{
    const QJsonObject body = bodyObject(request);
    const QString id = body.value(QStringLiteral("id")).toString();
    return libraryCall(request, [action, body, id](auto reply) {
        if (id.isEmpty() || id.size() > 200) {
            reply(400, QJsonObject{{"ok", false}, {"error", "expected {\"id\": ...}"}});
            return;
        }
        bool ok = false;
        if (action == QLatin1String("play"))
            ok = s_library->play(id, body.value(QStringLiteral("fromStart")).toBool());
        else if (action == QLatin1String("played"))
            ok = s_library->setPlayed(id, body.value(QStringLiteral("played")).toBool(true));
        else if (action == QLatin1String("favorite"))
            ok = s_library->setFavorite(id, body.value(QStringLiteral("favorite")).toBool(true));
        else {
            reply(404, QJsonObject{{"ok", false}, {"error", "unknown action"}});
            return;
        }
        if (ok)
            reply(200, QJsonObject{{"ok", true}});
        else
            reply(404, QJsonObject{{"ok", false}, {"error", "unknown item: open it in the app first"}});
    });
}

namespace {
// For Wake-on-LAN: the network card the box reaches the network with (the
// default route's), its MAC address, and its network's broadcast address.
// {} when unknown. "wired": false for Wi-Fi, which rarely wakes a box.
QJsonObject wakeInfo()
{
    QFile routes(QStringLiteral("/proc/net/route"));
    QString iface;
    if (routes.open(QIODevice::ReadOnly)) {
        routes.readLine();   // the header
        while (!routes.atEnd()) {
            const QList<QByteArray> f = routes.readLine().simplified().split(' ');
            if (f.size() > 2 && f.at(1) == "00000000") {   // destination 0.0.0.0: the default route
                iface = QString::fromLatin1(f.at(0));
                break;
            }
        }
    }
    const QNetworkInterface nic = QNetworkInterface::interfaceFromName(iface);
    const QString mac = nic.hardwareAddress().toLower();
    if (!nic.isValid() || mac.size() != 17 || mac == QLatin1String("00:00:00:00:00:00"))
        return {};
    QString broadcast;
    for (const QNetworkAddressEntry &e : nic.addressEntries())
        if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.broadcast().isNull())
            broadcast = e.broadcast().toString();
    return {{"mac", mac}, {"broadcast", broadcast},
            {"wired", !QFileInfo::exists(QStringLiteral("/sys/class/net/%1/wireless").arg(iface))}};
}
} // namespace

QHttpServerResponse WebServer::info() const
{
    // Nothing secret: what a box on the network says about itself (its MAC
    // address is on the network anyway; the app needs it to switch it on).
    QJsonObject out{
        {"app", "reely"}, {"version", QCoreApplication::applicationVersion()}, {"api", 1},
        {"name", QSysInfo::machineHostName()}};
    if (const QJsonObject wake = wakeInfo(); !wake.isEmpty())
        out.insert(QStringLiteral("wake"), wake);
    return QHttpServerResponse(out);
}

QString WebServer::newPairingCode()
{
    // 8 characters a camera or a person reads without mix-ups.
    static const char chars[] = "abcdefghjkmnpqrstuvwxyz23456789";
    QString code;
    for (int i = 0; i < 8; ++i)
        code += QLatin1Char(chars[QRandomGenerator::system()->bounded(int(sizeof chars) - 1)]);
    s_pairCode = code;
    s_pairUntil = QDateTime::currentSecsSinceEpoch() + 10 * 60;
    s_pairMisses = 0;
    return code;
}

void WebServer::dropPairingCode()
{
    s_pairCode.clear();
    s_pairUntil = 0;
}

QHttpServerResponse WebServer::pairPhone(const QHttpServerRequest &request)
{
    // A new phone: with the password, or with the pairing code the TV shows
    // ("Connect a phone"). A phone's token can't make another.
    const QString code = bodyObject(request).value(QStringLiteral("code")).toString();
    bool allowed = basicAuthOk(request);
    if (!allowed && !code.isEmpty()) {
        const bool valid = !s_pairCode.isEmpty() && QDateTime::currentSecsSinceEpoch() < s_pairUntil
                           && s_pairMisses < 10;
        if (valid && code == s_pairCode) {
            allowed = true;
        } else if (valid && ++s_pairMisses >= 10) {
            qWarning("reely: 10 wrong pairing codes: the code on the TV is void now");
            dropPairingCode();
        }
    }
    if (!allowed)
        return QHttpServerResponse(QStringLiteral("Sign in required"),
                                   QHttpServerResponse::StatusCode::Unauthorized);
    if (m_phones.size() >= kMaxPhones)
        return jsonError("too many phones remembered; forget one first (or remove [phones] from reely.conf)",
                         QHttpServerResponse::StatusCode::Conflict);

    QByteArray raw(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(raw.data()), raw.size() / 4);
    const QByteArray token = raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const QByteArray hash = QCryptographicHash::hash(token, QCryptographicHash::Sha256).toHex();

    // A name to recognise it by in reely.conf; nothing that QSettings would
    // turn into a list or a group.
    QString name = bodyObject(request).value(QStringLiteral("name")).toString().left(60);
    name.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9 ._()-]")));
    QSettings s;
    s.setValue(QStringLiteral("phones/%1/name").arg(QString::fromLatin1(hash)),
               name.isEmpty() ? QStringLiteral("phone") : name);
    s.setValue(QStringLiteral("phones/%1/added").arg(QString::fromLatin1(hash)),
               QDateTime::currentDateTime().toString(Qt::ISODate));
    s.sync();
    m_phones.insert(hash);
    qInfo("reely: remembered a phone (%s)", qPrintable(name));
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"token", QString::fromLatin1(token)}});
}

QHttpServerResponse WebServer::forgetPhone(const QHttpServerRequest &request)
{
    const QByteArray hash = bearerHash(request);
    if (hash.isEmpty() || !m_phones.contains(hash))
        return QHttpServerResponse(QStringLiteral("Sign in required"),
                                   QHttpServerResponse::StatusCode::Unauthorized);
    m_phones.remove(hash);
    QSettings s;
    s.remove(QStringLiteral("phones/%1").arg(QString::fromLatin1(hash)));
    s.sync();
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

// ---------------------------------------------------------------------------
// Jellyfin servers

void WebServer::onAddServerFinished(bool ok, const QString &message)
{
    m_addState = ok ? QStringLiteral("ok") : QStringLiteral("failed");
    m_addMessage = message;
}

bool WebServer::knownServer(const QString &id) const
{
    if (!s_jellyfin)
        return false;
    const QVariantList list = s_jellyfin->property("servers").toList();
    return std::any_of(list.cbegin(), list.cend(),
                       [&id](const QVariant &v) { return v.toMap().value("id").toString() == id; });
}

QHttpServerResponse WebServer::listServers(const QHttpServerRequest &request) const
{
    if (!s_jellyfin)
        return jsonError("the TV app isn't available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    if (request.query().queryItemValue(QStringLiteral("check")) == QLatin1String("1"))
        QMetaObject::invokeMethod(s_jellyfin, "checkServers");
    QJsonArray servers;
    for (const QVariant &v : s_jellyfin->property("servers").toList())
        servers.append(QJsonObject::fromVariantMap(v.toMap()));   // no tokens in there
    return QHttpServerResponse(QJsonObject{
        {"servers", servers},
        {"adding", QJsonObject{{"state", m_addState}, {"message", m_addMessage}}},
    });
}

QHttpServerResponse WebServer::addServer(const QHttpServerRequest &request)
{
    if (!s_jellyfin)
        return jsonError("the TV app isn't available", QHttpServerResponse::StatusCode::ServiceUnavailable);
    const QJsonObject body = bodyObject(request);
    const QString url = body.value(QStringLiteral("url")).toString().trimmed();
    const QString user = body.value(QStringLiteral("user")).toString().trimmed();
    const QString password = body.value(QStringLiteral("password")).toString();
    static const QRegularExpression address(QStringLiteral("^(https?://)?[A-Za-z0-9.:\\[\\]_-]+(:[0-9]{1,5})?(/[A-Za-z0-9._~/-]*)?$"));
    if (url.isEmpty() || url.size() > 200 || !address.match(url).hasMatch())
        return jsonError("that isn't a server address (like 192.168.1.10:8096)", QHttpServerResponse::StatusCode::BadRequest);
    if (user.isEmpty() || user.size() > 128 || password.size() > 256)
        return jsonError("fill in the user (and the password, if it has one)", QHttpServerResponse::StatusCode::BadRequest);
    m_addState = QStringLiteral("pending");
    m_addMessage.clear();
    QMetaObject::invokeMethod(s_jellyfin, "addServer", Q_ARG(QString, url), Q_ARG(QString, user),
                              Q_ARG(QString, password));
    return QHttpServerResponse(QJsonObject{{"ok", true}, {"adding", true}});
}

QHttpServerResponse WebServer::useServer(const QString &id) const
{
    if (!knownServer(id))
        return jsonError("no such server", QHttpServerResponse::StatusCode::NotFound);
    QMetaObject::invokeMethod(s_jellyfin, "switchServer", Q_ARG(QString, id));
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}

QHttpServerResponse WebServer::deleteServer(const QString &id) const
{
    if (!knownServer(id))
        return jsonError("no such server", QHttpServerResponse::StatusCode::NotFound);
    QMetaObject::invokeMethod(s_jellyfin, "removeServer", Q_ARG(QString, id));
    return QHttpServerResponse(QJsonObject{{"ok", true}});
}
