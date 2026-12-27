#include "Listening.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include "PeerTubeSource.h"

namespace {
constexpr int kEpisodes = 300;
constexpr qint64 kFeedKept = 30 * 60 * 1000;
constexpr qsizetype kFeedBytes = 8 * 1024 * 1024;
QPointer<Listening> theOne;

// Tests: every directory is behind one address of the test's own.
QString test(const char *name) { return QString::fromUtf8(qgetenv(name)); }
bool testing() { return qEnvironmentVariableIsSet("REEL_RADIO") || qEnvironmentVariableIsSet("REEL_APPLE"); }

QString clean(const QString &s, int most)
{
    return s.simplified().left(most);
}

// "1:02:03", "62:03" or "3723": seconds.
int seconds(const QString &s)
{
    int all = 0;
    for (const QString &part : s.trimmed().split(QLatin1Char(':'))) {
        bool ok = false;
        const int n = part.toInt(&ok);
        if (!ok)
            return 0;
        all = all * 60 + n;
    }
    return qBound(0, all, 100 * 3600);
}

// The text of a feed's description, without its HTML.
QString plain(QString html)
{
    html.replace(QRegularExpression(QStringLiteral("<br\\s*/?>|</p>")), QStringLiteral("\n"));
    html.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    html.replace(QLatin1String("&nbsp;"), QLatin1String(" ")).replace(QLatin1String("&amp;"), QLatin1String("&"))
        .replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&#39;"), QLatin1String("'"))
        .replace(QLatin1String("&lt;"), QLatin1String("<")).replace(QLatin1String("&gt;"), QLatin1String(">"));
    return html.trimmed();
}
} // namespace

Listening::Listening(QObject *parent) : QObject(parent)
{
    if (!theOne)
        theOne = this;
}

Listening *Listening::the() { return theOne; }

bool Listening::stationIdOk(const QString &id)
{
    static const QRegularExpression uuid(QStringLiteral("^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$"));
    return uuid.match(id).hasMatch();
}

bool Listening::podcastIdOk(const QString &id)
{
    static const QRegularExpression number(QStringLiteral("^[0-9]{1,15}$"));
    return number.match(id).hasMatch();
}

bool Listening::outsideOk(const QUrl &url)
{
    if (!url.isValid() || !url.userInfo().isEmpty() || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http")))
        return false;
    if (testing() && url.host() == QLatin1String("127.0.0.1"))
        return true;
    // A name, never an address: an address could be one at home.
    return QHostAddress(url.host()).isNull() && PeerTubeSource::siteOk(url.host().toLower());
}

QUrl Listening::radio(const QString &pathAndQuery) const
{
    // One of Radio Browser's own servers; they are the same.
    const QString base = test("REEL_RADIO");
    return QUrl((base.isEmpty() ? QStringLiteral("https://de1.api.radio-browser.info") : base) + pathAndQuery);
}

QUrl Listening::apple(const QString &pathAndQuery) const
{
    const QString base = test("REEL_APPLE");
    return QUrl((base.isEmpty() ? QStringLiteral("https://itunes.apple.com") : base) + pathAndQuery);
}

QNetworkReply *Listening::get(const QUrl &url)
{
    QNetworkRequest r(url);
    r.setTransferTimeout(15000);
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("reely"));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return m_net.get(r);
}

void Listening::json(const QUrl &url, std::function<void(const QJsonDocument &, const QString &)> done)
{
    QNetworkReply *r = get(url);
    connect(r, &QNetworkReply::finished, this, [r, done] {
        r->deleteLater();
        const QJsonDocument d = QJsonDocument::fromJson(r->readAll());
        if (r->error() != QNetworkReply::NoError || d.isNull()) {
            qWarning("reely: listening: %s: %s", qPrintable(r->url().host()), qPrintable(r->errorString()));
            done({}, tr("%1 didn't answer. Try again later.").arg(r->url().host()));
            return;
        }
        done(d, {});
    });
}

QString Listening::picture(const QString &url)
{
    const QUrl u(url);
    if (url.size() > 2000 || !outsideOk(u) || (u.scheme() != QLatin1String("https") && !testing()))
        return {};
    if (m_given.size() > 5000)
        m_given.clear();
    m_given.insert(url);
    return url;
}

QJsonObject Listening::stationCard(const QJsonObject &s)
{
    const QString id = s.value(QStringLiteral("stationuuid")).toString(), name = clean(s.value(QStringLiteral("name")).toString(), 120);
    if (!stationIdOk(id) || name.isEmpty() || !outsideOk(QUrl(s.value(QStringLiteral("url_resolved")).toString())))
        return {};
    // "Netherlands · pop, dance": where it is, and a few of its words.
    QStringList tags = s.value(QStringLiteral("tags")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (QString &t : tags)
        t = t.trimmed();
    tags.removeAll(QString());
    QStringList sub;
    if (const QString country = clean(s.value(QStringLiteral("country")).toString(), 40); !country.isEmpty())
        sub << country;
    if (!tags.isEmpty())
        sub << tags.mid(0, 3).join(QStringLiteral(", "));
    QJsonObject card{{"kind", "sound"}, {"id", id}, {"title", name}, {"sub", sub.join(QStringLiteral(" · ")).left(120)}, {"live", true}};
    if (const QString art = picture(s.value(QStringLiteral("favicon")).toString()); !art.isEmpty())
        card.insert(QStringLiteral("art"), art);
    return card;
}

void Listening::stations(const QString &pathAndQuery, Reply reply)
{
    json(radio(pathAndQuery), [this, reply](const QJsonDocument &d, const QString &error) {
        QJsonArray cards;
        QSet<QString> names;
        for (const QJsonValue &v : d.array()) {
            const QJsonObject c = stationCard(v.toObject());
            // The same station is often there twice, from different people.
            if (c.isEmpty() || names.contains(c.value(QStringLiteral("title")).toString().toLower()))
                continue;
            names.insert(c.value(QStringLiteral("title")).toString().toLower());
            cards.append(c);
        }
        reply(cards, error);
    });
}

void Listening::radioSearch(const QString &text, int count, Reply reply)
{
    QUrlQuery q{{"name", text.simplified().left(100)}, {"limit", QString::number(qBound(1, count, 100) * 2)}, {"hidebroken", "true"},
                {"order", "clickcount"}, {"reverse", "true"}};
    stations(QStringLiteral("/json/stations/search?") + q.toString(QUrl::FullyEncoded), [reply, count](const QJsonValue &a, const QString &e) {
        reply(QJsonArray::fromVariantList(a.toArray().toVariantList().mid(0, count)), e);
    });
}

void Listening::radioTag(const QString &tag, int count, Reply reply)
{
    QUrlQuery q{{"tag", tag.simplified().toLower().left(60)}, {"tagExact", "true"}, {"limit", QString::number(qBound(1, count, 100) * 2)},
                {"hidebroken", "true"}, {"order", "clickcount"}, {"reverse", "true"}};
    stations(QStringLiteral("/json/stations/search?") + q.toString(QUrl::FullyEncoded), [reply, count](const QJsonValue &a, const QString &e) {
        reply(QJsonArray::fromVariantList(a.toArray().toVariantList().mid(0, count)), e);
    });
}

void Listening::radioTop(const QString &country, int count, Reply reply)
{
    QUrlQuery q{{"limit", QString::number(qBound(1, count, 100) * 2)}, {"hidebroken", "true"}, {"order", "clickcount"}, {"reverse", "true"}};
    if (static const QRegularExpression code(QStringLiteral("^[A-Z]{2}$")); code.match(country).hasMatch())
        q.addQueryItem(QStringLiteral("countrycode"), country);
    stations(QStringLiteral("/json/stations/search?") + q.toString(QUrl::FullyEncoded), [reply, count](const QJsonValue &a, const QString &e) {
        reply(QJsonArray::fromVariantList(a.toArray().toVariantList().mid(0, count)), e);
    });
}

void Listening::station(const QString &id, Found found)
{
    if (!stationIdOk(id))
        return found({}, tr("That isn't a radio station."));
    json(radio(QStringLiteral("/json/stations/byuuid/") + id), [this, found](const QJsonDocument &d, const QString &error) {
        const QJsonObject s = d.array().first().toObject();
        const QJsonObject card = stationCard(s);
        if (card.isEmpty())
            return found({}, error.isEmpty() ? tr("This station isn't there any more.") : error);
        QVariantMap sound = card.toVariantMap();
        sound.insert(QStringLiteral("url"), s.value(QStringLiteral("url_resolved")).toString());
        found(sound, {});
    });
}

void Listening::podcastSearch(const QString &text, int count, Reply reply)
{
    QUrlQuery q{{"media", "podcast"}, {"entity", "podcast"}, {"term", text.simplified().left(100)}, {"limit", QString::number(qBound(1, count, 50))}};
    json(apple(QStringLiteral("/search?") + q.toString(QUrl::FullyEncoded)), [this, reply](const QJsonDocument &d, const QString &error) {
        QJsonArray cards;
        for (const QJsonValue &v : d.object().value(QStringLiteral("results")).toArray()) {
            const QJsonObject p = v.toObject();
            const QString id = QString::number(qint64(p.value(QStringLiteral("collectionId")).toDouble()));
            const QString title = clean(p.value(QStringLiteral("collectionName")).toString(), 200);
            if (!podcastIdOk(id) || id == QLatin1String("0") || title.isEmpty() || !outsideOk(QUrl(p.value(QStringLiteral("feedUrl")).toString())))
                continue;
            QJsonObject card{{"kind", "album"}, {"id", id}, {"title", title}, {"sub", clean(p.value(QStringLiteral("artistName")).toString(), 120)}};
            if (const QString art = picture(p.value(QStringLiteral("artworkUrl600")).toString()); !art.isEmpty())
                card.insert(QStringLiteral("art"), art);
            cards.append(card);
        }
        reply(cards, error);
    });
}

void Listening::feed(const QString &id, std::function<void(const QJsonObject &, const QString &)> done)
{
    if (!podcastIdOk(id))
        return done({}, tr("That isn't a podcast."));
    if (const auto it = m_feeds.constFind(id); it != m_feeds.cend() && QDateTime::currentMSecsSinceEpoch() - it->at < kFeedKept)
        return done(it->podcast, {});
    // Where its feed is: Apple says, never the app.
    json(apple(QStringLiteral("/lookup?entity=podcast&id=") + id), [this, id, done](const QJsonDocument &d, const QString &error) {
        const QJsonObject p = d.object().value(QStringLiteral("results")).toArray().first().toObject();
        const QUrl where(p.value(QStringLiteral("feedUrl")).toString());
        if (!outsideOk(where))
            return done({}, error.isEmpty() ? tr("This podcast isn't there any more.") : error);
        QNetworkReply *r = get(where);
        r->setReadBufferSize(kFeedBytes);
        connect(r, &QNetworkReply::finished, this, [this, r, id, p, done] {
            r->deleteLater();
            if (r->error() != QNetworkReply::NoError)
                return done({}, tr("%1 didn't answer. Try again later.").arg(r->url().host()));
            QXmlStreamReader xml(r->read(kFeedBytes));
            Feed f;
            f.at = QDateTime::currentMSecsSinceEpoch();
            QJsonObject podcast{{"id", id}, {"title", clean(p.value(QStringLiteral("collectionName")).toString(), 200)},
                                {"sub", clean(p.value(QStringLiteral("artistName")).toString(), 120)}};
            QString showArt = p.value(QStringLiteral("artworkUrl600")).toString(), about;
            QJsonArray episodes;
            QVariantMap item;
            bool inItem = false;
            while (!xml.atEnd() && !xml.hasError()) {
                if (xml.readNext() == QXmlStreamReader::EndElement && xml.name() == QLatin1String("item")) {
                    inItem = false;
                    const QString guid = clean(item.value(QStringLiteral("guid")).toString().isEmpty() ? item.value(QStringLiteral("url")).toString()
                                                                                                       : item.value(QStringLiteral("guid")).toString(), 300);
                    const QString title = clean(item.value(QStringLiteral("title")).toString(), 200);
                    if (episodes.size() < kEpisodes && !guid.isEmpty() && !title.isEmpty() && outsideOk(QUrl(item.value(QStringLiteral("url")).toString()))
                        && !f.episodes.contains(guid)) {
                        const qint64 at = QDateTime::fromString(item.value(QStringLiteral("date")).toString().simplified(), Qt::RFC2822Date).toSecsSinceEpoch();
                        QJsonObject card{{"kind", "sound"}, {"id", id + QLatin1Char('/') + guid}, {"title", title}};
                        if (at > 0)
                            card.insert(QStringLiteral("at"), at);
                        if (const int s = item.value(QStringLiteral("seconds")).toInt(); s > 0)
                            card.insert(QStringLiteral("seconds"), s);
                        const QString art = picture(item.value(QStringLiteral("art")).toString());
                        if (!art.isEmpty())
                            card.insert(QStringLiteral("art"), art);
                        episodes.append(card);
                        QVariantMap sound = card.toVariantMap();
                        sound.insert(QStringLiteral("url"), item.value(QStringLiteral("url")));
                        f.episodes.insert(guid, sound);
                    }
                    item.clear();
                    continue;
                }
                if (!xml.isStartElement())
                    continue;
                const QStringView name = xml.name(), ns = xml.prefix();
                if (name == QLatin1String("item")) {
                    inItem = true;
                } else if (name == QLatin1String("enclosure") && inItem) {
                    item.insert(QStringLiteral("url"), xml.attributes().value(QStringLiteral("url")).toString());
                } else if (name == QLatin1String("image") && ns == QLatin1String("itunes")) {
                    const QString href = xml.attributes().value(QStringLiteral("href")).toString();
                    if (inItem)
                        item.insert(QStringLiteral("art"), href);
                    else if (showArt.isEmpty())
                        showArt = href;
                } else if (inItem && ns.isEmpty() && (name == QLatin1String("title") || name == QLatin1String("guid") || name == QLatin1String("pubDate"))) {
                    item.insert(name == QLatin1String("pubDate") ? QStringLiteral("date") : name.toString(), xml.readElementText(QXmlStreamReader::IncludeChildElements));
                } else if (inItem && name == QLatin1String("duration")) {
                    item.insert(QStringLiteral("seconds"), seconds(xml.readElementText()));
                } else if (!inItem && about.isEmpty() && (name == QLatin1String("description") || name == QLatin1String("summary"))) {
                    about = plain(xml.readElementText(QXmlStreamReader::IncludeChildElements)).left(1200);
                }
            }
            if (episodes.isEmpty())
                return done({}, tr("This podcast has nothing to listen to."));
            podcast.insert(QStringLiteral("text"), about);
            if (const QString art = picture(showArt); !art.isEmpty()) {
                podcast.insert(QStringLiteral("art"), art);
                // An episode without a picture of its own has the podcast's.
                for (QJsonValueRef e : episodes)
                    if (QJsonObject o = e.toObject(); !o.contains(QStringLiteral("art"))) {
                        o.insert(QStringLiteral("art"), art);
                        e = o;
                    }
            }
            podcast.insert(QStringLiteral("episodes"), episodes);
            f.podcast = podcast;
            if (m_feeds.size() > 50)
                m_feeds.clear();
            m_feeds.insert(id, f);
            done(podcast, {});
        });
    });
}

void Listening::podcast(const QString &id, Reply reply)
{
    feed(id, [reply](const QJsonObject &p, const QString &error) { reply(p, error); });
}

void Listening::episode(const QString &id, Found found)
{
    const QString podcast = id.section(QLatin1Char('/'), 0, 0), guid = id.section(QLatin1Char('/'), 1);
    if (!podcastIdOk(podcast) || guid.isEmpty())
        return found({}, tr("That isn't an episode of a podcast."));
    feed(podcast, [this, podcast, guid, found](const QJsonObject &p, const QString &error) {
        const QVariantMap sound = m_feeds.value(podcast).episodes.value(guid);
        if (sound.isEmpty())
            return found({}, error.isEmpty() ? tr("This episode isn't there any more.") : error);
        QVariantMap all = sound;
        all.insert(QStringLiteral("sub"), p.value(QStringLiteral("title")).toString());
        if (!all.contains(QStringLiteral("art")))
            all.insert(QStringLiteral("art"), p.value(QStringLiteral("art")).toString());
        found(all, {});
    });
}
