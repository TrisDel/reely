#include "PeerTubeSource.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QUrl>

namespace {
constexpr int kSearchResults = 24;
constexpr int kBestHeight = 1080;
const QLatin1String kSearchSite("sepiasearch.org");
const QLatin1String kFeaturedSite("framatube.org");

bool matches(const char *pattern, const QString &text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern))).match(text).hasMatch();
}

QString encoded(const QString &text) { return QString::fromLatin1(QUrl::toPercentEncoding(text)); }
} // namespace

bool PeerTubeSource::siteOk(const QString &site)
{
    static const QStringList home{QStringLiteral("local"), QStringLiteral("lan"), QStringLiteral("home"), QStringLiteral("internal"),
                                  QStringLiteral("localhost"), QStringLiteral("arpa"), QStringLiteral("localdomain")};
    return site.size() <= 120 && matches("(?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?\\.)+[a-z][a-z0-9-]*[a-z]", site)
        && !home.contains(site.section(QLatin1Char('.'), -1));
}

QNetworkReply *PeerTubeSource::get(const QString &site, const QString &pathAndQuery)
{
    // Tests: every site is behind one address.
    static const QString test = QString::fromUtf8(qgetenv("REEL_PEERTUBE"));
    QNetworkRequest r(QUrl((test.isEmpty() ? QStringLiteral("https://") : test + QLatin1Char('/')) + site + pathAndQuery));
    r.setTransferTimeout(15000);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    return m_net.get(r);
}

QObject *PeerTubeSource::list(const QString &site, const QString &pathAndQuery, const QString &from, Reply reply)
{
    QNetworkReply *r = get(site, pathAndQuery);
    connect(r, &QNetworkReply::finished, this, [r, site, from, reply] {
        r->deleteLater();
        if (r->property("cancelled").toBool())
            return;
        const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        if (r->error() != QNetworkReply::NoError || !o.value(QStringLiteral("data")).isArray()) {
            qWarning("reely: PeerTube: %s: %s", qPrintable(site), qPrintable(r->errorString()));
            reply({}, code == 404 ? tr("That channel doesn't exist (any more).")
                                  : tr("%1 didn't answer. Try again later.").arg(site));
            return;
        }
        QVariantList videos;
        for (const QJsonValue &v : o.value(QStringLiteral("data")).toArray())
            if (const QVariantMap video = parseVideo(v.toObject(), from); !video.isEmpty())
                videos.append(video);
        reply(videos, {});
    });
    return r;
}

QVariantMap PeerTubeSource::parseVideo(const QJsonObject &o, const QString &from)
{
    const QJsonObject channel = o.value(QStringLiteral("channel")).toObject();
    const QUrl page(o.value(QStringLiteral("url")).toString());
    // Where the video lives: a site also lists videos of others it follows.
    const QString channelSite = channel.value(QStringLiteral("host")).toString().toLower();
    const QString site = !page.host().isEmpty() ? page.host().toLower() : !channelSite.isEmpty() ? channelSite : from;
    const QString uuid = o.value(QStringLiteral("uuid")).toString().toLower();
    const QString title = o.value(QStringLiteral("name")).toString().trimmed();
    if (!siteOk(site) || !matches("[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}", uuid) || title.isEmpty()
        || o.value(QStringLiteral("nsfw")).toBool())
        return {};
    // Announced, not there yet (or a broadcast that is over): 1 is published.
    const QJsonValue state = o.value(QStringLiteral("state")).toObject().value(QStringLiteral("id"));
    if (state.isDouble() && state.toInt() != 1)
        return {};
    QString picture;
    for (const char *key : {"previewUrl", "thumbnailUrl"})
        if (picture.isEmpty())
            picture = o.value(QLatin1String(key)).toString();
    for (const char *key : {"previewPath", "thumbnailPath"})
        if (const QString path = o.value(QLatin1String(key)).toString(); picture.isEmpty() && path.startsWith(QLatin1Char('/')))
            picture = QStringLiteral("https://") + (from.isEmpty() ? site : from) + path;
    const QString channelName = channel.value(QStringLiteral("name")).toString();
    const QString id = uuid + QLatin1Char('@') + site;
    return {{"key", QStringLiteral("peertube:") + id},
            {"app", QStringLiteral("peertube")},
            {"id", id},
            {"title", title},
            {"channel", channel.value(QStringLiteral("displayName")).toString(channelName)},
            {"channelId", siteOk(channelSite) && !channelName.isEmpty() ? channelName + QLatin1Char('@') + channelSite : QString()},
            {"thumbUrl", picture.startsWith(QLatin1String("https://")) ? picture : QString()},
            {"watchUrl", QStringLiteral("https://%1/videos/watch/%2").arg(site, uuid)},
            {"durationSec", o.value(QStringLiteral("isLive")).toBool() ? 0 : o.value(QStringLiteral("duration")).toInt()},
            {"timestamp", QDateTime::fromString(o.value(QStringLiteral("publishedAt")).toString(), Qt::ISODate).toSecsSinceEpoch()},
            {"live", o.value(QStringLiteral("isLive")).toBool()}};
}

QObject *PeerTubeSource::search(const QString &text, Reply reply)
{
    return list(kSearchSite, QStringLiteral("/api/v1/search/videos?search=%1&start=0&count=%2&sort=-match&nsfw=false")
                                 .arg(encoded(text.simplified())).arg(kSearchResults), {}, std::move(reply));
}

VideoSource::Featured PeerTubeSource::featured() const
{
    return {QLatin1Char('*') + kFeaturedSite, tr("New on Framatube")};
}

QObject *PeerTubeSource::channel(const QString &channelId, int count, Reply reply)
{
    const QString name = channelId.section(QLatin1Char('@'), 0, 0), site = channelId.section(QLatin1Char('@'), 1);
    if (channelId == featured().id)
        return newest(kFeaturedSite, count, std::move(reply));
    return list(site, QStringLiteral("/api/v1/video-channels/%1/videos?start=0&count=%2&sort=-publishedAt&nsfw=false").arg(encoded(name)).arg(count),
                site, std::move(reply));
}

QObject *PeerTubeSource::newest(const QString &site, int count, Reply reply)
{
    return list(site, QStringLiteral("/api/v1/videos?isLocal=true&start=0&count=%1&sort=-publishedAt&nsfw=false").arg(count), site, std::move(reply));
}

void PeerTubeSource::cancel(QObject *job)
{
    if (auto *r = qobject_cast<QNetworkReply *>(job)) {
        r->setProperty("cancelled", true);
        r->abort();
    }
}

bool PeerTubeSource::channelIdOk(const QString &channelId) const
{
    const qsizetype at = channelId.indexOf(QLatin1Char('@'));
    return at > 0 && matches("[A-Za-z0-9_][A-Za-z0-9_.:-]{0,99}", channelId.left(at)) && siteOk(channelId.mid(at + 1));
}

QString PeerTubeSource::channelFromText(const QString &text) const
{
    QString t = text.trimmed();
    // https://site/c/name, .../c/name@other.site/videos, /video-channels/name
    static const QRegularExpression address(QStringLiteral("^(?:https?://)?([^/\\s@]+)/(?:c|video-channels)/([^/?#\\s@]+)(?:@([^/?#\\s]+))?"),
                                            QRegularExpression::CaseInsensitiveOption);
    if (const auto m = address.match(t); m.hasMatch())
        t = m.captured(2) + QLatin1Char('@') + (m.captured(3).isEmpty() ? m.captured(1) : m.captured(3));
    else if (t.startsWith(QLatin1Char('@')))
        t.remove(0, 1);
    const qsizetype at = t.indexOf(QLatin1Char('@'));
    if (at > 0)
        t = t.left(at + 1) + t.mid(at + 1).toLower();
    return channelIdOk(t) ? t : QString();
}

// Two kinds of files. `files` are ordinary ones, ready to play. Those of the
// playlist are cut in pieces (fragmented): opened by themselves, the player
// has to walk through all of the pieces first, a request each, which takes
// minutes for a long video. So those are only played through the playlist,
// which says where everything is. Most sites only have that kind.
QVariantMap PeerTubeSource::streams(const QJsonObject &video, bool simple)
{
    const QJsonObject playlist = video.value(QStringLiteral("streamingPlaylists")).toArray().first().toObject();
    const QString whole = playlist.value(QStringLiteral("playlistUrl")).toString();
    const auto better = [](int now, int best) {   // the highest up to 1080, else the lowest above
        if (best < 0) return true;
        if (now > kBestHeight) return best > kBestHeight && now < best;
        return best > kBestHeight || now > best;
    };
    const auto height = [](const QJsonValue &f) { return f[QStringLiteral("resolution")][QStringLiteral("id")].toInt(); };
    // The best with both picture and sound.
    const auto pick = [&](const QJsonArray &files) {
        QJsonValue best;
        for (const QJsonValue &f : files)
            if (!f[QStringLiteral("fileUrl")].toString().isEmpty() && height(f) > 0 && f[QStringLiteral("hasAudio")].toBool(true)
                && better(height(f), best.isObject() ? height(best) : -1))
                best = f;
        return best;
    };
    const QJsonArray pieces = playlist.value(QStringLiteral("files")).toArray();
    const QJsonValue file = pick(video.value(QStringLiteral("files")).toArray());
    // The playlist: the player takes the best up to this many bits a second,
    // which keeps it to 1080 lines (what a small box can keep up with).
    double most = 0, over = 0;
    int top = -1;
    const double seconds = video.value(QStringLiteral("duration")).toDouble();
    for (const QJsonValue &f : pieces) {
        const double bits = seconds > 0 ? f[QStringLiteral("size")].toDouble() * 8 / seconds : 0;
        if (height(f) > kBestHeight)
            over = over > 0 ? std::min(over, bits) : bits;
        else if (height(f) > 0) {
            most = std::max(most, bits);
            top = std::max(top, height(f));
        }
    }
    const qint64 limit = over > most && most > 0 ? qint64((over + most) / 2) : 0;
    const QVariantMap streamed = whole.isEmpty() ? QVariantMap()
                                                 : QVariantMap{{"url", whole}, {"audioUrl", QString()}, {"bitrate", limit}};
    const QVariantMap plain = file.isObject() ? QVariantMap{{"url", file[QStringLiteral("fileUrl")].toString()}, {"audioUrl", QString()}} : QVariantMap();
    if (video.value(QStringLiteral("isLive")).toBool())
        return streamed;
    const bool sharper = !plain.isEmpty() && !streamed.isEmpty() && better(top, height(file)) && top > 0 && top != height(file);
    // simple: the first choice didn't play, so the other one.
    const QVariantMap &first = plain.isEmpty() || sharper ? streamed : plain, &second = plain.isEmpty() || sharper ? plain : streamed;
    if (const QVariantMap &m = simple && !second.isEmpty() ? second : first; !m.isEmpty())
        return m;
    if (const QJsonValue piece = pick(pieces); piece.isObject())      // slow, but there's nothing else
        return {{"url", piece[QStringLiteral("fileUrl")].toString()}, {"audioUrl", QString()}};
    return {};
}

bool PeerTubeSource::resolve(const QVariantMap &video, bool simple, StreamReply reply)
{
    const QString id = video.value(QStringLiteral("id")).toString();
    const QString uuid = id.section(QLatin1Char('@'), 0, 0), site = id.section(QLatin1Char('@'), 1);
    if (!siteOk(site) || !matches("[0-9a-f-]{36}", uuid)) {
        reply({}, tr("This video can't be found."));
        return true;
    }
    QNetworkReply *r = get(site, QStringLiteral("/api/v1/videos/") + uuid);
    connect(r, &QNetworkReply::finished, this, [r, site, simple, reply] {
        r->deleteLater();
        const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QVariantMap found = r->error() == QNetworkReply::NoError ? streams(QJsonDocument::fromJson(r->readAll()).object(), simple) : QVariantMap();
        const QString url = found.value(QStringLiteral("url")).toString(), audio = found.value(QStringLiteral("audioUrl")).toString();
        // Only the web: never a file or another scheme the player knows.
        const auto web = [](const QString &u) { return u.startsWith(QLatin1String("https://")) || (qEnvironmentVariableIsSet("REEL_PEERTUBE") && u.startsWith(QLatin1String("http://127.0.0.1"))); };
        if (web(url) && (audio.isEmpty() || web(audio)))
            reply(found, {});
        else
            reply({}, code == 404 ? tr("This video has been removed.") : code == 401 || code == 403 ? tr("This video is private.")
                                  : tr("The video couldn't be loaded from %1. Try again later.").arg(site));
    });
    return true;
}
