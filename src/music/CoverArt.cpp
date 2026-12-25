#include "CoverArt.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr qint64 kMaxPicture = 8 * 1024 * 1024;
constexpr int kAskAgainDays = 30;

// To compare names: letters and digits only, no "(Deluxe Edition)".
QString plain(QString s)
{
    s = s.toLower();
    static const QRegularExpression extra(QStringLiteral("[\\(\\[].*?[\\)\\]]"));
    const QString without = QString(s).remove(extra);
    QString out;
    for (const QChar c : without.trimmed().isEmpty() ? s : without)
        if (c.isLetterOrNumber())
            out += c;
    return out;
}

// A phrase in MusicBrainz's search language.
QString quoted(QString s)
{
    return QLatin1Char('"') + s.replace(QLatin1Char('\\'), QLatin1Char(' ')).replace(QLatin1Char('"'), QLatin1Char(' ')).simplified()
        + QLatin1Char('"');
}

} // namespace

CoverArt::CoverArt(QObject *parent)
    : QObject(parent)
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(1100);
    connect(&m_pause, &QTimer::timeout, this, &CoverArt::next);
}

void CoverArt::setSites(const QString &musicBrainz, const QString &archive, int pauseMs)
{
    m_musicBrainz = musicBrainz;
    m_archive = archive;
    m_pause.setInterval(pauseMs);
}

QString CoverArt::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/covers");
}

bool CoverArt::enabled()
{
    return QSettings().value(QStringLiteral("music/findCovers"), true).toBool();
}

QString CoverArt::cover(const QString &artist, const QString &album)
{
    if (artist.trimmed().isEmpty() || album.trimmed().isEmpty() || plain(album).isEmpty())
        return {};
    const QByteArray key = QCryptographicHash::hash((plain(artist) + QLatin1Char('|') + plain(album)).toUtf8(),
                                                    QCryptographicHash::Sha1).toHex().left(24);
    const QString file = folder() + QLatin1Char('/') + QString::fromLatin1(key);
    if (QFileInfo::exists(file + QStringLiteral(".jpg")))
        return QUrl::fromLocalFile(file + QStringLiteral(".jpg")).toString();
    if (!enabled() || m_asked.contains(file))
        return {};
    m_asked.insert(file);
    // Looked for lately, and there was none.
    const QFileInfo none(file + QStringLiteral(".none"));
    if (none.exists() && none.lastModified().daysTo(QDateTime::currentDateTime()) < kAskAgainDays)
        return {};
    m_queue.append({artist.trimmed(), album.trimmed(), file});
    if (!m_busy && !m_pause.isActive())
        QTimer::singleShot(0, this, &CoverArt::next);
    return {};
}

QNetworkRequest CoverArt::request(const QUrl &url) const
{
    QNetworkRequest r(url);
    r.setRawHeader("User-Agent", "reely/" REEL_VERSION " ( https://github.com/TrisDel/reely )");
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setTransferTimeout(20000);
    return r;
}

QString CoverArt::bestMatch(const QByteArray &json, const QString &artist, const QString &album)
{
    const QString a = plain(artist), b = plain(album);
    for (const QJsonValue &v : QJsonDocument::fromJson(json).object().value(QStringLiteral("release-groups")).toArray()) {
        const QString id = v[QStringLiteral("id")].toString();
        static const QRegularExpression uuid(QStringLiteral("^[0-9a-f-]{36}$"));
        if (v[QStringLiteral("score")].toInt() < 85 || !uuid.match(id).hasMatch() || plain(v[QStringLiteral("title")].toString()) != b)
            continue;
        for (const QJsonValue &c : v[QStringLiteral("artist-credit")].toArray()) {
            const QString name = plain(c[QStringLiteral("name")].toString());
            if (!name.isEmpty() && (name == a || a.contains(name) || name.contains(a)))
                return id;
        }
    }
    return {};   // better none than a wrong one
}

void CoverArt::next()
{
    if (m_busy || m_queue.isEmpty())
        return;
    m_busy = true;
    const Wanted w = m_queue.takeFirst();
    QUrl url(m_musicBrainz + QStringLiteral("/ws/2/release-group"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), QString::fromLatin1(QUrl::toPercentEncoding(
        QStringLiteral("releasegroup:%1 AND artist:%2").arg(quoted(w.album), quoted(w.artist)))));
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("5"));
    url.setQuery(q);
    QNetworkReply *reply = m_net.get(request(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, w] {
        reply->deleteLater();
        m_busy = false;
        m_pause.start();
        if (reply->error() != QNetworkReply::NoError)
            return;   // offline or too busy: not "there is none"; next start asks again
        const QString id = bestMatch(reply->readAll(), w.artist, w.album);
        if (id.isEmpty())
            missing(w);
        else
            fetch(w, QUrl(QStringLiteral("%1/release-group/%2/front-500").arg(m_archive, id)));
    });
}

void CoverArt::fetch(const Wanted &w, const QUrl &url)
{
    QNetworkReply *reply = m_net.get(request(url));
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxPicture)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, w] {
        reply->deleteLater();
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404) {
            missing(w);
            return;
        }
        const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        if (!data.startsWith("\xff\xd8") && !data.startsWith("\x89PNG"))
            return;
        QDir().mkpath(folder());
        QSaveFile f(w.file + QStringLiteral(".jpg"));
        if (!f.open(QIODevice::WriteOnly) || f.write(data) < 0 || !f.commit())
            return;
        qInfo("reely: music: found a cover for %s by %s", qPrintable(w.album), qPrintable(w.artist));
        emit found(w.artist, w.album, QUrl::fromLocalFile(w.file + QStringLiteral(".jpg")).toString());
    });
}

void CoverArt::missing(const Wanted &w)
{
    QDir().mkpath(folder());
    QFile f(w.file + QStringLiteral(".none"));
    (void) f.open(QIODevice::WriteOnly | QIODevice::Truncate);
}
