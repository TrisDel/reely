#include "LibraryClient.h"
#include "Episodes.h"
#include "JellyfinBackend.h"
#include "PlexBackend.h"
#include "PlexLink.h"

#include <QCryptographicHash>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkDatagram>
#include <QNetworkReply>
#include <QPointer>
#include <QSettings>
#include <QUdpSocket>
#include <QUuid>

#include <algorithm>

namespace {
constexpr quint16 kDiscoveryPort = 7359;
constexpr quint16 kPlexDiscoveryPort = 32414;   // Plex "GDM"
Backend *makeBackend(LibraryClient *client, const Account &account)
{
    return account.isPlex() ? static_cast<Backend *>(new PlexBackend(client, account)) : new JellyfinBackend(client, account);
}

} // namespace

QString LibraryClient::plexTvUrl()
{
    const QString url = qEnvironmentVariable("REEL_PLEX_TV");
    return url.isEmpty() ? QStringLiteral("https://plex.tv") : url;
}

LibraryClient::LibraryClient(QObject *parent)
    : QObject(parent)
    , m_home(new HomeModel(this))
    , m_searchMovies(new ItemListModel(this))
    , m_searchShows(new ItemListModel(this))
    , m_searchEpisodes(new ItemListModel(this))
    , m_plex(new PlexLink(this))
{
    QSettings s;
    m_deviceId = s.value("device/id").toString();
    if (m_deviceId.isEmpty()) {
        m_deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        s.setValue("device/id", m_deviceId);
    }
    m_deviceName = QHostInfo::localHostName();

    // What this box can decode, and the playback settings from reely.conf.
    m_caps = HardwareCaps::detect();
    m_playback.directPlayEverything = qgetenv("REEL_DIRECTPLAY") == "all";
    readPlayback();
    if (m_caps.usable())
        qInfo("reely: hardware decode (%s): %s", qPrintable(m_caps.driver),
              qPrintable(m_caps.codecNames().join(", ")));
    else
        qInfo("reely: no hardware video decoding found (VA-API); HEVC/VP9/AV1 will be transcoded by the server");

    loadAccounts();

    // Restored session: fetch the profile (playback preferences) once running.
    if (loggedIn())
        QTimer::singleShot(0, this, &LibraryClient::refreshUser);

    m_qcTimer.setInterval(2500);
    connect(&m_qcTimer, &QTimer::timeout, this, &LibraryClient::pollQuickConnect);
}

void LibraryClient::readPlayback()
{
    const QSettings s;
    // "ac3,eac3" unquoted in reely.conf is read as a list, quoted as text.
    const QVariant passthrough = s.value("audio/passthrough");
    m_playback.passthrough = passthrough.typeId() == QMetaType::QStringList
        ? passthrough.toStringList() : passthrough.toString().split(',', Qt::SkipEmptyParts);
    for (QString &p : m_playback.passthrough)
        p = p.trimmed().toLower();
    m_playback.passthrough.removeAll(QString());
    const int channels = s.value("audio/maxChannels", 0).toInt();
    m_playback.maxAudioChannels = channels > 0 ? channels : 8;
}

// ---------------------------------------------------------------------------
// Plumbing

QString LibraryClient::authHeader() const
{
    return m_backend ? m_backend->streamHeaders() : QString();
}

QString LibraryClient::normalizeServer(QString url)
{
    url = url.trimmed();
    if (url.isEmpty())
        return url;
    if (!url.contains("://"))
        url.prepend("http://");
    while (url.endsWith('/'))
        url.chop(1);
    // Bare host without a port: assume Jellyfin's default.
    QUrl u(url);
    if (u.port() == -1 && u.scheme() == "http" && u.path().isEmpty())
        u.setPort(8096);
    return u.toString();
}

void LibraryClient::sessionExpired(const QString &accountId)
{
    if (accountId == m_activeId && loggedIn() && !m_qcTimer.isActive()) {
        emit errorOccurred(tr("Your session expired. Please sign in again."));
        logout();
    } else {
        emit errorOccurred(tr("The server refused the request."));
    }
}

void LibraryClient::fillModel(ItemListModel *model, const HomeRowSource &source, std::function<void()> done)
{
    if (!m_backend || !model)
        return;
    if (model->rowCount() == 0)
        model->setLoading(true);
    QPointer<ItemListModel> guard(model);
    m_backend->fetch(source, [guard, done](QList<MediaItem> items) {
        if (!guard)
            return;
        guard->setItems(std::move(items));
        if (done)
            done();
    });
}

// ---------------------------------------------------------------------------
// Jellyfin sign-in

QNetworkReply *LibraryClient::jellyfinSignInRequest(const QString &server, const QByteArray &verb,
                                                    const QString &path, const QUrlQuery &query,
                                                    const QByteArray &body)
{
    QUrl url(server + path);
    url.setQuery(query);
    QNetworkRequest req(url);
    // No token: never send one server's token to another.
    req.setRawHeader("Authorization", JellyfinBackend::authorization(this, QString()).toUtf8());
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(15000);
    if (!body.isNull())
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    return m_nam.sendCustomRequest(req, verb, body);
}

void LibraryClient::discoverServers()
{
    if (!m_udp) {
        m_udp = new QUdpSocket(this);
        m_udp->bind(QHostAddress::AnyIPv4, 0);
        connect(m_udp, &QUdpSocket::readyRead, this, &LibraryClient::readDiscovery);
    }
    const QByteArray jellyfin("who is JellyfinServer?");
    m_udp->writeDatagram(jellyfin, QHostAddress::Broadcast, kDiscoveryPort);
    // And this machine itself: a Jellyfin on the same box (the panel's Media
    // app, say) is found even when a firewall drops broadcasts. A server
    // answering both is listed once (same Id).
    m_udp->writeDatagram(jellyfin, QHostAddress::LocalHost, kDiscoveryPort);
    // Plex servers answer an HTTP-like search on their own port.
    const QByteArray plex("M-SEARCH * HTTP/1.0\r\n\r\n");
    m_udp->writeDatagram(plex, QHostAddress(QStringLiteral("239.0.0.250")), kPlexDiscoveryPort);
    m_udp->writeDatagram(plex, QHostAddress::Broadcast, kPlexDiscoveryPort);
    m_udp->writeDatagram(plex, QHostAddress::LocalHost, kPlexDiscoveryPort);
}

void LibraryClient::readDiscovery()
{
    bool changed = false;
    auto add = [&](const QVariantMap &server) {
        const QString id = server.value("id").toString();
        if (id.isEmpty())
            return;
        const bool known = std::any_of(m_discovered.cbegin(), m_discovered.cend(),
            [&](const QVariant &v) { return v.toMap().value("id") == id; });
        if (!known) {
            m_discovered.append(server);
            changed = true;
        }
    };
    while (m_udp->hasPendingDatagrams()) {
        const QNetworkDatagram d = m_udp->receiveDatagram();
        const QByteArray data = d.data();
        if (data.startsWith("HTTP/1.0 200")) {
            // Plex: "Name: ...", "Port: 32400", "Resource-Identifier: ..." lines.
            QHash<QByteArray, QString> h;
            for (const QByteArray &line : data.split('\n')) {
                const int colon = line.indexOf(':');
                if (colon > 0)
                    h.insert(line.left(colon).trimmed().toLower(), QString::fromUtf8(line.mid(colon + 1).trimmed()));
            }
            if (!h.value("content-type").contains(QLatin1String("plex/media-server")))
                continue;
            QHostAddress from = d.senderAddress();
            if (from.protocol() == QAbstractSocket::IPv6Protocol)
                from = QHostAddress(from.toIPv4Address());
            add({{"id", h.value("resource-identifier")}, {"name", h.value("name")},
                 {"address", QStringLiteral("http://%1:%2").arg(from.toString(), h.value("port", QStringLiteral("32400")))},
                 {"kind", QStringLiteral("plex")}});
            continue;
        }
        const QJsonObject o = QJsonDocument::fromJson(data).object();
        add({{"id", o.value("Id").toString()}, {"name", o.value("Name").toString()},
             {"address", normalizeServer(o.value("Address").toString())}, {"kind", QStringLiteral("jellyfin")}});
    }
    if (changed)
        emit discoveredServersChanged();
}

void LibraryClient::startQuickConnect(const QString &serverInput)
{
    cancelQuickConnect();
    const QString server = normalizeServer(serverInput);
    QNetworkReply *reply = jellyfinSignInRequest(server, "POST", "/QuickConnect/Initiate", {}, QByteArray(""));
    connect(reply, &QNetworkReply::finished, this, [this, reply, server] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            // 401 = Quick Connect disabled on the server; anything else = unreachable.
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 0)
                emit errorOccurred(tr("Can't reach %1").arg(server));
            emit quickConnectUnavailable();
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        m_qcServer = server;
        m_qcSecret = o.value("Secret").toString();
        m_qcCode = o.value("Code").toString();
        emit quickConnectChanged();
        m_qcTimer.start();
    });
}

void LibraryClient::pollQuickConnect()
{
    QUrlQuery q;
    q.addQueryItem("secret", m_qcSecret);
    QNetworkReply *reply = jellyfinSignInRequest(m_qcServer, "GET", "/QuickConnect/Connect", q, QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply, secret = m_qcSecret] {
        reply->deleteLater();
        if (secret != m_qcSecret || reply->error() != QNetworkReply::NoError)
            return; // cancelled meanwhile, or a transient error: keep polling
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        if (!o.value("Authenticated").toBool())
            return;
        m_qcTimer.stop();
        const QString server = m_qcServer;
        const QByteArray body = QJsonDocument(QJsonObject{{"Secret", secret}}).toJson(QJsonDocument::Compact);
        QNetworkReply *auth = jellyfinSignInRequest(server, "POST", "/Users/AuthenticateWithQuickConnect", {}, body);
        connect(auth, &QNetworkReply::finished, this, [this, auth, server] {
            auth->deleteLater();
            if (auth->error() != QNetworkReply::NoError) {
                emit errorOccurred(auth->errorString());
                return;
            }
            applyAuthResult(server, QJsonDocument::fromJson(auth->readAll()));
        });
    });
}

void LibraryClient::cancelQuickConnect()
{
    m_qcTimer.stop();
    m_qcSecret.clear();
    if (!m_qcCode.isEmpty()) {
        m_qcCode.clear();
        emit quickConnectChanged();
    }
}

void LibraryClient::login(const QString &serverInput, const QString &user, const QString &password)
{
    const QString server = normalizeServer(serverInput);
    const QByteArray body = QJsonDocument(QJsonObject{{"Username", user}, {"Pw", password}})
                                .toJson(QJsonDocument::Compact);
    QNetworkReply *reply = jellyfinSignInRequest(server, "POST", "/Users/AuthenticateByName", {}, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, server] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401 || status == 403) {
            emit errorOccurred(tr("That name or password isn't right."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            emit errorOccurred(status ? tr("Jellyfin said no (%1).").arg(status) : tr("Can't reach Jellyfin at %1. Is the address right?").arg(server));
            return;
        }
        applyAuthResult(server, QJsonDocument::fromJson(reply->readAll()));
    });
}

QString LibraryClient::applyAuthResult(const QString &server, const QJsonDocument &doc, bool useIt)
{
    const QJsonObject o = doc.object();
    const QString token = o.value("AccessToken").toString();
    const QJsonObject user = o.value("User").toObject();
    if (token.isEmpty() || user.value("Id").toString().isEmpty()) {
        if (useIt)
            emit errorOccurred(tr("Sign-in failed."));
        return {};
    }
    if (useIt)
        cancelQuickConnect();
    Account acc;
    acc.kind = QStringLiteral("jellyfin");
    acc.url = server;
    acc.userId = user.value("Id").toString();
    acc.userName = user.value("Name").toString();
    acc.token = token;
    acc.id = accountId(acc);
    // The name it announces on the network, until it tells us itself.
    for (const QVariant &d : std::as_const(m_discovered))
        if (d.toMap().value("address").toString() == server)
            acc.name = d.toMap().value("name").toString();
    const int existing = accountIndex(acc.id);
    if (existing >= 0 && acc.name.isEmpty())
        acc.name = m_accounts.at(existing).name;
    storeAccount(acc);    // signed in again: the new token
    m_reach.insert(acc.id, QStringLiteral("online"));
    saveAccounts();
    if (useIt) {
        const QVariantMap prefs = JellyfinBackend::preferencesFrom(user);
        if (prefs != m_playbackPrefs) {
            m_playbackPrefs = prefs;
            emit playbackPreferencesChanged();
        }
        use(acc);
    } else {
        emit serversChanged();
    }
    checkServer(acc.id);
    return acc.id;
}

// ---------------------------------------------------------------------------
// More than one server

QString LibraryClient::accountId(const Account &a)
{
    // Jellyfin keeps the ids of reely 0.9 to 0.13 (saved as the one in use).
    const QString key = a.isPlex() ? QStringLiteral("plex\n") + a.machineId + QLatin1Char('\n') + a.userId
                                   : a.url + QLatin1Char('\n') + a.userId;
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
}

int LibraryClient::accountIndex(const QString &id) const
{
    for (int i = 0; i < m_accounts.size(); ++i)
        if (m_accounts.at(i).id == id)
            return i;
    return -1;
}

int LibraryClient::storeAccount(const Account &account)
{
    int i = accountIndex(account.id);
    if (i >= 0) {
        m_accounts[i] = account;
    } else {
        m_accounts.append(account);
        i = int(m_accounts.size()) - 1;
    }
    if (Backend *b = m_backends.value(account.id)) {
        b->setAccount(account);
    } else {
        m_backends.insert(account.id, makeBackend(this, account));
    }
    return i;
}

Backend *LibraryClient::separateBackend()
{
    return m_backend ? makeBackend(this, m_backend->account()) : nullptr;
}

void LibraryClient::loadAccounts()
{
    QSettings s;
    QList<Account> loaded;
    const int n = s.beginReadArray("servers");
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        Account a;
        a.kind = s.value("kind", QStringLiteral("jellyfin")).toString();
        a.url = s.value("url").toString();
        a.name = s.value("name").toString();
        a.userId = s.value("userId").toString();
        a.userName = s.value("userName").toString();
        a.token = s.value("token").toString();
        a.machineId = s.value("machineId").toString();
        a.owner = s.value("owner").toString();
        a.addresses = s.value("addresses").toStringList();
        a.plexToken = s.value("plexToken").toString();
        a.id = accountId(a);
        if (!a.url.isEmpty() && !a.token.isEmpty())
            loaded.append(a);
    }
    s.endArray();
    // reely 0.8 and before: one server, under [session].
    if (loaded.isEmpty() && !s.value("session/token").toString().isEmpty()) {
        Account a;
        a.kind = QStringLiteral("jellyfin");
        a.url = s.value("session/server").toString();
        a.userId = s.value("session/userId").toString();
        a.userName = s.value("session/userName").toString();
        a.token = s.value("session/token").toString();
        a.id = accountId(a);
        loaded.append(a);
        s.setValue("session/active", a.id);
    }
    for (const char *old : {"session/server", "session/token", "session/userId", "session/userName"})
        s.remove(QLatin1String(old));
    for (const Account &a : std::as_const(loaded))
        if (accountIndex(a.id) < 0)
            storeAccount(a);
    if (n == 0 && !m_accounts.isEmpty())
        saveAccounts();

    const QString active = s.value("session/active").toString();
    const int i = accountIndex(active);
    if (i >= 0 || !m_accounts.isEmpty()) {
        const Account &a = m_accounts.at(i >= 0 ? i : 0);
        m_activeId = a.id;
        m_backend = backendFor(a.id);
        s.setValue("session/active", a.id);
    }
}

void LibraryClient::saveAccounts() const
{
    QSettings s;
    s.remove("servers");
    s.beginWriteArray("servers", int(m_accounts.size()));
    for (int i = 0; i < m_accounts.size(); ++i) {
        const Account &a = m_accounts.at(i);
        s.setArrayIndex(i);
        s.setValue("url", a.url);
        s.setValue("name", a.name);
        s.setValue("userId", a.userId);
        s.setValue("userName", a.userName);
        s.setValue("token", a.token);
        if (a.isPlex()) {
            s.setValue("kind", a.kind);
            s.setValue("machineId", a.machineId);
            s.setValue("plexToken", a.plexToken);
            if (!a.owner.isEmpty())
                s.setValue("owner", a.owner);
            if (!a.addresses.isEmpty())
                s.setValue("addresses", a.addresses);
        }
    }
    s.endArray();
}

void LibraryClient::use(const Account &a)
{
    m_activeId = a.id;
    m_backend = backendFor(a.id);
    m_home->clear();
    clearSearch();
    QSettings().setValue("session/active", a.id);
    emit serversChanged();
    emit sessionChanged();
    refreshUser();
}

void LibraryClient::useNone()
{
    m_activeId.clear();
    m_backend = nullptr;
    m_home->clear();
    clearSearch();
    QSettings().remove("session/active");
    emit serversChanged();
    emit sessionChanged();
}

QString LibraryClient::serverName() const
{
    const int i = accountIndex(m_activeId);
    if (i < 0)
        return {};
    const Account &a = m_accounts.at(i);
    return a.name.isEmpty() ? QUrl(a.url).host() : a.name;
}

QVariantList LibraryClient::servers() const
{
    QVariantList out;
    for (const Account &a : m_accounts)
        out.append(QVariantMap{
            {"id", a.id},
            {"kind", a.kind},
            {"name", a.name.isEmpty() ? QUrl(a.url).host() : a.name},
            {"url", a.url},
            {"userName", a.userName},
            {"owner", a.owner},
            {"machineId", a.machineId},
            {"active", a.id == m_activeId},
            {"state", m_reach.value(a.id, QStringLiteral("unknown"))},
        });
    return out;
}

void LibraryClient::switchServer(const QString &id)
{
    const int i = accountIndex(id);
    if (i < 0 || id == m_activeId)
        return;
    use(m_accounts.at(i));
}

void LibraryClient::removeServer(const QString &id)
{
    const int i = accountIndex(id);
    if (i < 0)
        return;
    if (id == m_activeId) {
        logout();
        return;
    }
    m_accounts.removeAt(i);
    m_reach.remove(id);
    saveAccounts();
    // Tell that server too, with its own token (best effort).
    if (Backend *b = m_backends.take(id)) {
        b->signOut();
        b->deleteLater();
    }
    emit serversChanged();
}

void LibraryClient::addServer(const QString &serverInput, const QString &user, const QString &password)
{
    const QString server = normalizeServer(serverInput);
    if (server.isEmpty() || user.isEmpty()) {
        emit addServerFinished(false, tr("Fill in the address and the user."));
        return;
    }
    const QByteArray body = QJsonDocument(QJsonObject{{"Username", user}, {"Pw", password}})
                                .toJson(QJsonDocument::Compact);
    QNetworkReply *reply = jellyfinSignInRequest(server, "POST", "/Users/AuthenticateByName", {}, body);
    // A wrong password typed on the phone is no reason to sign the TV out
    // or to show it a message.
    connect(reply, &QNetworkReply::finished, this, [this, reply, server] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401 || status == 403) {
            emit addServerFinished(false, tr("That user or password isn't right."));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            emit addServerFinished(false, tr("Can't reach %1").arg(server));
            return;
        }
        const QString id = applyAuthResult(server, QJsonDocument::fromJson(reply->readAll()),
                                           /*use=*/!loggedIn());
        if (id.isEmpty())
            emit addServerFinished(false, tr("There's no Jellyfin server at %1.").arg(server));
        else
            emit addServerFinished(true, server);
    });
}

void LibraryClient::addAccounts(const QList<Account> &accounts)
{
    QString first;
    for (Account a : accounts) {
        a.id = accountId(a);
        const int existing = accountIndex(a.id);
        if (existing >= 0 && a.name.isEmpty())
            a.name = m_accounts.at(existing).name;
        storeAccount(a);
        m_reach.insert(a.id, QStringLiteral("online"));
        if (first.isEmpty())
            first = a.id;
    }
    saveAccounts();
    const int i = accountIndex(first);
    if (i >= 0)
        use(m_accounts.at(i));
    for (const Account &a : accounts)
        checkServer(accountId(a));
}

void LibraryClient::updateAccountUrl(const QString &id, const QString &url)
{
    const int i = accountIndex(id);
    if (i < 0 || url.isEmpty() || m_accounts.at(i).url == url)
        return;
    qInfo("reely: %s answers at %s now", qPrintable(m_accounts.at(i).name), qPrintable(url));
    m_accounts[i].url = url;
    if (Backend *b = backendFor(id))
        b->setAccount(m_accounts.at(i));
    saveAccounts();
    emit serversChanged();
}

void LibraryClient::checkServer(const QString &id)
{
    Backend *b = backendFor(id);
    if (!b)
        return;
    b->check([this, id](bool online, const QString &name) {
        const int at = accountIndex(id);
        if (at < 0)
            return;   // removed meanwhile
        m_reach.insert(id, online ? QStringLiteral("online") : QStringLiteral("offline"));
        if (online && !name.isEmpty() && name != m_accounts.at(at).name) {
            m_accounts[at].name = name;
            if (Backend *bb = backendFor(id))
                bb->setAccount(m_accounts.at(at));
            saveAccounts();
        }
        emit serversChanged();
    });
}

void LibraryClient::checkServers()
{
    for (const Account &a : std::as_const(m_accounts)) {
        if (m_reach.value(a.id) == QLatin1String("checking"))
            continue;
        m_reach.insert(a.id, QStringLiteral("checking"));
        checkServer(a.id);
    }
    emit serversChanged();
}

void LibraryClient::refreshUser()
{
    if (!m_backend)
        return;
    QPointer<Backend> b = m_backend;
    m_backend->fetchPreferences([this, b](const QVariantMap &prefs) {
        if (b != m_backend || prefs == m_playbackPrefs)
            return;
        m_playbackPrefs = prefs;
        emit playbackPreferencesChanged();
    });
}

void LibraryClient::logout()
{
    if (m_backend)
        m_backend->signOut();
    const int i = accountIndex(m_activeId);
    if (i >= 0) {
        m_reach.remove(m_activeId);
        m_accounts.removeAt(i);
        if (Backend *b = m_backends.take(m_activeId))
            b->deleteLater();   // after its sign-out request is on its way
        saveAccounts();
    }
    if (!m_accounts.isEmpty())
        use(m_accounts.first());
    else
        useNone();
}

// ---------------------------------------------------------------------------
// Browsing

void LibraryClient::loadHome()
{
    if (!m_backend)
        return;
    // Already built: refresh each row in place, so focus and scroll stay put.
    if (!m_home->isEmpty()) {
        for (const auto &[model, source] : m_home->sources())
            fillModel(model, source);
        return;
    }
    m_backend->buildHome(m_home);
}

ItemListModel *LibraryClient::libraryItems(const QString &parentId)
{
    auto *model = new ItemListModel; // no parent: owned by the QML view that asked
    if (!m_backend)
        return model;
    const HomeRowSource source = m_backend->librarySource(parentId);
    fillModel(model, source);
    connect(this, &LibraryClient::userDataChanged, model, [this, model, source] { fillModel(model, source); });
    return model;
}

ItemDetails *LibraryClient::details(const QString &itemId)
{
    return new ItemDetails(this, itemId); // no parent: owned by the QML view that asked
}

ItemListModel *LibraryClient::screensaverItems()
{
    auto *model = new ItemListModel; // no parent: owned by the QML view that asked
    if (m_backend)
        fillModel(model, m_backend->screensaverSource());
    return model;
}

ItemListModel *LibraryClient::personItems(const QString &personId)
{
    auto *model = new ItemListModel; // owned by the QML view that asked
    if (m_backend)
        fillModel(model, m_backend->personSource(personId));
    return model;
}

ItemListModel *LibraryClient::screensaverVideos()
{
    auto *model = new ItemListModel; // owned by the QML view that asked
    if (!m_backend)
        return model;
    model->setLoading(true);
    QPointer<ItemListModel> guard(model);
    m_backend->findScreensaverVideos([this, guard](std::optional<HomeRowSource> source) {
        if (!guard)
            return;
        if (source)
            fillModel(guard, *source);
        else
            guard->setItems({}); // none: the screensaver shows backdrops
    });
    return model;
}

// ---------------------------------------------------------------------------
// User data

void LibraryClient::setPlayed(const QString &itemId, bool played)
{
    if (!m_backend)
        return;
    m_backend->setPlayed(itemId, played, [this] {
        emit userDataChanged();
        loadHome();
    });
}

void LibraryClient::setFavorite(const QString &itemId, bool favorite)
{
    if (!m_backend || !m_backend->canFavorite())
        return;
    m_backend->setFavorite(itemId, favorite, [this] {
        emit userDataChanged();
        loadHome();
    });
}

// ---------------------------------------------------------------------------
// Playback

void LibraryClient::preparePlayback(const QString &itemId, bool forceTranscode)
{
    if (!m_backend)
        return;
    QPointer<Backend> b = m_backend;
    m_backend->playbackInfo(itemId, forceTranscode, [this, b, itemId](const QVariantMap &info) {
        if (b)
            b->setPlaying(itemId, info);
        emit playbackReady(itemId, info);
    });
}

void LibraryClient::prepareScreensaverClip(const QString &itemId)
{
    // Same decision as for playback (so an AV1 clip gets converted on a box
    // without AV1 decoding), but not a "watch": no session, no reports.
    if (!m_backend)
        return;
    m_backend->playbackInfo(itemId, false, [this, itemId](const QVariantMap &info) {
        emit screensaverClipReady(itemId, info);
    });
}

void LibraryClient::stopTranscode(const QString &playSessionId)
{
    if (m_backend)
        m_backend->stopTranscode(playSessionId);
}

QString LibraryClient::streamUrl(const QString &itemId) const
{
    return m_backend ? m_backend->directUrl(itemId) : QString();
}

void LibraryClient::reportStart(const QString &itemId, double seconds)
{
    if (m_backend)
        m_backend->reportStart(itemId, seconds);
}

void LibraryClient::reportProgress(const QString &itemId, double seconds, bool paused)
{
    if (m_backend)
        m_backend->reportProgress(itemId, seconds, paused);
}

void LibraryClient::reportStopped(const QString &itemId, double seconds)
{
    if (!m_backend)
        return;
    // Refresh afterwards so resume points, Continue Watching and Next Up are current.
    m_backend->reportStopped(itemId, seconds, [this] {
        emit userDataChanged();
        loadHome();
    });
}

// ---------------------------------------------------------------- search

void LibraryClient::setSearchActive(bool active)
{
    if (active == m_searchActive)
        return;
    m_searchActive = active;
    emit searchActiveChanged();
}

QStringList LibraryClient::recentSearches() const
{
    return QSettings().value(QStringLiteral("search/recent")).toStringList();
}

void LibraryClient::rememberSearch(const QString &text)
{
    const QString t = text.simplified();
    if (t.size() < 2)
        return;
    QStringList recent = recentSearches();
    recent.removeAll(t);
    recent.prepend(t);
    QSettings().setValue(QStringLiteral("search/recent"), recent.mid(0, 6));
    emit recentSearchesChanged();
}

void LibraryClient::clearSearch()
{
    ++m_searchGen;   // answers still on their way are ignored
    m_searchPending = 0;
    m_searchTimer.stop();
    m_searchText.clear();
    for (ItemListModel *m : {m_searchMovies, m_searchShows, m_searchEpisodes})
        m->setItems({});
    emit searchChanged();
}

void LibraryClient::search(const QString &text)
{
    if (text == m_searchText)
        return;
    if (text.trimmed().isEmpty()) {
        clearSearch();
        return;
    }
    m_searchText = text;
    if (!m_searchTimer.isSingleShot()) {
        m_searchTimer.setSingleShot(true);
        m_searchTimer.setInterval(250);
        connect(&m_searchTimer, &QTimer::timeout, this, &LibraryClient::runSearch);
    }
    m_searchTimer.start();
    emit searchChanged();
}

void LibraryClient::runSearch()
{
    if (!m_backend || m_searchText.trimmed().isEmpty())
        return;
    const int gen = ++m_searchGen;
    m_searchPending = 3;
    const auto ask = [this, gen](ItemListModel *model, const char *type, int limit) {
        QPointer<ItemListModel> guard(model);
        m_backend->fetch(m_backend->searchSource(m_searchText.trimmed(), QString::fromLatin1(type), limit),
                         [this, guard, gen](QList<MediaItem> items) {
            if (gen != m_searchGen || !guard)
                return;   // an older search, or the server changed meanwhile
            guard->setItems(std::move(items));
            m_searchPending = std::max(0, m_searchPending - 1);
            emit searchChanged();
        });
    };
    ask(m_searchMovies, "Movie", 24);
    ask(m_searchShows, "Series", 24);
    ask(m_searchEpisodes, "Episode", 24);
}

QVariantList LibraryClient::searchSummary() const
{
    QVariantList out;
    const struct { ItemListModel *model; int max; const char *kind; } kinds[] = {
        {m_searchMovies, 4, "Movie"}, {m_searchShows, 3, "Show"}, {m_searchEpisodes, 3, "Episode"}};
    for (const auto &k : kinds) {
        for (int i = 0; i < std::min(k.max, k.model->rowCount()); ++i) {
            const QVariantMap it = k.model->get(i);
            QString sub = QString::fromLatin1(k.kind);
            if (it.value("type").toString() == QLatin1String("Episode"))
                sub = it.value("subtitle").toString();
            else if (it.value("productionYear").toInt() > 0)
                sub = QString::number(it.value("productionYear").toInt()) + QStringLiteral(" · ") + sub;
            out << QVariantMap{{"id", it.value("itemId")}, {"title", it.value("name")}, {"sub", sub},
                               {"kind", QString::fromLatin1(k.kind)}};
        }
    }
    return out;
}

void LibraryClient::playEpisodeAfter(const QVariantMap &episode)
{
    if (!backend())
        return;
    Episodes::after(backend(), episode.value(QStringLiteral("seriesId")).toString(), episode.value(QStringLiteral("parentIndexNumber")).toInt(),
                    episode.value(QStringLiteral("indexNumber")).toInt(), [self = QPointer<LibraryClient>(this)](const MediaItem &next) {
        if (!self)
            return;
        if (next.id.isEmpty())
            emit self->errorOccurred(tr("This was the last episode on your server."));
        else
            emit self->playRequested(next.toVariantMap(), false);
    });
}
