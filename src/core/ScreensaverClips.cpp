#include "ScreensaverClips.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QMap>
#include <QStandardPaths>
#include <QTimer>
#include <QStorageInfo>
#include <QUrl>

#ifdef REEL_WEB
#include "../web/WebServer.h"
#endif

namespace {

const QStringList kVideoSuffixes = {
    QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mov"), QStringLiteral("mkv"),
    QStringLiteral("webm"), QStringLiteral("avi"), QStringLiteral("ts"), QStringLiteral("m2ts"),
    QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("wmv"),
};
constexpr qint64 kSpareBytes = 512LL * 1024 * 1024; // never fill the disk to the brim
constexpr qint64 kGuessBytes = 450LL * 1024 * 1024; // an aerial whose size isn't known yet
constexpr int kTimeoutMs = 60000;                    // no data for this long: stop
constexpr qint64 kCatalogueMax = 16 * 1024 * 1024;  // the catalogue tar is well under 1 MB
constexpr int kSizeChecks = 4;                       // size checks at a time

// Apple's catalogue, as Apple TVs on tvOS 26 fetch it (the same file at two
// addresses; tried in order). Feed list:
// https://gist.github.com/theothernt/57a51cade0c12c407f48a5121e0939d5
const QStringList kCatalogueUrls = {
    QStringLiteral("https://sylvan.apple.com/itunes-assets/Aerials126/v4/c0/45/d9/"
                   "c045d9d0-9606-1535-62fe-189edb4f79eb/resources-atv-23J-2.tar"),
    QStringLiteral("https://sylvan.apple.com/Aerials/resources-atv-23J-2.tar"),
};

// sylvan.apple.com's chain ends in "Apple Root CA", which Debian doesn't
// ship. Instead of trusting anything, reely accepts exactly a chain that
// contains Apple's "Apple Server Authentication CA" (this SHA-256), and only
// when the one complaint is the missing root: a wrong name, an expired or
// a forged certificate still fail.
const QByteArray kAppleCaSha256 = QByteArrayLiteral(
    "efd0c3352e8f5cc6c7678a5cb48370c341db58d39fc0569d5e106f02c4fcaceb");

QString partName(const QString &file) { return QLatin1Char('.') + file + QStringLiteral(".part"); }
QString uploadName(const QString &file) { return QLatin1Char('.') + file + QStringLiteral(".upload"); }

// The groups the web page offers, in its order.
struct Group { const char *id; const char *name; };
const Group kGroups[] = {
    {"cities", "Cities"},
    {"nature", "Nature and coasts"},
    {"sea", "Under the sea"},
    {"space", "Earth from space"},
};

// The earlier NASA set (0.23.0): no longer offered, but named and
// removable while its files are on a box.
struct OldFile { const char *file; const char *name; };
const OldFile kNasaFiles[] = {
    {"nasa-earth-views.mov", "Earth from the space station"},
    {"nasa-station-over-earth.mov", "The space station over Earth"},
    {"nasa-africa-middle-east.mov", "Africa and the Middle East"},
    {"nasa-aurora-asia-guam.mov", "Southern lights over Asia and Guam"},
    {"nasa-aurora-australia-new-zealand.mov", "Southern lights over Australia and New Zealand"},
    {"nasa-aurora-indian-ocean.mov", "Southern lights over the Indian Ocean"},
    {"nasa-aurora-madagascar.mov", "Southern lights near Madagascar"},
    {"nasa-aurora-americas.mov", "Southern lights, the Americas"},
    {"nasa-cuba-bahamas.mov", "Cuba and the Bahamas"},
    {"nasa-hurricane-irene.mov", "Hurricane Irene"},
    {"nasa-california-hudson-bay.mov", "Southern California to Hudson Bay"},
    {"nasa-tropical-storm-lee.mov", "Tropical Storm Lee"},
};

const char *nasaName(const QString &file)
{
    for (const OldFile &f : kNasaFiles)
        if (file == QLatin1String(f.file))
            return f.name;
    return nullptr;
}

QString fileForId(const QString &id)
{
    QString safe = id.toLower();
    safe.remove(QRegularExpression(QStringLiteral("[^0-9a-z]")));
    return QStringLiteral("apple-%1.mov").arg(safe.left(12));
}

// A member of a tar archive, by its file name (anywhere in the archive) or
// the end of its path.
QByteArray tarMember(const QByteArray &tar, const QString &name)
{
    qint64 pos = 0;
    while (pos + 512 <= tar.size()) {
        const char *h = tar.constData() + pos;
        if (h[0] == 0)
            break; // the end blocks
        const QString member = QString::fromUtf8(QByteArray(h, 100).constData());
        const QString prefix = QString::fromUtf8(QByteArray(h + 345, 155).constData());
        bool ok = false;
        const qint64 size = QByteArray(h + 124, 12).trimmed().replace('\0', "").toLongLong(&ok, 8);
        if (!ok || size < 0)
            return {};
        const char type = h[156];
        const QString full = prefix.isEmpty() ? member : prefix + QLatin1Char('/') + member;
        if ((type == '0' || type == 0) && (QFileInfo(full).fileName() == name || (name.contains(QLatin1Char('/')) && full.endsWith(QLatin1Char('/') + name))))
            return tar.mid(pos + 512, size);
        pos += 512 + (size + 511) / 512 * 512;
    }
    return {};
}

} // namespace

ScreensaverClips::ScreensaverClips(QObject *parent)
    : QObject(parent)
    , m_catalogueUrls(kCatalogueUrls)
    , m_pinnedCa(kAppleCaSha256)
{
    loadCache();
#ifdef REEL_WEB
    WebServer::setScreensaver(this);
#endif
    // A list from before the places were in it: once more, when the box has
    // settled down and is online.
    if (m_oldList && !m_aerials.isEmpty())
        QTimer::singleShot(45000, this, [this] { refreshCatalogue(false); });
}

ScreensaverClips::~ScreensaverClips()
{
#ifdef REEL_WEB
    if (WebServer::screensaver() == this)
        WebServer::setScreensaver(nullptr);
#endif
    if (m_reply)
        m_reply->abort();
}

QNetworkAccessManager *ScreensaverClips::net()
{
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    return m_net;
}

QString ScreensaverClips::folder() const
{
    const QString f = m_folder.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/screensaver")
        : m_folder;
    QDir().mkpath(f);
    return f;
}

void ScreensaverClips::setFolder(const QString &folder)
{
    m_folder = folder;
    m_aerials.clear();
    m_catalogueAt = {};
    loadCache();
}

QString ScreensaverClips::path(const QString &file) const
{
    return folder() + QLatin1Char('/') + file;
}

// A plain file name with a video's ending: no folders, nothing hidden.
bool ScreensaverClips::fileNameOk(const QString &file)
{
    if (file.isEmpty() || file.size() > 150 || file.startsWith(QLatin1Char('.'))
        || file.contains(QLatin1Char('/')) || file.contains(QLatin1Char('\\')))
        return false;
    for (const QChar c : file)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            return false;
    return kVideoSuffixes.contains(QFileInfo(file).suffix().toLower());
}

// ---------------------------------------------------------------------------
// Apple's catalogue

// Which group an aerial goes in. Apple's "scene" when it says (tvOS 26 has
// "space"; others may follow), otherwise its name: Apple's space shots
// are the "GMT…"/ISS films, the cities and sea creatures have names.
QString ScreensaverClips::groupOf(const QString &scene, const QString &label, const QString &url)
{
    const QString s = scene.toLower(), l = label.toLower();
    if (s.contains(QLatin1String("space")) || url.contains(QLatin1String("comp_GMT"))
        || url.contains(QLatin1String("_ISS_")) || l.contains(QLatin1String("from space")))
        return QStringLiteral("space");
    if (s.contains(QLatin1String("city")) || s.contains(QLatin1String("urban")))
        return QStringLiteral("cities");
    if (s.contains(QLatin1String("sea")) || s.contains(QLatin1String("under")) || s.contains(QLatin1String("ocean")))
        return QStringLiteral("sea");
    if (!s.isEmpty())
        return QStringLiteral("nature");
    static const QRegularExpression sea(QStringLiteral(
        "\\b(jell(y|ies)|coral|reef|dolphins?|sharks?|whales?|seals?|kelp|rays|barracuda|jacks|"
        "bumpheads|sea stars|fish|turtles?|octopus|underwater|waves)\\b"));
    static const QRegularExpression city(QStringLiteral(
        "\\b(dubai|hong kong|san francisco|los angeles|new york|london|tokyo|seoul|paris|"
        "singapore|shanghai|chicago|miami|las vegas|sydney|city|skyline|downtown)\\b"));
    if (sea.match(l).hasMatch())
        return QStringLiteral("sea");
    if (city.match(l).hasMatch())
        return QStringLiteral("cities");
    return QStringLiteral("nature");
}

QHash<QString, QString> ScreensaverClips::strings(const QByteArray &b)
{
    // Only what such a file has: one dictionary of texts. Anything odd: nothing.
    QHash<QString, QString> out;
    if (!b.startsWith("bplist00") || b.size() < 40)
        return out;
    const auto number = [&b](qint64 at, int size) -> qint64 {
        if (at < 0 || size < 1 || size > 8 || at + size > b.size())
            return -1;
        quint64 n = 0;
        for (int i = 0; i < size; ++i)
            n = n << 8 | quint8(b.at(at + i));
        return n > quint64(b.size()) * 8 ? -1 : qint64(n);
    };
    const qint64 end = b.size() - 32;
    const int offsetSize = quint8(b.at(end + 6)), refSize = quint8(b.at(end + 7));
    const qint64 count = number(end + 8, 8), top = number(end + 16, 8), table = number(end + 24, 8);
    if (count < 1 || top < 0 || top >= count || table < 8)
        return out;
    const auto place = [&](qint64 object) { return object < 0 || object >= count ? -1 : number(table + object * offsetSize, offsetSize); };
    // Where an object's contents start, and how many there are.
    const auto open = [&](qint64 at, int kind) -> std::pair<qint64, qint64> {
        if (at < 0 || at >= end || quint8(b.at(at)) >> 4 != kind)
            return {-1, 0};
        const int low = quint8(b.at(at)) & 15;
        if (low < 15)
            return {at + 1, low};
        if (at + 1 >= end || quint8(b.at(at + 1)) >> 4 != 1)
            return {-1, 0};
        const int size = 1 << (quint8(b.at(at + 1)) & 3);
        return {at + 2 + size, number(at + 2, size)};
    };
    const auto text = [&](qint64 object) -> QString {
        const qint64 at = place(object);
        if (const auto [from, n] = open(at, 5); from >= 0 && n >= 0 && from + n <= end)
            return QString::fromLatin1(b.constData() + from, n);
        if (const auto [from, n] = open(at, 6); from >= 0 && n >= 0 && from + n * 2 <= end) {
            QString t;
            for (qint64 i = 0; i < n; ++i)
                t += QChar(quint16(quint8(b.at(from + i * 2)) << 8 | quint8(b.at(from + i * 2 + 1))));
            return t;
        }
        return {};
    };
    const auto [from, n] = open(place(top), 13);
    if (from < 0 || n < 0 || from + n * 2 * refSize > end)
        return out;
    for (qint64 i = 0; i < n; ++i)
        out.insert(text(number(from + i * refSize, refSize)), text(number(from + (n + i) * refSize, refSize)));
    return out;
}

QVariantList ScreensaverClips::parseCatalogue(const QByteArray &tar)
{
    const QHash<QString, QString> texts = strings(tarMember(tar, QStringLiteral("en.lproj/Localizable.nocache.strings")));
    const QByteArray json = tarMember(tar, QStringLiteral("entries.json"));
    const QJsonArray assets = QJsonDocument::fromJson(json).object().value(QStringLiteral("assets")).toArray();
    QVariantList out;
    QSet<QString> seen;
    for (const QJsonValue &v : assets) {
        const QJsonObject a = v.toObject();
        const QString id = a.value(QStringLiteral("id")).toString();
        // 1080p H.264: what every box plays smoothly (the others are HEVC).
        const QString url = a.value(QStringLiteral("url-1080-H264")).toString();
        if (id.isEmpty() || seen.contains(id) || !url.startsWith(QLatin1String("https://")))
            continue;
        seen.insert(id);
        QString name = a.value(QStringLiteral("accessibilityLabel")).toString().trimmed();
        if (name.isEmpty())
            name = QStringLiteral("Apple aerial");
        QMap<int, QString> views;
        const QJsonObject points = a.value(QStringLiteral("pointsOfInterest")).toObject();
        for (auto p = points.begin(); p != points.end(); ++p)
            if (const QString t = texts.value(p.value().toString()).simplified(); !t.isEmpty())
                views.insert(p.key().toInt(), t);
        QVariantList places;
        for (auto p = views.cbegin(); p != views.cend(); ++p)
            places.append(QVariant(QVariantList{p.key(), p.value()}));
        out.append(QVariantMap{
            {"id", id},
            {"places", places},
            {"name", name},
            {"group", groupOf(a.value(QStringLiteral("scene")).toString(), name, url)},
            {"time", a.value(QStringLiteral("timeOfDay")).toString()},
            {"url", url},
        });
    }
    return out;
}

void ScreensaverClips::loadCache()
{
    QFile f(path(QStringLiteral(".apple-aerials.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_oldList = !o.contains(QStringLiteral("places"));
    m_catalogueAt = QDateTime::fromString(o.value(QStringLiteral("at")).toString(), Qt::ISODate);
    for (const QJsonValue &v : o.value(QStringLiteral("aerials")).toArray()) {
        const QJsonObject a = v.toObject();
        Aerial x{a.value("id").toString(), a.value("name").toString(), a.value("group").toString(),
                 a.value("time").toString(), a.value("url").toString(), {},
                 a.value("bytes").toInteger(-1)};
        x.places = a.value("places").toArray().toVariantList();
        x.file = fileForId(x.id);
        if (!x.id.isEmpty() && x.url.startsWith(QLatin1String("https://")))
            m_aerials.append(x);
    }
}

void ScreensaverClips::saveCache() const
{
    QJsonArray list;
    for (const Aerial &a : m_aerials)
        list.append(QJsonObject{{"id", a.id}, {"name", a.name}, {"group", a.group},
                                {"time", a.time}, {"url", a.url}, {"bytes", a.bytes},
                                {"places", QJsonArray::fromVariantList(a.places)}});
    QSaveFile f(path(QStringLiteral(".apple-aerials.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"at", m_catalogueAt.toString(Qt::ISODate)}, {"places", true}, {"aerials", list}})
                    .toJson(QJsonDocument::Compact));
        f.commit();
    }
}

void ScreensaverClips::refreshCatalogue(bool force)
{
    if (m_catalogueLoading || m_catalogueUrls.isEmpty())
        return;
    if (!force && !m_oldList && !m_aerials.isEmpty() && m_catalogueAt.isValid()
        && m_catalogueAt.secsTo(QDateTime::currentDateTimeUtc()) < 7 * 24 * 3600)
        return;
    if (!force && !m_catalogueError.isEmpty() && m_catalogueAt.isValid()
        && m_catalogueAt.secsTo(QDateTime::currentDateTimeUtc()) < 600)
        return; // failed a moment ago: don't ask at every page refresh
    m_catalogueLoading = true;
    m_catalogueError.clear();
    fetchCatalogue(0);
}

void ScreensaverClips::fetchCatalogue(int index)
{
    if (index >= m_catalogueUrls.size()) {
        m_catalogueLoading = false;
        m_catalogueError = QStringLiteral("couldn't reach Apple's list of aerials (is the box online?)");
        if (m_aerials.isEmpty())
            m_catalogueAt = QDateTime::currentDateTimeUtc(); // wait a while before asking again
        emit changed();
        return;
    }
    QNetworkRequest req{QUrl(m_catalogueUrls.at(index))};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    QNetworkReply *reply = net()->get(req);
    trustApple(reply);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kCatalogueMax)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, index] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariantList found = reply->error() == QNetworkReply::NoError && code == 200
            ? parseCatalogue(reply->readAll()) : QVariantList();
        if (found.isEmpty()) {
            qWarning("reely: screensaver: Apple's catalogue at %s: %s (HTTP %d)",
                     qPrintable(reply->url().toString()), qPrintable(reply->errorString()), code);
            fetchCatalogue(index + 1);
            return;
        }
        QHash<QString, qint64> sizes;
        for (const Aerial &a : std::as_const(m_aerials))
            sizes.insert(a.url, a.bytes);
        m_aerials.clear();
        for (const QVariant &v : found) {
            const QVariantMap m = v.toMap();
            Aerial a{m.value("id").toString(), m.value("name").toString(), m.value("group").toString(),
                     m.value("time").toString(), m.value("url").toString(), {}, sizes.value(m.value("url").toString(), -1)};
            a.file = fileForId(a.id);
            a.places = m.value("places").toList();
            m_aerials.append(a);
        }
        m_catalogueAt = QDateTime::currentDateTimeUtc();
        m_catalogueLoading = false;
        m_oldList = false;
        qInfo("reely: screensaver: Apple's catalogue has %lld aerials in 1080p H.264", qlonglong(m_aerials.size()));
        saveCache();
        // Their sizes, for the page's "about … GB" (a quick HEAD each).
        m_sizeQueue.clear();
        for (int i = 0; i < m_aerials.size(); ++i)
            if (m_aerials.at(i).bytes < 0)
                m_sizeQueue.append(i);
        for (int i = 0; i < kSizeChecks; ++i)
            sizeNext();
        emit changed();
    });
}

void ScreensaverClips::sizeNext()
{
    if (m_sizeQueue.isEmpty()) {
        if (m_sizing == 0)
            saveCache();
        return;
    }
    const int i = m_sizeQueue.takeFirst();
    ++m_sizing;
    QNetworkRequest req{QUrl(m_aerials.at(i).url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    QNetworkReply *reply = net()->head(req);
    trustApple(reply);
    const QString url = m_aerials.at(i).url;
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        --m_sizing;
        const qint64 bytes = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        for (Aerial &a : m_aerials)
            if (a.url == url && reply->error() == QNetworkReply::NoError && bytes > 0)
                a.bytes = bytes;
        if (m_sizeQueue.isEmpty() && m_sizing == 0) {
            saveCache();
            emit changed();
        }
        sizeNext();
    });
}

// Accept Apple's server whose chain stops short of "Apple Root CA" (see
// kAppleCaSha256); nothing else changes.
void ScreensaverClips::trustApple(QNetworkReply *reply) const
{
    const QByteArray pinned = m_pinnedCa;
    connect(reply, &QNetworkReply::sslErrors, reply, [reply, pinned](const QList<QSslError> &errors) {
        static const QSet<QSslError::SslError> missingRoot = {
            QSslError::UnableToGetIssuerCertificate, QSslError::UnableToGetLocalIssuerCertificate,
            QSslError::UnableToVerifyFirstCertificate, QSslError::SelfSignedCertificateInChain,
            QSslError::CertificateUntrusted,
        };
        bool hasPinned = false;
        QList<QSslCertificate> certs = reply->sslConfiguration().peerCertificateChain();
        for (const QSslError &e : errors) {
            if (!missingRoot.contains(e.error()))
                return; // a real problem: let it fail
            certs.append(e.certificate());
        }
        for (const QSslCertificate &c : std::as_const(certs))
            if (!c.isNull() && c.digest(QCryptographicHash::Sha256).toHex() == pinned)
                hasPinned = true;
        if (hasPinned)
            reply->ignoreSslErrors(errors);
    });
}

// ---------------------------------------------------------------------------
// What's on the box

QString ScreensaverClips::nameOf(const QString &file) const
{
    if (const char *n = nasaName(file))
        return QString::fromUtf8(n);
    for (const Aerial &a : m_aerials)
        if (a.file == file)
            return a.name;
    return QFileInfo(file).completeBaseName();
}

QVariantList ScreensaverClips::clips() const
{
    QVariantList out;
    const QDir dir(folder());
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name)) {
        const QString file = fi.fileName();
        if (!fileNameOk(file) || fi.size() == 0)
            continue;
        QString set;
        QVariantList places;
        for (const Aerial &a : m_aerials)
            if (a.file == file)
                places = a.places;
        if (nasaName(file))
            set = QStringLiteral("nasa-earth");
        else if (file.startsWith(QLatin1String("apple-")))
            set = QStringLiteral("apple");
        out.append(QVariantMap{
            {"url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString()},
            {"file", file},
            {"name", nameOf(file)},
            {"seconds", 0},
            {"bytes", fi.size()},
            {"set", set},
            {"onBox", true},
            {"places", places},
        });
    }
    return out;
}

QVariantMap ScreensaverClips::status()
{
    refreshCatalogue(false);

    QVariantList groups;
    qint64 known = 0;
    int knownCount = 0;
    for (const Aerial &a : std::as_const(m_aerials))
        if (a.bytes > 0) { known += a.bytes; ++knownCount; }
    const qint64 guess = knownCount ? known / knownCount : kGuessBytes;
    for (const Group &g : kGroups) {
        int count = 0, have = 0;
        qint64 bytes = 0;
        bool sized = true;
        for (const Aerial &a : std::as_const(m_aerials)) {
            if (a.group != QLatin1String(g.id))
                continue;
            ++count;
            if (QFileInfo::exists(path(a.file)))
                ++have;
            bytes += a.bytes > 0 ? a.bytes : guess;
            sized = sized && a.bytes > 0;
        }
        if (count)
            groups.append(QVariantMap{{"id", QString::fromUtf8(g.id)}, {"name", QString::fromUtf8(g.name)},
                                      {"count", count}, {"have", have}, {"bytes", bytes}, {"sized", sized}});
    }
    QVariantMap apple{
        {"id", QStringLiteral("apple")},
        {"name", QStringLiteral("Apple TV aerials")},
        {"about", QStringLiteral("The slow aerial films Apple made for the Apple TV: cities, mountains and "
                                 "coasts, the sea, Earth from space. One long, steady shot each.")},
        {"credit", QStringLiteral("Downloaded straight from Apple, for this box")},
        {"loading", m_catalogueLoading && m_aerials.isEmpty()},
        {"groups", groups},
    };
    if (!m_catalogueError.isEmpty() && m_aerials.isEmpty())
        apple.insert(QStringLiteral("error"), m_catalogueError);
    if (m_downloading) {
        const qint64 now = m_bytesDone + m_received;
        apple.insert(QStringLiteral("downloading"), QVariantMap{
            {"file", m_filesDone + 1},
            {"files", m_filesTotal},
            {"name", m_current.name},
            {"bytes", now},
            {"total", m_bytesTotal},
            {"percent", m_bytesTotal > 0 ? int(qMin<qint64>(99, now * 100 / m_bytesTotal)) : 0},
        });
    } else if (!m_error.isEmpty()) {
        apple.insert(QStringLiteral("error"), m_error);
    }
    QVariantList sets{apple};

    int nasa = 0;
    for (const OldFile &f : kNasaFiles)
        if (QFileInfo::exists(path(QString::fromUtf8(f.file))))
            ++nasa;
    if (nasa)
        sets.append(QVariantMap{{"id", QStringLiteral("nasa-earth")}, {"name", QStringLiteral("NASA: Earth from space")},
                                {"retired", true}, {"have", nasa}});
    return {
        {"sets", sets},
        {"clips", clips()},
        {"freeBytes", QStorageInfo(folder()).bytesAvailable()},
    };
}

// ---------------------------------------------------------------------------
// Downloading

QString ScreensaverClips::getAerials(const QStringList &groups, int each)
{
    if (groups.isEmpty())
        return QStringLiteral("tick at least one group");
    for (const QString &g : groups) {
        bool known = false;
        for (const Group &x : kGroups)
            known = known || g == QLatin1String(x.id);
        if (!known)
            return QStringLiteral("there's no such group");
    }
    if (m_aerials.isEmpty())
        return m_catalogueLoading ? QStringLiteral("still reading Apple's list, try again in a moment")
                                  : QStringLiteral("couldn't reach Apple's list of aerials (is the box online?)");
    if (m_downloading)
        return QStringLiteral("a download is still running");
    m_queue.clear();
    m_bytesTotal = 0;
    qint64 needed = 0;
    // Which ones: per group, places not on the box yet first (Hawaii has
    // five films; a few of each means five different places), then the rest.
    QList<const Aerial *> picks;
    for (const QString &g : groups) {
        QList<const Aerial *> fresh, again;
        QSet<QString> places;
        int have = 0;
        for (const Aerial &a : std::as_const(m_aerials))
            if (a.group == g && QFileInfo::exists(path(a.file))) {
                ++have;
                places.insert(a.name);
            }
        for (const Aerial &a : std::as_const(m_aerials)) {
            if (a.group != g || QFileInfo::exists(path(a.file)))
                continue;
            if (places.contains(a.name)) {
                again.append(&a);
            } else {
                places.insert(a.name);
                fresh.append(&a);
            }
        }
        const QList<const Aerial *> order = fresh + again;
        const int want = each > 0 ? qMax(0, each - have) : int(order.size());
        picks += order.mid(0, want);
    }
    for (const Aerial *p : std::as_const(picks)) {
        const Aerial &a = *p;
        const qint64 bytes = a.bytes > 0 ? a.bytes : kGuessBytes;
        m_queue.append({a.file, a.url, a.name, bytes});
        m_bytesTotal += bytes;
        needed += bytes - QFileInfo(path(partName(a.file))).size(); // a part already here counts
    }
    m_error.clear();
    if (m_queue.isEmpty()) {
        emit changed();
        return {};
    }
    const qint64 free = QStorageInfo(folder()).bytesAvailable();
    if (m_spaceCheck && free >= 0 && needed + kSpareBytes > free) {
        m_queue.clear();
        constexpr double GB = 1024.0 * 1024 * 1024;
        return QStringLiteral("not enough space on the box: those need about %1 GB and it has %2 GB free")
            .arg(QString::number((needed + kSpareBytes) / GB, 'f', 1), QString::number(free / GB, 'f', 1));
    }
    m_downloading = true;
    m_bytesDone = 0;
    m_filesDone = 0;
    m_filesTotal = int(m_queue.size());
    qInfo("reely: screensaver: downloading %d of Apple's aerials", m_filesTotal);
    startNext();
    emit changed();
    return {};
}

void ScreensaverClips::startNext()
{
    if (m_queue.isEmpty()) {
        qInfo("reely: screensaver: the aerials are on the box");
        m_downloading = false;
        m_current = {};
        emit changed();
        return;
    }
    m_current = m_queue.takeFirst();
    m_part.close();
    m_part.setFileName(path(partName(m_current.file)));
    if (!m_part.open(QIODevice::ReadWrite)) { // keeps what an earlier try fetched
        fail(QStringLiteral("couldn't write to the box's disk"));
        return;
    }
    m_currentStart = m_part.size();
    m_part.seek(m_currentStart);
    m_received = m_currentStart;

    QNetworkRequest req{QUrl(m_current.url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(kTimeoutMs);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArrayLiteral("reely (screensaver videos)"));
    if (m_currentStart > 0)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(m_currentStart) + '-');
    m_reply = net()->get(req);
    trustApple(m_reply);

    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this] {
        if (!m_reply)
            return;
        const int code = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 200 && m_currentStart > 0) { // the server ignored the range: start over
            m_part.resize(0);
            m_part.seek(0);
            m_currentStart = 0;
            m_received = 0;
        }
    });
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (!m_reply)
            return;
        const int code = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code != 200 && code != 206)
            return; // an error page: not written; finished() says what
        const QByteArray chunk = m_reply->readAll();
        if (m_part.write(chunk) != chunk.size()) {
            m_reply->abort();
            fail(QStringLiteral("the box's disk is full"));
            return;
        }
        m_received += chunk.size();
        if (m_received - m_lastNote > 4 * 1024 * 1024 || m_received < m_lastNote) {
            m_lastNote = m_received;
            emit changed();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, &ScreensaverClips::finishCurrent);
}

void ScreensaverClips::finishCurrent()
{
    QNetworkReply *reply = m_reply;
    if (!reply || !m_downloading)
        return;
    reply->deleteLater();
    m_reply = nullptr;
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // 416: asked for bytes past the end, i.e. the part file is already whole.
    const bool whole = code == 416 && m_currentStart > 0;
    if (!whole && (reply->error() != QNetworkReply::NoError || (code != 200 && code != 206))) {
        const QString why = reply->error() == QNetworkReply::OperationCanceledError
            ? QStringLiteral("the connection stopped (no data for a minute)")
            : code >= 400 ? QStringLiteral("Apple's server answered %1").arg(code)
                          : reply->errorString();
        qWarning("reely: screensaver: %s failed: %s", qPrintable(m_current.url), qPrintable(why));
        fail(QStringLiteral("couldn't download \"%1\": %2 · try again to carry on where it stopped")
                 .arg(m_current.name, why));
        return;
    }
    if (!whole)
        m_part.write(reply->readAll());
    const qint64 size = m_part.size();
    m_part.close();
    if (size < 64 * 1024) {
        QFile::remove(m_part.fileName());
        fail(QStringLiteral("\"%1\" came back empty").arg(m_current.name));
        return;
    }
    const QString final = path(m_current.file);
    QFile::remove(final);
    if (!QFile::rename(m_part.fileName(), final)) {
        fail(QStringLiteral("couldn't write to the box's disk"));
        return;
    }
    m_bytesDone += m_current.bytes;
    m_received = 0;
    ++m_filesDone;
    emit changed();
    startNext();
}

void ScreensaverClips::fail(const QString &why)
{
    m_error = why;
    m_downloading = false;
    m_queue.clear();
    m_current = {};
    m_part.close();
    emit changed();
}

void ScreensaverClips::cancel()
{
    if (!m_downloading)
        return;
    m_downloading = false;
    m_queue.clear();
    m_current = {};
    if (m_reply)
        m_reply->abort(); // the part file stays: getting them again carries on
    m_part.close();
    emit changed();
}

QString ScreensaverClips::removeSet(const QString &id, const QStringList &groups)
{
    if (id == QLatin1String("nasa-earth")) {
        for (const OldFile &f : kNasaFiles) {
            QFile::remove(path(QString::fromUtf8(f.file)));
            QFile::remove(path(partName(QString::fromUtf8(f.file))));
        }
    } else if (id == QLatin1String("apple")) {
        if (m_downloading)
            cancel();
        for (const Aerial &a : std::as_const(m_aerials)) {
            if (!groups.isEmpty() && !groups.contains(a.group))
                continue;
            QFile::remove(path(a.file));
            QFile::remove(path(partName(a.file)));
        }
        m_error.clear();
    } else {
        return QStringLiteral("there's no such set");
    }
    emit changed();
    return {};
}

QString ScreensaverClips::remove(const QString &file)
{
    if (!fileNameOk(file) || !QFileInfo::exists(path(file)))
        return QStringLiteral("there's no such video on the box");
    if (!QFile::remove(path(file)))
        return QStringLiteral("couldn't delete it");
    emit changed();
    return {};
}

// ---------------------------------------------------------------------------
// Uploads

QString ScreensaverClips::uploadPiece(const QString &file, qint64 offset, qint64 total,
                                      const QByteArray &data, qint64 *have)
{
    *have = 0;
    if (!fileNameOk(file))
        return QStringLiteral("that isn't a video file reely plays (mp4, mkv, mov, webm, …)");
    if (data.size() > kPieceMax)
        return QStringLiteral("piece too large");
    QFile part(path(uploadName(file)));
    if (offset == 0) {
        const qint64 free = QStorageInfo(folder()).bytesAvailable();
        if (m_spaceCheck && total > 0 && free >= 0 && total + kSpareBytes > free)
            return QStringLiteral("not enough space on the box for this video");
        if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return QStringLiteral("couldn't write to the box's disk");
    } else {
        *have = part.size();
        if (!part.exists() || part.size() != offset)
            return QStringLiteral("pieces out of order");
        if (!part.open(QIODevice::WriteOnly | QIODevice::Append))
            return QStringLiteral("couldn't write to the box's disk");
    }
    if (part.write(data) != data.size()) {
        part.close();
        part.remove();
        return QStringLiteral("the box's disk is full");
    }
    *have = part.size();
    return {};
}

QString ScreensaverClips::uploadDone(const QString &file, QString *savedAs)
{
    if (!fileNameOk(file))
        return QStringLiteral("that isn't a video file reely plays");
    const QString part = path(uploadName(file));
    if (QFileInfo(part).size() == 0)
        return QStringLiteral("nothing arrived");
    // Never over another video: "name (2).mp4" instead.
    QString name = file;
    const QFileInfo fi(file);
    for (int n = 2; QFileInfo::exists(path(name)); ++n)
        name = QStringLiteral("%1 (%2).%3").arg(fi.completeBaseName()).arg(n).arg(fi.suffix());
    if (!QFile::rename(part, path(name)))
        return QStringLiteral("couldn't write to the box's disk");
    *savedAs = name;
    qInfo("reely: screensaver: added %s", qPrintable(name));
    emit changed();
    return {};
}
