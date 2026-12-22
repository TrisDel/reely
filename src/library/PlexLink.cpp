#include "PlexLink.h"
#include "LibraryClient.h"
#include "PlexBackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QXmlStreamReader>

namespace {

// Answers from plex.tv's older calls (Home users) come as XML unless they
// honour Accept: JSON; read either. Returns the attributes of every
// element named `element`, and of the root.
QList<QVariantMap> elements(const QByteArray &body, const QString &element, QVariantMap *root = nullptr)
{
    QList<QVariantMap> out;
    const QByteArray trimmed = body.trimmed();
    if (trimmed.startsWith('{')) {
        const QJsonObject o = QJsonDocument::fromJson(trimmed).object();
        if (root)
            *root = o.toVariantMap();
        QJsonArray list = o.value(element.toLower() + 's').toArray();   // {"users": [...]}
        if (list.isEmpty())
            list = o.value("MediaContainer").toObject().value(element).toArray();
        for (const QJsonValue &v : list)
            out.append(v.toObject().toVariantMap());
        return out;
    }
    QXmlStreamReader xml(trimmed);
    bool first = true;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        QVariantMap attrs;
        for (const QXmlStreamAttribute &a : xml.attributes())
            attrs.insert(a.name().toString(), a.value().toString());
        if (first && root)
            *root = attrs;
        first = false;
        if (xml.name() == element)
            out.append(attrs);
    }
    return out;
}

bool truthy(const QVariant &v)
{
    const QString s = v.toString();
    return v.toBool() || s == QLatin1String("1") || s == QLatin1String("true");
}

} // namespace

PlexLink::PlexLink(LibraryClient *client)
    : QObject(client)
    , m_client(client)
{
    m_poll.setInterval(qEnvironmentVariableIntValue("REEL_PLEX_POLL_MS") > 0
                           ? qEnvironmentVariableIntValue("REEL_PLEX_POLL_MS") : 2000);
    connect(&m_poll, &QTimer::timeout, this, &PlexLink::poll);
}

QString PlexLink::linkUrl() const
{
    return QStringLiteral("https://plex.tv/link");
}

QUrl PlexLink::tv(const QString &path) const
{
    return QUrl(LibraryClient::plexTvUrl() + path);
}

void PlexLink::setState(const QString &state, const QString &message)
{
    m_state = state;
    m_message = message;
    emit changed();
}

QVariantList PlexLink::servers() const
{
    QVariantList out;
    for (const Server &s : m_servers)
        out.append(QVariantMap{{"id", s.id}, {"name", s.name}, {"owner", s.owner}, {"owned", s.owned},
                               {"state", s.state}, {"address", s.address.isEmpty() ? QUrl(s.candidates.value(0)).host()
                                                                                     : QUrl(s.address).host()}});
    return out;
}

void PlexLink::cancel()
{
    ++m_gen;
    m_poll.stop();
    m_code.clear();
    m_token.clear();
    m_users.clear();
    m_servers.clear();
    setState(QString());
}

void PlexLink::start()
{
    cancel();
    const int gen = m_gen;
    setState(QStringLiteral("code"));
    QNetworkRequest req(tv("/api/v2/pins"));
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client))
        req.setRawHeader(k, v);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QNetworkReply *reply = m_client->nam()->post(req, QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen)
            return;
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        m_pinId = o.value("id").toVariant().toLongLong();
        m_code = o.value("code").toString();
        if (reply->error() != QNetworkReply::NoError || m_pinId == 0 || m_code.isEmpty()) {
            setState(QStringLiteral("failed"), tr("Can't reach plex.tv. Is this box online?"));
            return;
        }
        emit changed();
        m_poll.start();
    });
}

void PlexLink::poll()
{
    const int gen = m_gen;
    QNetworkRequest req(tv(QStringLiteral("/api/v2/pins/%1").arg(m_pinId)));
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client))
        req.setRawHeader(k, v);
    req.setTransferTimeout(10000);
    QNetworkReply *reply = m_client->nam()->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen || m_state != QLatin1String("code"))
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            start();   // the code expired: a fresh one
            return;
        }
        const QString token = QJsonDocument::fromJson(reply->readAll()).object().value("authToken").toString();
        if (!token.isEmpty()) {
            m_poll.stop();
            signedIn(token);
        }
    });
}

void PlexLink::signedIn(const QString &token)
{
    m_token = token;
    const int gen = m_gen;
    QNetworkRequest req(tv("/api/v2/user"));
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client, token))
        req.setRawHeader(k, v);
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_client->nam()->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen)
            return;
        const QJsonObject u = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || u.isEmpty()) {
            setState(QStringLiteral("failed"), tr("Plex didn't accept the sign-in. Try again."));
            return;
        }
        m_userId = u.value("id").toVariant().toString();
        m_userName = u.value("title").toString(u.value("username").toString());
        // Who's watching: only asked when the first sign-in, the account's
        // owner, has a Plex Home with other users.
        if (m_users.isEmpty())
            loadUsers();
        else
            loadResources();
    });
}

void PlexLink::loadUsers()
{
    const int gen = m_gen;
    QNetworkRequest req(tv("/api/home/users"));
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client, m_token))
        req.setRawHeader(k, v);
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_client->nam()->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen)
            return;
        QVariantList users;
        if (reply->error() == QNetworkReply::NoError) {
            for (const QVariantMap &u : elements(reply->readAll(), QStringLiteral("User")))
                users.append(QVariantMap{
                    {"id", u.value("id").toString()},
                    {"name", u.value("title").toString().isEmpty() ? u.value("username") : u.value("title")},
                    {"protected", truthy(u.value("protected"))},
                });
        }
        if (users.size() > 1) {
            m_users = users;
            setState(QStringLiteral("users"));
        } else {
            loadResources();   // no Plex Home (or plex.tv didn't say): on with this user
        }
    });
}

void PlexLink::chooseUser(const QString &id, const QString &pin)
{
    const int gen = m_gen;
    QUrlQuery q;
    if (!pin.isEmpty())
        q.addQueryItem("pin", pin);
    QUrl u = tv(QStringLiteral("/api/home/users/%1/switch").arg(id));
    u.setQuery(q);
    QNetworkRequest req(u);
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client, m_token))
        req.setRawHeader(k, v);
    req.setTransferTimeout(15000);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    QNetworkReply *reply = m_client->nam()->post(req, QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QVariantMap root;
        elements(reply->readAll(), QStringLiteral("user"), &root);
        QString token = root.value("authenticationToken").toString();
        if (token.isEmpty())
            token = root.value("authToken").toString();
        if (status == 401 || status == 403 || (reply->error() == QNetworkReply::NoError && token.isEmpty())) {
            m_message = tr("That PIN isn't right.");
            emit changed();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            m_message = reply->errorString();
            emit changed();
            return;
        }
        m_message.clear();
        signedIn(token);   // users stay listed: straight on to the servers
    });
}

void PlexLink::loadResources()
{
    const int gen = m_gen;
    QUrl u = tv("/api/v2/resources");
    QUrlQuery q;
    q.addQueryItem("includeHttps", "1");
    q.addQueryItem("includeRelay", "0");
    u.setQuery(q);
    QNetworkRequest req(u);
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client, m_token))
        req.setRawHeader(k, v);
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_client->nam()->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen] {
        reply->deleteLater();
        if (gen != m_gen)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            setState(QStringLiteral("failed"), tr("Couldn't get your servers from plex.tv."));
            return;
        }
        m_servers.clear();
        for (const QJsonValue &v : QJsonDocument::fromJson(reply->readAll()).array()) {
            const QJsonObject r = v.toObject();
            if (!r.value("provides").toVariant().toString().contains(QLatin1String("server")))
                continue;
            Server s;
            s.id = r.value("clientIdentifier").toString();
            s.name = r.value("name").toString();
            s.token = r.value("accessToken").toString(m_token);
            s.owned = r.value("owned").toBool();
            if (!s.owned)
                s.owner = r.value("sourceTitle").toString();
            // Addresses on the server's own network first (they work at
            // home and over a VPN into it), plain http before https; then
            // its outside address.
            QStringList local, remote;
            for (const QJsonValue &c : r.value("connections").toArray()) {
                const QJsonObject con = c.toObject();
                if (con.value("relay").toBool())
                    continue;
                const QString plain = QStringLiteral("http://%1:%2").arg(con.value("address").toString())
                                          .arg(con.value("port").toInt(32400));
                const QString uri = con.value("uri").toString();
                QStringList &list = con.value("local").toBool() ? local : remote;
                if (!con.value("IPv6").toBool() && !list.contains(plain))
                    list << plain;
                if (!uri.isEmpty() && !list.contains(uri))
                    list << uri;
            }
            s.candidates = local + remote;
            s.state = s.candidates.isEmpty() ? QStringLiteral("offline") : QStringLiteral("checking");
            if (!s.id.isEmpty())
                m_servers.append(s);
        }
        if (m_servers.isEmpty()) {
            setState(QStringLiteral("failed"), tr("This Plex account has no servers yet."));
            return;
        }
        setState(QStringLiteral("servers"));
        for (int i = 0; i < m_servers.size(); ++i)
            probe(i, m_servers.at(i).candidates);
    });
}

void PlexLink::probe(int index, QStringList left)
{
    if (index >= m_servers.size())
        return;
    if (left.isEmpty()) {
        m_servers[index].state = QStringLiteral("offline");
        emit changed();
        return;
    }
    const int gen = m_gen;
    const QString address = left.takeFirst();
    QNetworkRequest req(QUrl(address + QStringLiteral("/identity")));
    for (const auto &[k, v] : PlexBackend::clientHeaders(m_client))
        req.setRawHeader(k, v);
    req.setTransferTimeout(4000);
    QNetworkReply *reply = m_client->nam()->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, index, address, left] {
        reply->deleteLater();
        if (gen != m_gen || index >= m_servers.size())
            return;
        const QJsonObject mc = QJsonDocument::fromJson(reply->readAll()).object().value("MediaContainer").toObject();
        if (reply->error() == QNetworkReply::NoError
            && mc.value("machineIdentifier").toString() == m_servers.at(index).id) {
            m_servers[index].address = address;
            m_servers[index].state = QStringLiteral("online");
            emit changed();
            return;
        }
        probe(index, left);
    });
}

void PlexLink::addServers(const QStringList &ids)
{
    QList<Account> accounts;
    for (const QString &id : ids) {
        for (const Server &s : std::as_const(m_servers)) {
            if (s.id != id)
                continue;
            Account a;
            a.kind = QStringLiteral("plex");
            a.name = s.name;
            a.url = s.address.isEmpty() ? s.candidates.value(0) : s.address;
            a.token = s.token;
            a.userId = m_userId;
            a.userName = m_userName;
            a.machineId = s.id;
            a.owner = s.owned ? QString() : (s.owner.isEmpty() ? tr("a friend") : s.owner);
            a.addresses = s.candidates;
            a.plexToken = m_token;
            if (!a.url.isEmpty())
                accounts.append(a);
        }
    }
    if (accounts.isEmpty())
        return;
    const int added = int(accounts.size());
    m_client->addAccounts(accounts);
    cancel();
    emit finished(added);
}
