#include "Moments.h"

#include <QHostAddress>
#include <functional>
#include <memory>
#include "MomentsFolder.h"
#include "MomentsPlaces.h"

#include <QThread>

#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <memory>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
QPointer<Moments> theOne;
constexpr int kTripLeast = 8;            // photos and videos, or it's no trip
constexpr double kAwayKm = 40;

QString indexPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/moments/index.json");
}

double km(double lat1, double lon1, double lat2, double lon2)
{
    const double p = M_PI / 180, a = 0.5 - std::cos((lat2 - lat1) * p) / 2 + std::cos(lat1 * p) * std::cos(lat2 * p) * (1 - std::cos((lon2 - lon1) * p)) / 2;
    return 12742 * std::asin(std::sqrt(a));
}

// Local time of an asset, as the camera had it.
QDateTime local(const QJsonObject &a) { return QDateTime::fromSecsSinceEpoch(qint64(a.value(QStringLiteral("at")).toDouble()), QTimeZone::UTC); }
QDate dayOf(const QJsonObject &a) { return local(a).date(); }

QString monthTitle(const QDate &d) { return QLocale(QLocale::English).toString(d, QStringLiteral("MMMM yyyy")); }
QString dayTitle(const QDate &d) { return QLocale(QLocale::English).toString(d, QStringLiteral("dddd d MMMM yyyy")); }

// "412 photos and 38 videos"
QString counted(const QList<QJsonObject> &items)
{
    const qsizetype videos = std::count_if(items.cbegin(), items.cend(), [](const QJsonObject &a) { return a.value(QStringLiteral("video")).toBool(); });
    const qsizetype photos = items.size() - videos;
    QStringList parts;
    if (photos)
        parts << (photos == 1 ? QStringLiteral("1 photo") : QStringLiteral("%1 photos").arg(photos));
    if (videos)
        parts << (videos == 1 ? QStringLiteral("1 video") : QStringLiteral("%1 videos").arg(videos));
    return parts.join(QStringLiteral(" and "));
}

// The most common of something, or "".
QString most(const QList<QJsonObject> &items, const char *key)
{
    QHash<QString, int> n;
    for (const QJsonObject &a : items)
        if (const QString v = a.value(QLatin1String(key)).toString(); !v.isEmpty())
            ++n[v];
    QString best;
    int bestCount = 0;
    for (auto it = n.cbegin(); it != n.cend(); ++it)
        if (it.value() > bestCount || (it.value() == bestCount && it.key() < best))
            best = it.key(), bestCount = it.value();
    return best;
}
} // namespace

Moments::Moments(QObject *parent) : QObject(parent)
{
    if (!theOne)
        theOne = this;
    QSettings s;
    m_server = s.value(QStringLiteral("moments/server")).toString();
    m_token = s.value(QStringLiteral("moments/token")).toString();
    m_key = s.value(QStringLiteral("moments/key")).toString();
    m_user = s.value(QStringLiteral("moments/user")).toString();
    m_hideSimilar = s.value(QStringLiteral("moments/hideSimilar"), true).toBool();
    m_onScreensaver = s.value(QStringLiteral("moments/onScreensaver"), false).toBool();
    m_folderShare = s.value(QStringLiteral("moments/folder")).toString();
    if (!m_folderShare.isEmpty())
        m_folderState = QStringLiteral("connected");
    loadIndex();
    m_folderWait.setInterval(1000);
    connect(&m_folderWait, &QTimer::timeout, this, [this] {
        QFile f(shareState() + QStringLiteral("/status.json"));
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        const QString state = o.value(QStringLiteral("state")).toString();
        if (o.value(QStringLiteral("id")).toString() != m_folderAsked || state == QLatin1String("working") || state.isEmpty()) {
            // Nobody picks it up: the helper isn't there.
            if (m_folderWait.property("ticks").toInt() > 60) {
                m_folderWait.stop();
                setFolder(QStringLiteral("failed"), tr("Nothing answered. Run sudo reely-setup once on the box, then try again."));
            }
            m_folderWait.setProperty("ticks", m_folderWait.property("ticks").toInt() + 1);
            return;
        }
        m_folderWait.stop();
        if (state == QLatin1String("connected")) {
            m_folderShare = o.value(QStringLiteral("share")).toString();
            QSettings().setValue(QStringLiteral("moments/folder"), m_folderShare);
            setFolder(QStringLiteral("connected"));
            emit accountChanged();
            readFolder();
        } else if (state == QLatin1String("forgotten")) {
            setFolder({});
        } else {
            setFolder(QStringLiteral("failed"), o.value(QStringLiteral("message")).toString());
        }
    });
    // The folder may have new photos since: read it again a little after the start.
    if (!m_folderShare.isEmpty())
        QTimer::singleShot(qEnvironmentVariableIsSet("REEL_SHARE_FOLDER") ? 0 : 30000, this, &Moments::readFolder);
}

Moments *Moments::the() { return theOne; }

void Moments::setHideSimilar(bool on)
{
    if (m_hideSimilar == on)
        return;
    m_hideSimilar = on;
    QSettings().setValue(QStringLiteral("moments/hideSimilar"), on);
    emit settingsChanged();
    rebuild();
}

void Moments::setOnScreensaver(bool on)
{
    if (m_onScreensaver == on)
        return;
    m_onScreensaver = on;
    QSettings().setValue(QStringLiteral("moments/onScreensaver"), on);
    emit settingsChanged();
}

QVariantList Moments::screensaverItems(int count) const
{
    QList<const QJsonObject *> wide;
    for (const QJsonObject &a : m_all)
        if (!a.value(QStringLiteral("video")).toBool() && a.value(QStringLiteral("ratio")).toDouble(1.5) >= 1.2
            && !m_similar.contains(a.value(QStringLiteral("id")).toString()))
            wide << &a;
    QVariantList out;
    QRandomGenerator *random = QRandomGenerator::global();
    for (int i = 0; i < count && !wide.isEmpty(); ++i) {
        const QJsonObject &a = *wide.takeAt(random->bounded(int(wide.size())));
        const QString place = a.value(QStringLiteral("city")).toString(), day = QLocale(QLocale::English).toString(dayOf(a), QStringLiteral("d MMMM yyyy"));
        out << QVariantMap{{"backdropUrl", picture(a.value(QStringLiteral("id")).toString(), true)},
                           {"name", place.isEmpty() ? day : place + QStringLiteral(", ") + day}};
    }
    return out;
}

void Moments::setBusy(bool on, const QString &error)
{
    m_busy = on;
    m_error = error;
    emit stateChanged();
}

QNetworkReply *Moments::get(const QString &pathAndQuery)
{
    QNetworkRequest r(QUrl(m_server + pathAndQuery));
    addAuth(r);
    r.setTransferTimeout(30000);
    return m_net.get(r);
}

void Moments::json(const QString &method, const QString &pathAndQuery, const QJsonObject &body, std::function<void(const QJsonValue &, int)> done)
{
    QNetworkRequest r(QUrl(m_server + pathAndQuery));
    addAuth(r);
    r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    r.setTransferTimeout(30000);
    QNetworkReply *reply = method == QLatin1String("POST") ? m_net.post(r, QJsonDocument(body).toJson(QJsonDocument::Compact)) : m_net.get(r);
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonDocument d = QJsonDocument::fromJson(reply->readAll());
        done(d.isArray() ? QJsonValue(d.array()) : QJsonValue(d.object()), status ? status : -1);
    });
}

// ---------------------------------------------------------------------------
// Signing in

// The addresses to try for what was typed. With http:// or https://, or a
// port, just that. A name on the internet (pics.example.org) is usually
// behind a web server on https; an address at home (192.168.1.20,
// immich.local, nas) is Immich itself on its own port, 2283. Both are tried,
// the likelier first.
QStringList Moments::addressesFor(const QString &typed)
{
    QString t = typed.trimmed();
    while (t.endsWith(QLatin1Char('/')))
        t.chop(1);
    if (t.isEmpty())
        return {};
    if (t.contains(QStringLiteral("://")))
        return {t};
    const QString host = t.section(QLatin1Char('/'), 0, 0);
    if (host.contains(QLatin1Char(':')))
        return {QStringLiteral("http://") + t, QStringLiteral("https://") + t};
    const bool home = QHostAddress(host).protocol() != QAbstractSocket::UnknownNetworkLayerProtocol
                   || !host.contains(QLatin1Char('.'))
                   || host.endsWith(QStringLiteral(".local")) || host.endsWith(QStringLiteral(".lan"))
                   || host.endsWith(QStringLiteral(".home")) || host.endsWith(QStringLiteral(".internal"));
    const QString atHome = QStringLiteral("http://") + host + QStringLiteral(":2283") + t.mid(host.size());
    const QString outside = QStringLiteral("https://") + t;
    return home ? QStringList{atHome, outside} : QStringList{outside, atHome};
}

void Moments::signIn(const QString &serverIn, const QString &email, const QString &password)
{
    m_token.clear();
    m_key.clear();
    setBusy(true);
    trySignIn(addressesFor(serverIn), email.trimmed(), password, QString(), QString());
}

void Moments::signInWithKey(const QString &serverIn, const QString &key)
{
    m_token.clear();
    m_key.clear();
    if (key.trimmed().isEmpty()) {
        setBusy(false, tr("Type or paste the API key from Immich."));
        emit signInFailed(m_error);
        return;
    }
    setBusy(true);
    trySignIn(addressesFor(serverIn), QString(), QString(), key.trimmed(), QString());
}

void Moments::trySignIn(QStringList left, const QString &email, const QString &password, const QString &key, const QString &firstProblem)
{
    if (left.isEmpty()) {
        m_tryKey.clear();
        const QString why = firstProblem.isEmpty() ? tr("Type the address of your Immich.") : firstProblem;
        setBusy(false, why);
        emit signInFailed(why);
        return;
    }
    const QString server = left.takeFirst();
    m_server = server;
    m_tryKey = key;                  // json() sends it while trying
    auto done = [this, server, left, email, password, key, firstProblem](const QJsonValue &v, int status) {
        const QString token = key.isEmpty() ? v[QStringLiteral("accessToken")].toString() : QString();
        const QString name = v[QStringLiteral("name")].toString();
        const bool ok = key.isEmpty() ? !token.isEmpty() : (status == 200 && v.isObject() && v[QStringLiteral("id")].isString());
        if (!ok) {
            QString why;
            bool tryNext = false;
            const QString message = v[QStringLiteral("message")].toString();
            if (status == 401 && key.isEmpty() && message.contains(QStringLiteral("disabled"), Qt::CaseInsensitive)) {
                why = tr("Your Immich only lets you sign in through OAuth, so a password can't be used here. Connect with an API key instead.");
                m_tryKey.clear();
                setBusy(false, why);
                emit needsKey();
                emit signInFailed(why);
                return;
            } else if (status == 401) {
                why = key.isEmpty() ? tr("That email address or password isn't right.")
                                    : tr("Immich doesn't know that API key. Check that it's typed exactly, or make a new one.");
            } else if (status == 403 && !key.isEmpty() && message.contains(QStringLiteral("permission"), Qt::CaseInsensitive)) {
                why = tr("That API key isn't allowed to do enough. In Immich, make a new one with all permissions.");
            } else if (status < 0 || status == 404 || status == 502 || status == 503) {
                why = tr("Immich didn't answer at %1. Is the address right?").arg(server);
                tryNext = true;
            } else if ((status >= 300 && status < 400) || status == 200 || status == 201 || status == 403) {
                // A page that isn't Immich's answer: a guard in front of it
                // (Cloudflare Access, Authelia and the like) wants its own sign-in.
                why = tr("Something in front of Immich at %1 asks for a sign-in of its own, like a second step. "
                         "Use Immich's address in your home instead, for example 192.168.1.20:2283.").arg(server);
                tryNext = true;
            } else {
                why = tr("Immich said no (%1).").arg(status);
            }
            // A real reason beats "didn't answer"; between two of the same, the first.
            const bool noAnswer = status < 0 || status == 404 || status == 502 || status == 503;
            const QString problem = firstProblem.isEmpty() || !noAnswer ? why : firstProblem;
            if (tryNext && !left.isEmpty()) {
                trySignIn(left, email, password, key, problem);
                return;
            }
            m_tryKey.clear();
            setBusy(false, problem);
            emit signInFailed(problem);
            return;
        }
        m_tryKey.clear();
        m_token = token;
        m_key = key;
        m_user = name;
        QSettings s;
        s.setValue(QStringLiteral("moments/server"), m_server);
        if (key.isEmpty()) {
            s.setValue(QStringLiteral("moments/token"), m_token);
            s.remove(QStringLiteral("moments/key"));
        } else {
            s.setValue(QStringLiteral("moments/key"), m_key);
            s.remove(QStringLiteral("moments/token"));
        }
        s.setValue(QStringLiteral("moments/user"), m_user);
        setBusy(false);
        emit accountChanged();
        refresh();
    };
    if (key.isEmpty())
        json(QStringLiteral("POST"), QStringLiteral("/api/auth/login"), {{"email", email}, {"password", password}}, done);
    else
        json(QStringLiteral("GET"), QStringLiteral("/api/users/me"), {}, done);
}

void Moments::signOut()
{
    QSettings s;
    s.remove(QStringLiteral("moments"));
    m_token.clear();
    m_key.clear();
    m_user.clear();
    m_index.clear();
    m_similar.clear();
    m_people.clear();
    m_albums.clear();
    saveIndex();
    ++m_generation;
    emit accountChanged();
    rebuild();
}

// ---------------------------------------------------------------------------
// The index: every photo and video, from Immich's timeline, month by month.

void Moments::loadIndex()
{
    QFile f(indexPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue &v : o.value(QStringLiteral("assets")).toArray())
        m_index << v.toObject();
    for (const QJsonValue &v : o.value(QStringLiteral("similar")).toArray())
        m_similar.insert(v.toString());
    m_people = o.value(QStringLiteral("people")).toArray().toVariantList();
    m_albums = o.value(QStringLiteral("albums")).toArray().toVariantList();
    for (const QJsonValue &v : o.value(QStringLiteral("folder")).toArray())
        m_folder << v.toObject();
    rebuild();
}

void Moments::saveIndex() const
{
    QJsonArray assets, similar, folder;
    for (const QJsonObject &a : m_index)
        assets.append(a);
    for (const QJsonObject &a : m_folder)
        folder.append(a);
    for (const QString &s : m_similar)
        similar.append(s);
    QDir().mkpath(QFileInfo(indexPath()).path());
    QSaveFile f(indexPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"assets", assets}, {"similar", similar}, {"people", QJsonArray::fromVariantList(m_people)},
                                          {"albums", QJsonArray::fromVariantList(m_albums)}, {"folder", folder}}).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void Moments::refresh()
{
    if (!signedIn() || (m_busy && !m_buckets.isEmpty()))
        return;
    setBusy(true);
    m_fresh.clear();
    ++m_generation;
    fetchBuckets(false);
}

// Newer Immich: no size; older (before 1.133): size=MONTH is needed.
void Moments::fetchBuckets(bool withSize)
{
    m_withSize = withSize;
    const QString q = QStringLiteral("/api/timeline/buckets?visibility=timeline&withStacked=true") + (withSize ? QStringLiteral("&size=MONTH") : QString());
    json(QStringLiteral("GET"), q, {}, [this, withSize, gen = m_generation](const QJsonValue &v, int status) {
        if (gen != m_generation)
            return;
        if (status == 400 && !withSize)
            return fetchBuckets(true);
        if (status == 401) {
            setBusy(false, tr("Immich doesn't know this box any more. Sign in again under Settings."));
            return;
        }
        if (!v.isArray()) {
            setBusy(false, tr("Immich didn't answer. The photos you see are from before."));
            return;
        }
        m_buckets.clear();
        for (const QJsonValue &b : v.toArray())
            if (const QString t = b[QStringLiteral("timeBucket")].toString(); !t.isEmpty())
                m_buckets << t;
        fetchNextBucket();
    });
}

void Moments::fetchNextBucket()
{
    if (m_buckets.isEmpty()) {
        fetchExtras();
        return;
    }
    const QString bucket = m_buckets.takeFirst();
    QUrlQuery q{{"timeBucket", bucket}, {"visibility", "timeline"}, {"withStacked", "true"}, {"withCoordinates", "true"}};
    if (m_withSize)
        q.addQueryItem(QStringLiteral("size"), QStringLiteral("MONTH"));
    json(QStringLiteral("GET"), QStringLiteral("/api/timeline/bucket?") + q.toString(QUrl::FullyEncoded), {}, [this, gen = m_generation](const QJsonValue &v, int) {
        if (gen != m_generation)
            return;
        const auto add = [this](const QString &id, bool image, const QString &created, double offset, const QString &duration,
                                const QString &city, const QString &country, const QJsonValue &lat, const QJsonValue &lon, double ratio,
                                const QString &visibility, bool trashed) {
            if (id.isEmpty() || trashed || (!visibility.isEmpty() && visibility != QLatin1String("timeline")))
                return;
            QDateTime at = QDateTime::fromString(created.left(19), Qt::ISODate);
            at.setTimeZone(QTimeZone::UTC);
            QJsonObject a{{"id", id}, {"at", double(at.toSecsSinceEpoch() + qint64(offset * 3600))}};
            if (!image) {
                a.insert(QStringLiteral("video"), true);
                const QStringList hms = duration.section(QLatin1Char('.'), 0, 0).split(QLatin1Char(':'));
                if (hms.size() == 3)
                    a.insert(QStringLiteral("seconds"), hms[0].toInt() * 3600 + hms[1].toInt() * 60 + hms[2].toInt());
            }
            if (!city.isEmpty())
                a.insert(QStringLiteral("city"), city);
            if (!country.isEmpty())
                a.insert(QStringLiteral("country"), country);
            if (lat.isDouble() && lon.isDouble() && (lat.toDouble() != 0 || lon.toDouble() != 0)) {
                a.insert(QStringLiteral("lat"), lat.toDouble());
                a.insert(QStringLiteral("lon"), lon.toDouble());
            }
            if (ratio > 0)
                a.insert(QStringLiteral("ratio"), ratio);
            m_fresh << a;
        };
        if (v.isObject()) {
            // Immich 1.133 and later: a column per field.
            const QJsonObject o = v.toObject();
            const auto col = [&](const char *k) { return o.value(QLatin1String(k)).toArray(); };
            const QJsonArray ids = col("id"), image = col("isImage"), created = col("fileCreatedAt"), offset = col("localOffsetHours"),
                             duration = col("duration"), city = col("city"), country = col("country"), lat = col("latitude"), lon = col("longitude"),
                             ratio = col("ratio"), visibility = col("visibility"), trashed = col("isTrashed");
            for (qsizetype i = 0; i < ids.size(); ++i)
                add(ids[i].toString(), image.at(i).toBool(true), created.at(i).toString(), offset.at(i).toDouble(), duration.at(i).toString(),
                    city.at(i).toString(), country.at(i).toString(), lat.at(i), lon.at(i), ratio.at(i).toDouble(), visibility.at(i).toString(),
                    trashed.at(i).toBool());
        } else {
            // Older: a list of assets.
            for (const QJsonValue &x : v.toArray()) {
                const QJsonObject a = x.toObject(), exif = a.value(QStringLiteral("exifInfo")).toObject();
                const QString localAt = a.value(QStringLiteral("localDateTime")).toString();
                QDateTime utc = QDateTime::fromString(a.value(QStringLiteral("fileCreatedAt")).toString().left(19), Qt::ISODate);
                QDateTime loc = QDateTime::fromString(localAt.left(19), Qt::ISODate);
                utc.setTimeZone(QTimeZone::UTC);
                loc.setTimeZone(QTimeZone::UTC);
                const double offset = localAt.isEmpty() ? 0 : double(utc.secsTo(loc)) / 3600;
                const double w = exif.value(QStringLiteral("exifImageWidth")).toDouble(), h = exif.value(QStringLiteral("exifImageHeight")).toDouble();
                add(a.value(QStringLiteral("id")).toString(), a.value(QStringLiteral("type")).toString() != QLatin1String("VIDEO"),
                    a.value(QStringLiteral("fileCreatedAt")).toString(), offset, a.value(QStringLiteral("duration")).toString(),
                    exif.value(QStringLiteral("city")).toString(), exif.value(QStringLiteral("country")).toString(),
                    exif.value(QStringLiteral("latitude")), exif.value(QStringLiteral("longitude")), h > 0 ? w / h : 0,
                    a.value(QStringLiteral("isArchived")).toBool() ? QStringLiteral("archive") : QString(), a.value(QStringLiteral("isTrashed")).toBool());
            }
        }
        fetchNextBucket();
    });
}

// People, albums and the near-copies, once the timeline is in.
void Moments::fetchExtras()
{
    std::sort(m_fresh.begin(), m_fresh.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value(QStringLiteral("at")).toDouble() > b.value(QStringLiteral("at")).toDouble(); });
    m_index = m_fresh;
    m_fresh.clear();
    auto left = std::make_shared<int>(3);
    const auto done = [this, left, gen = m_generation] {
        if (gen != m_generation || --*left > 0)
            return;
        saveIndex();
        rebuild();
        setBusy(false);
    };
    json(QStringLiteral("GET"), QStringLiteral("/api/people?withHidden=false"), {}, [this, done](const QJsonValue &v, int) {
        QVariantList people;
        for (const QJsonValue &p : v[QStringLiteral("people")].toArray())
            if (const QString name = p[QStringLiteral("name")].toString(); !name.isEmpty() && !p[QStringLiteral("isHidden")].toBool() && people.size() < 60)
                people << QVariantMap{{"id", p[QStringLiteral("id")].toString()}, {"title", name},
                                      {"cover", QStringLiteral("image://moments/person:%1/thumbnail").arg(p[QStringLiteral("id")].toString())}};
        if (!people.isEmpty() || v.isObject())
            m_people = people;
        done();
    });
    json(QStringLiteral("GET"), QStringLiteral("/api/albums"), {}, [this, done](const QJsonValue &v, int) {
        QVariantList albums;
        QList<QJsonValue> all;
        for (const QJsonValue &a : v.toArray())
            all << a;
        std::sort(all.begin(), all.end(), [](const QJsonValue &a, const QJsonValue &b) { return a[QStringLiteral("endDate")].toString() > b[QStringLiteral("endDate")].toString(); });
        for (const QJsonValue &a : all) {
            const int n = a[QStringLiteral("assetCount")].toInt();
            if (n <= 0)
                continue;
            albums << QVariantMap{{"id", a[QStringLiteral("id")].toString()}, {"title", a[QStringLiteral("albumName")].toString()},
                                  {"sub", n == 1 ? tr("1 photo or video") : tr("%1 photos and videos").arg(n)},
                                  {"cover", picture(a[QStringLiteral("albumThumbnailAssetId")].toString())}};
        }
        if (v.isArray())
            m_albums = albums;
        done();
    });
    // Near-copies: the first of each group stays.
    json(QStringLiteral("GET"), QStringLiteral("/api/duplicates"), {}, [this, done](const QJsonValue &v, int) {
        if (v.isArray()) {
            m_similar.clear();
            for (const QJsonValue &g : v.toArray()) {
                const QJsonArray assets = g[QStringLiteral("assets")].toArray();
                for (qsizetype i = 1; i < assets.size(); ++i)
                    m_similar.insert(assets[i][QStringLiteral("id")].toString());
            }
        }
        done();
    });
}

QVariantMap Moments::asset(const QJsonObject &a) const
{
    const QString id = a.value(QStringLiteral("id")).toString();
    const QString place = a.value(QStringLiteral("city")).toString();
    return {{"id", id}, {"video", a.value(QStringLiteral("video")).toBool()}, {"seconds", a.value(QStringLiteral("seconds")).toInt()},
            {"thumb", picture(id)}, {"big", picture(id, true)}, {"ratio", a.value(QStringLiteral("ratio")).toDouble(1.5)},
            {"when", QLocale(QLocale::English).toString(local(a), QStringLiteral("dddd d MMMM yyyy, HH:mm"))},
            {"place", QStringList({place, a.value(QStringLiteral("country")).toString()}).filter(QRegularExpression(QStringLiteral("."))).join(QStringLiteral(", "))}};
}

QString Moments::picture(const QString &id, bool big) const
{
    return id.isEmpty() ? QString() : QStringLiteral("image://moments/%1/%2").arg(id, big ? QStringLiteral("preview") : QStringLiteral("thumbnail"));
}

QString Moments::videoUrl(const QString &id) const
{
    if (id.startsWith(QLatin1String("nas:"))) {
        for (const QJsonObject &a : m_folder)
            if (a.value(QStringLiteral("id")).toString() == id)
                return QUrl::fromLocalFile(MomentsFolder::root() + QLatin1Char('/') + a.value(QStringLiteral("path")).toString()).toString();
        return {};
    }
    return m_server + QStringLiteral("/api/assets/%1/video/playback").arg(id);
}

QString Moments::authHeader() const
{
    return m_key.isEmpty() ? QStringLiteral("Authorization: Bearer ") + m_token : QStringLiteral("x-api-key: ") + m_key;
}

void Moments::addAuth(QNetworkRequest &r) const
{
    const QString key = m_tryKey.isEmpty() ? m_key : m_tryKey;
    if (!key.isEmpty())
        r.setRawHeader("x-api-key", key.toUtf8());
    else if (!m_token.isEmpty())
        r.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
}

// ---------------------------------------------------------------------------
// What the first page shows

QVariantList Moments::findTrips(const QList<QJsonObject> &index)
{
    // Home: where most days were spent, of the days we know where.
    QHash<QDate, QList<QJsonObject>> byDay;
    for (const QJsonObject &a : index)
        byDay[dayOf(a)] << a;
    QHash<QString, int> dayCity;
    QHash<QString, QPair<double, double>> where;
    for (auto it = byDay.cbegin(); it != byDay.cend(); ++it)
        if (const QString c = most(it.value(), "city"); !c.isEmpty())
            ++dayCity[c];
    QString home;
    int homeDays = 0;
    for (auto it = dayCity.cbegin(); it != dayCity.cend(); ++it)
        if (it.value() > homeDays)
            home = it.key(), homeDays = it.value();
    double homeLat = 0, homeLon = 0;
    int n = 0;
    for (const QJsonObject &a : index)
        if (a.value(QStringLiteral("city")).toString() == home && a.contains(QStringLiteral("lat")))
            homeLat += a.value(QStringLiteral("lat")).toDouble(), homeLon += a.value(QStringLiteral("lon")).toDouble(), ++n;
    if (n)
        homeLat /= n, homeLon /= n;
    // A day away: its photos were taken mostly far from home.
    const auto away = [&](const QList<QJsonObject> &day) {
        int far = 0, known = 0;
        for (const QJsonObject &a : day) {
            if (a.contains(QStringLiteral("lat")) && n) {
                ++known;
                if (km(homeLat, homeLon, a.value(QStringLiteral("lat")).toDouble(), a.value(QStringLiteral("lon")).toDouble()) > kAwayKm)
                    ++far;
            } else if (const QString c = a.value(QStringLiteral("city")).toString(); !c.isEmpty()) {
                ++known;
                if (c != home)
                    ++far;
            }
        }
        return known > 0 && far * 2 > known;
    };
    QList<QDate> days = byDay.keys();
    std::sort(days.begin(), days.end());
    QVariantList trips;
    QList<QDate> run;
    const auto close = [&] {
        if (run.isEmpty())
            return;
        QList<QJsonObject> items;
        for (const QDate &d : run)
            items += byDay.value(d);
        if (items.size() >= kTripLeast) {
            const QString city = most(items, "city"), country = most(items, "country");
            int inCity = 0;
            for (const QJsonObject &a : items)
                inCity += a.value(QStringLiteral("city")).toString() == city;
            // One place, or a country when it was more.
            const qint64 length = run.first().daysTo(run.last()) + 1;
            // Photos from the folder carry no place name: then when it was.
            const QString title = !city.isEmpty() && (inCity * 2 >= items.size() || country.isEmpty()) ? city : !country.isEmpty() ? country
                                : length == 1 ? tr("A day out in %1").arg(QLocale(QLocale::English).toString(run.first(), QStringLiteral("MMMM yyyy")))
                                              : tr("A trip in %1").arg(QLocale(QLocale::English).toString(run.first(), QStringLiteral("MMMM yyyy")));
            QStringList sub;
            if (title != country && !country.isEmpty())
                sub << country;
            sub << (length == 1 ? tr("1 day") : tr("%1 days").arg(length)) << counted(items);
            // Its cover: a photo from the middle of the best-filled day.
            QDate best = run.first();
            for (const QDate &d : run)
                if (byDay.value(d).size() > byDay.value(best).size())
                    best = d;
            const QList<QJsonObject> &bestDay = byDay[best];
            QString cover;
            for (qsizetype i = 0; i < bestDay.size() && cover.isEmpty(); ++i)
                if (!bestDay[(i + bestDay.size() / 2) % bestDay.size()].value(QStringLiteral("video")).toBool())
                    cover = bestDay[(i + bestDay.size() / 2) % bestDay.size()].value(QStringLiteral("id")).toString();
            trips.prepend(QVariantMap{{"key", run.first().toString(Qt::ISODate) + QLatin1Char('_') + run.last().toString(Qt::ISODate)},
                                      {"title", title}, {"sub", sub.join(QStringLiteral(" · "))}, {"cover", cover}, {"days", length}});
        }
        run.clear();
    };
    for (const QDate &d : days) {
        if (!away(byDay.value(d))) {
            close();
            continue;
        }
        // One day at home in between still counts as the same trip.
        if (!run.isEmpty() && run.last().daysTo(d) > 2)
            close();
        run << d;
    }
    close();
    return trips;
}

void Moments::rebuild()
{
    m_all = m_index + m_folder;
    std::sort(m_all.begin(), m_all.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value(QStringLiteral("at")).toDouble() > b.value(QStringLiteral("at")).toDouble(); });
    QList<QJsonObject> shown;
    for (const QJsonObject &a : std::as_const(m_all))
        if (!m_hideSimilar || !m_similar.contains(a.value(QStringLiteral("id")).toString()))
            shown << a;
    // Months.
    m_months.clear();
    QString last;
    for (const QJsonObject &a : shown) {
        const QDate d = dayOf(a);
        const QString key = d.toString(QStringLiteral("yyyy-MM"));
        if (key != last) {
            m_months << QVariantMap{{"key", key}, {"title", monthTitle(d)}, {"count", 0}, {"cover", QString()}};
            last = key;
        }
        QVariantMap m = m_months.last().toMap();
        m[QStringLiteral("count")] = m.value(QStringLiteral("count")).toInt() + 1;
        if (m.value(QStringLiteral("cover")).toString().isEmpty() && !a.value(QStringLiteral("video")).toBool())
            m[QStringLiteral("cover")] = picture(a.value(QStringLiteral("id")).toString());
        m_months.last() = m;
    }
    for (QVariant &m : m_months) {
        QVariantMap x = m.toMap();
        const int c = x.value(QStringLiteral("count")).toInt();
        x[QStringLiteral("sub")] = c == 1 ? tr("1 photo or video") : tr("%1 photos and videos").arg(c);
        m = x;
    }
    // On this day, in earlier years: a few days either side is fine.
    m_onThisDay.clear();
    const QDate today = QDate::currentDate();
    QMap<int, QList<QJsonObject>> years;
    for (const QJsonObject &a : shown) {
        const QDate d = dayOf(a);
        if (d.year() < today.year() && d.month() == today.month() && qAbs(d.day() - today.day()) <= 1)
            years[d.year()] << a;
    }
    for (auto it = years.cend(); it != years.cbegin();) {
        --it;
        const QList<QJsonObject> &items = it.value();
        if (items.size() < 3)
            continue;
        const int ago = today.year() - it.key();
        QStringList ids;
        QString cover;
        for (const QJsonObject &a : items) {
            ids << a.value(QStringLiteral("id")).toString();
            if (cover.isEmpty() && !a.value(QStringLiteral("video")).toBool())
                cover = a.value(QStringLiteral("id")).toString();
        }
        const QString place = most(items, "city");
        m_onThisDay << QVariantMap{{"title", ago == 1 ? tr("1 year ago") : tr("%1 years ago").arg(ago)},
                                   {"sub", (place.isEmpty() ? QString() : place + QStringLiteral(", ")) + QLocale(QLocale::English).toString(dayOf(items.first()), QStringLiteral("d MMMM yyyy"))},
                                   {"cover", picture(cover.isEmpty() ? ids.first() : cover, true)}, {"key", ids.join(QLatin1Char(','))}};
    }
    m_trips.clear();
    for (QVariant &t : findTrips(shown)) {
        QVariantMap x = t.toMap();
        x[QStringLiteral("cover")] = picture(x.value(QStringLiteral("cover")).toString(), true);
        m_trips << x;
    }
    emit indexChanged();
}

// ---------------------------------------------------------------------------
// A set of them

QVariantMap Moments::grouped(const QString &title, const QString &sub, QList<QJsonObject> items, bool byMonth, bool newestFirst) const
{
    // A day, a trip or an album reads as a story, from the start; a person's
    // photos start with the newest, like the timeline.
    std::sort(items.begin(), items.end(), [newestFirst](const QJsonObject &a, const QJsonObject &b) {
        const double x = a.value(QStringLiteral("at")).toDouble(), y = b.value(QStringLiteral("at")).toDouble();
        return newestFirst ? x > y : x < y;
    });
    QVariantList days, all;
    QDate current;
    QList<QJsonObject> day;
    const auto close = [&] {
        if (day.isEmpty())
            return;
        QVariantList shown;
        for (const QJsonObject &a : day)
            shown << asset(a);
        const QString place = most(day, "city");
        days << QVariantMap{{"title", (byMonth ? monthTitle(current) : dayTitle(current)) + (place.isEmpty() || byMonth ? QString() : QStringLiteral(" · ") + place)},
                            {"sub", counted(day)}, {"items", shown}};
        day.clear();
    };
    // A person or an album spans years: a month at a time reads better.
    const auto same = [byMonth](const QDate &a, const QDate &b) { return byMonth ? a.year() == b.year() && a.month() == b.month() : a == b; };
    for (const QJsonObject &a : items) {
        if (!current.isValid() || !same(dayOf(a), current)) {
            close();
            current = dayOf(a);
        }
        day << a;
        all << asset(a);
    }
    close();
    return {{"title", title}, {"sub", sub.isEmpty() ? counted(items) : sub}, {"days", days}, {"items", all}};
}

void Moments::list(const QString &kind, const QString &key)
{
    QList<QJsonObject> items;
    const auto shown = [this](const QJsonObject &a) { return !m_hideSimilar || !m_similar.contains(a.value(QStringLiteral("id")).toString()); };
    if (kind == QLatin1String("month") || kind == QLatin1String("day") || kind == QLatin1String("trip")) {
        const QDate from = kind == QLatin1String("month") ? QDate::fromString(key + QStringLiteral("-01"), Qt::ISODate)
                         : QDate::fromString(key.section(QLatin1Char('_'), 0, 0), Qt::ISODate);
        const QDate to = kind == QLatin1String("month") ? from.addMonths(1).addDays(-1) : kind == QLatin1String("day") ? from
                       : QDate::fromString(key.section(QLatin1Char('_'), 1), Qt::ISODate);
        for (const QJsonObject &a : std::as_const(m_all))
            if (const QDate d = dayOf(a); d >= from && d <= to && shown(a))
                items << a;
        QString title = kind == QLatin1String("month") ? monthTitle(from) : dayTitle(from), sub;
        if (kind == QLatin1String("trip"))
            for (const QVariant &t : std::as_const(m_trips))
                if (t.toMap().value(QStringLiteral("key")) == key) {
                    title = t.toMap().value(QStringLiteral("title")).toString();
                    sub = QLocale(QLocale::English).toString(from, QStringLiteral("d MMMM")) + QStringLiteral(" to ")
                        + QLocale(QLocale::English).toString(to, QStringLiteral("d MMMM yyyy")) + QStringLiteral(" · ") + counted(items);
                }
        emit listReady(kind, key, grouped(title, sub, items));
        return;
    }
    if (kind == QLatin1String("ids")) {
        const QStringList ids = key.split(QLatin1Char(','));
        const QSet<QString> want(ids.cbegin(), ids.cend());
        for (const QJsonObject &a : std::as_const(m_all))
            if (want.contains(a.value(QStringLiteral("id")).toString()))
                items << a;
        emit listReady(kind, key, grouped(items.isEmpty() ? QString() : tr("On this day in %1").arg(dayOf(items.first()).year()), {}, items));
        return;
    }
    // A person or an album: Immich says which.
    const auto fromIds = [this, kind, key, shown](const QStringList &ids, const QString &title) {
        const QSet<QString> want(ids.cbegin(), ids.cend());
        QList<QJsonObject> found;
        for (const QJsonObject &a : std::as_const(m_all))
            if (want.contains(a.value(QStringLiteral("id")).toString()) && shown(a))
                found << a;
        emit listReady(kind, key, grouped(title, {}, found, true, kind == QLatin1String("person")));
    };
    if (kind == QLatin1String("album")) {
        QString name;
        for (const QVariant &a : std::as_const(m_albums))
            if (a.toMap().value(QStringLiteral("id")) == key)
                name = a.toMap().value(QStringLiteral("title")).toString();
        json(QStringLiteral("GET"), QStringLiteral("/api/albums/") + key, {}, [this, kind, key, fromIds, name](const QJsonValue &v, int status) {
            if (status != 200)
                return emit listReady(kind, key, unreachable(name, status));
            QStringList ids;
            for (const QJsonValue &a : v[QStringLiteral("assets")].toArray())
                ids << a[QStringLiteral("id")].toString();
            fromIds(ids, v[QStringLiteral("albumName")].toString());
        });
    } else if (kind == QLatin1String("person")) {
        QString name;
        for (const QVariant &p : std::as_const(m_people))
            if (p.toMap().value(QStringLiteral("id")) == key)
                name = p.toMap().value(QStringLiteral("title")).toString();
        // Immich answers a page at a time: all pages, up to 20,000 photos.
        auto ids = std::make_shared<QStringList>();
        auto page = std::make_shared<std::function<void(int)>>();
        *page = [this, kind, ids, page, fromIds, name, key](int n) {
            json(QStringLiteral("POST"), QStringLiteral("/api/search/metadata"), {{"personIds", QJsonArray{key}}, {"size", 1000}, {"page", n}},
                 [this, kind, key, ids, page, fromIds, name, n](const QJsonValue &v, int status) {
                if (status != 200) {
                    *page = nullptr;
                    return emit listReady(kind, key, unreachable(name, status));
                }
                const QJsonValue found = v[QStringLiteral("assets")];
                for (const QJsonValue &a : found[QStringLiteral("items")].toArray())
                    *ids << a[QStringLiteral("id")].toString();
                const QJsonValue next = found[QStringLiteral("nextPage")];
                if (!next.isNull() && !next.isUndefined() && n < 20) {
                    (*page)(n + 1);
                } else {
                    fromIds(*ids, name);
                    *page = nullptr;        // lets go of itself
                }
            });
        };
        (*page)(1);
    }
}

// A person or an album when Immich can't be asked: say so, instead of an empty page.
QVariantMap Moments::unreachable(const QString &title, int status) const
{
    const QString why = status < 0 ? tr("Immich didn't answer, so these can't be shown now. They will be when it's back.")
                                   : tr("Immich didn't give these (%1). Try again in a moment.").arg(status);
    return {{"title", title}, {"sub", why}, {"days", QVariantList()}, {"items", QVariantList()}};
}

void Moments::details(const QString &id)
{
    if (id.startsWith(QLatin1String("nas:"))) {
        for (const QJsonObject &a : std::as_const(m_folder))
            if (a.value(QStringLiteral("id")).toString() == id) {
                const QString path = a.value(QStringLiteral("path")).toString();
                QTimer::singleShot(0, this, [this, id, a, path] {
                    emit detailsReady(id, {{"camera", a.value(QStringLiteral("camera")).toString()}, {"name", path.section(QLatin1Char('/'), -1)},
                                           {"from", tr("the shared folder")}, {"people", QString()},
                                           {"place", QStringList({a.value(QStringLiteral("city")).toString(), a.value(QStringLiteral("country")).toString()})
                                                         .filter(QRegularExpression(QStringLiteral("."))).join(QStringLiteral(", "))}});
                });
            }
        return;
    }
    json(QStringLiteral("GET"), QStringLiteral("/api/assets/") + id, {}, [this, id](const QJsonValue &v, int) {
        const QJsonObject exif = v[QStringLiteral("exifInfo")].toObject();
        QStringList people;
        for (const QJsonValue &p : v[QStringLiteral("people")].toArray())
            if (const QString name = p[QStringLiteral("name")].toString(); !name.isEmpty())
                people << name;
        QStringList place;
        for (const char *k : {"city", "state", "country"})
            if (const QString s = exif.value(QLatin1String(k)).toString(); !s.isEmpty() && !place.contains(s))
                place << s;
        const QString camera = QStringList({exif.value(QStringLiteral("make")).toString(), exif.value(QStringLiteral("model")).toString()})
                                   .filter(QRegularExpression(QStringLiteral("."))).join(QLatin1Char(' '));
        emit detailsReady(id, {{"place", place.join(QStringLiteral(", "))}, {"people", people.join(QStringLiteral(", "))},
                               {"camera", camera}, {"name", v[QStringLiteral("originalFileName")].toString()}, {"from", QStringLiteral("Immich")}});
    });
}

// ---------------------------------------------------------------------------
// The shared folder on the NAS

QString Moments::shareState() const
{
    const QString set = qEnvironmentVariable("REEL_SHARE_STATE");
    return set.isEmpty() ? QStringLiteral("/var/lib/reely-share") : set;
}

void Moments::setFolder(const QString &state, const QString &message)
{
    m_folderState = state;
    m_folderMessage = message;
    emit folderChanged();
}

void Moments::connectFolder(const QString &share, const QString &user, const QString &password)
{
    if (share.trimmed().isEmpty())
        return setFolder(QStringLiteral("failed"), tr("Type the folder's address first, for example //nas/Family."));
    m_folderAsked = QStringLiteral("m%1").arg(QDateTime::currentMSecsSinceEpoch());
    const QByteArray request = QJsonDocument(QJsonObject{{"id", m_folderAsked}, {"action", "connect"}, {"share", share.trimmed()},
                                                         {"user", user.trimmed()}, {"password", password}}).toJson(QJsonDocument::Compact);
    QFile f(shareState() + QStringLiteral("/inbox/request"));
    if (!f.open(QIODevice::WriteOnly) || f.write(request) != request.size())
        return setFolder(QStringLiteral("failed"), tr("This box can't connect a shared folder yet. Run sudo reely-setup once, then try again."));
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.close();
    setFolder(QStringLiteral("connecting"));
    m_folderWait.setProperty("ticks", 0);
    m_folderWait.start();
}

void Moments::forgetFolder()
{
    if (m_folderStop)
        *m_folderStop = true;
    m_folderAsked = QStringLiteral("m%1").arg(QDateTime::currentMSecsSinceEpoch());
    QFile f(shareState() + QStringLiteral("/inbox/request"));
    if (f.open(QIODevice::WriteOnly))
        f.write(QJsonDocument(QJsonObject{{"id", m_folderAsked}, {"action", "forget"}}).toJson(QJsonDocument::Compact));
    QSettings().remove(QStringLiteral("moments/folder"));
    m_folderShare.clear();
    m_folder.clear();
    m_folderProgress.clear();
    QFile::remove(MomentsFolder::cacheFile());
    saveIndex();
    rebuild();
    setFolder({});
    emit accountChanged();
}

void Moments::readFolder()
{
    if (m_folderReading || m_folderShare.isEmpty())
        return;
    m_folderReading = true;
    m_folderStop = std::make_shared<std::atomic_bool>(false);
    m_folderProgress = tr("Looking at the files…");
    emit folderChanged();
    QPointer<Moments> self(this);
    auto stop = m_folderStop;
    QThread *t = QThread::create([self, stop] {
        const auto progress = [self](int done, int all) {
            QMetaObject::invokeMethod(self, [self, done, all] {
                if (!self)
                    return;
                const QLocale l(QLocale::English);
                self->m_folderProgress = tr("Reading %1 of %2…").arg(l.toString(done), l.toString(all));
                emit self->folderChanged();
            }, Qt::QueuedConnection);
        };
        QList<MomentsFolder::Found> copies;
        const QList<MomentsFolder::Found> kept = MomentsFolder::withoutCopies(MomentsFolder::scan(MomentsFolder::root(), progress, *stop), &copies);
        QVariantList found;
        // Their places by name, from the list built into reely, only when some have a spot.
        std::unique_ptr<MomentsPlaces> places;
        if (std::any_of(kept.cbegin(), kept.cend(), [](const MomentsFolder::Found &f) { return f.located; }))
            places = std::make_unique<MomentsPlaces>();
        for (const MomentsFolder::Found &f : kept) {
            QVariantMap m{{"id", QStringLiteral("nas:") + f.sha1}, {"sha1", f.sha1}, {"path", f.path}, {"at", f.at}, {"video", f.video},
                          {"seconds", f.seconds}, {"lat", f.lat}, {"lon", f.lon}, {"located", f.located}, {"ratio", f.ratio},
                          {"camera", f.camera}, {"copies", int(copies.size())}};
            if (QString city, country; f.located && places && places->nearest(f.lat, f.lon, city, country))
                m.insert(QStringLiteral("city"), city), m.insert(QStringLiteral("country"), country);
            found << m;
        }
        if (!*stop)
            QMetaObject::invokeMethod(self, [self, found] { if (self) self->folderRead(found); }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    connect(t, &QThread::finished, this, [this] { m_folderReading = false; });
    t->start(QThread::LowPriority);
}

void Moments::folderRead(const QVariantList &found)
{
    QList<QJsonObject> todo;
    for (const QVariant &v : found) {
        const QVariantMap m = v.toMap();
        QJsonObject a{{"id", m.value("id").toString()}, {"sha1", m.value("sha1").toString()}, {"path", m.value("path").toString()},
                      {"at", m.value("at").toDouble()}, {"nas", true}};
        if (m.value("video").toBool()) {
            a.insert(QStringLiteral("video"), true);
            a.insert(QStringLiteral("seconds"), m.value("seconds").toInt());
        }
        if (m.value("located").toBool()) {
            a.insert(QStringLiteral("lat"), m.value("lat").toDouble());
            a.insert(QStringLiteral("lon"), m.value("lon").toDouble());
        }
        for (const char *k : {"city", "country"})
            if (const QString name = m.value(QLatin1String(k)).toString(); !name.isEmpty())
                a.insert(QLatin1String(k), name);
        if (m.value("ratio").toDouble() > 0)
            a.insert(QStringLiteral("ratio"), m.value("ratio").toDouble());
        if (!m.value("camera").toString().isEmpty())
            a.insert(QStringLiteral("camera"), m.value("camera").toString());
        todo << a;
    }
    m_folderProgress = found.isEmpty() ? QString() : found.first().toMap().value("copies").toString();
    checkWithImmich({}, todo);
}

// What Immich has already stays out: the same file (its SHA-1, which Immich
// knows), or the same moment, to the second.
void Moments::checkWithImmich(QList<QJsonObject> left, const QList<QJsonObject> &todo)
{
    const auto finish = [this](const QList<QJsonObject> &kept, int all) {
        QSet<qint64> moments;
        for (const QJsonObject &a : std::as_const(m_index))
            moments.insert(qint64(a.value(QStringLiteral("at")).toDouble()) * 2 + a.value(QStringLiteral("video")).toBool());
        m_folder.clear();
        for (const QJsonObject &a : kept)
            if (!moments.contains(qint64(a.value(QStringLiteral("at")).toDouble()) * 2 + a.value(QStringLiteral("video")).toBool()))
                m_folder << a;
        const QLocale l(QLocale::English);
        const int inImmich = all - int(m_folder.size());
        m_folderProgress = all == 0 ? tr("No photos or videos in it")
                         : inImmich > 0 ? tr("%1 photos and videos, %2 of them already in Immich").arg(l.toString(all), l.toString(inImmich))
                                        : tr("%1 photos and videos").arg(l.toString(all));
        saveIndex();
        rebuild();
        emit folderChanged();
    };
    if (!signedIn() || todo.isEmpty())
        return finish(left + todo, int(left.size() + todo.size()));
    // 500 at a time.
    const QList<QJsonObject> now = todo.mid(0, 500), later = todo.mid(500);
    QJsonArray ask;
    for (const QJsonObject &a : now)
        ask.append(QJsonObject{{"id", a.value(QStringLiteral("id"))}, {"checksum", a.value(QStringLiteral("sha1"))}});
    json(QStringLiteral("POST"), QStringLiteral("/api/assets/bulk-upload-check"), {{"assets", ask}}, [this, left, now, later, finish](const QJsonValue &v, int) mutable {
        QSet<QString> known;
        for (const QJsonValue &r : v[QStringLiteral("results")].toArray())
            if (r[QStringLiteral("action")].toString() == QLatin1String("reject") && r[QStringLiteral("reason")].toString() == QLatin1String("duplicate"))
                known.insert(r[QStringLiteral("id")].toString());
        for (const QJsonObject &a : now)
            if (!known.contains(a.value(QStringLiteral("id")).toString()))
                left << a;
        if (later.isEmpty()) {
            const int all = int(left.size() + known.size() + property("knownSoFar").toInt());
            setProperty("knownSoFar", 0);
            finish(left, all);
        } else {
            setProperty("knownSoFar", property("knownSoFar").toInt() + int(known.size()));
            checkWithImmich(left, later);
        }
    });
}
