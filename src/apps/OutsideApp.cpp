#include "OutsideApp.h"

#include "AppRunner.h"
#include "videos/YouTubeSource.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kRows = 20, kCards = 60, kChannel = 300;
const QString kYouTube = QStringLiteral("youtube.com");
QPointer<YouTubeSource> theYouTube;

bool matches(const char *pattern, const QString &text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern))).match(text).hasMatch();
}
QString text(const QJsonValue &v, int longest)
{
    const QString t = v.isDouble() ? QString::number(v.toDouble()) : v.toString();
    return t.simplified().left(longest);
}
QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(1024 * 1024) : QByteArray();
}
// Tests: the stand-in of a site (see AppRunner).
QString standIn(QString url)
{
    static const QString set = QString::fromUtf8(qgetenv("REEL_APPS_SITE"));
    if (const qsizetype at = set.indexOf(QLatin1Char('=')); at > 0 && url.startsWith(set.left(at)))
        url.replace(0, at, set.mid(at + 1));
    return url;
}

} // namespace

bool OutsideApp::siteOk(const QString &site)
{
    static const QStringList home{QStringLiteral("local"), QStringLiteral("lan"), QStringLiteral("home"), QStringLiteral("internal"),
                                  QStringLiteral("localhost"), QStringLiteral("arpa"), QStringLiteral("localdomain")};
    return site.size() <= 120 && matches("(?:[a-z0-9](?:[a-z0-9-]*[a-z0-9])?\\.)+[a-z][a-z0-9-]*[a-z]", site)
        && !home.contains(site.section(QLatin1Char('.'), -1));
}

OutsideApp *OutsideApp::load(const QString &folder, QString *error)
{
    const auto no = [&](const QString &why) -> OutsideApp * {
        if (error)
            *error = why;
        return nullptr;
    };
    QJsonParseError parsed{};
    const QJsonObject o = QJsonDocument::fromJson(contents(folder + QStringLiteral("/app.json")), &parsed).object();
    if (o.isEmpty())
        return no(QStringLiteral("app.json: %1").arg(parsed.error == QJsonParseError::NoError ? QStringLiteral("nothing in it") : parsed.errorString()));
    const QByteArray code = contents(folder + QStringLiteral("/main.ts"));
    // One argument's worth, and plenty: it's text about where films are.
    if (code.isEmpty() || code.size() > 512 * 1024)
        return no(QStringLiteral("main.ts: missing, or too big"));
    std::unique_ptr<OutsideApp> a(new OutsideApp);
    a->m_folder = folder;
    a->m_id = o.value(QStringLiteral("id")).toString();
    a->m_name = text(o.value(QStringLiteral("name")), 24);
    a->m_about = text(o.value(QStringLiteral("about")), 60);
    a->m_more = text(o.value(QStringLiteral("more")), 300);
    a->m_by = text(o.value(QStringLiteral("by")), 60);
    a->m_version = text(o.value(QStringLiteral("version")), 20);
    if (!matches("[a-z][a-z0-9-]{1,30}", a->m_id))
        return no(QStringLiteral("app.json: id has to be small letters, digits and dashes"));
    if (a->m_name.isEmpty())
        return no(QStringLiteral("app.json: name is missing"));
    if (const int kit = o.value(QStringLiteral("reely")).toInt(); kit < 1 || kit > kKit)
        return no(QStringLiteral("app.json: made for another reely (\"reely\": 1 to %1 is this one)").arg(kKit));
    for (const QJsonValue &v : o.value(QStringLiteral("sites")).toArray()) {
        if (!siteOk(v.toString()))
            return no(QStringLiteral("app.json: \"%1\" is no website's name").arg(v.toString()));
        a->m_sites << v.toString();
    }
    if (a->m_sites.isEmpty() || a->m_sites.size() > 10)
        return no(QStringLiteral("app.json: sites has to name one to ten websites"));
    a->m_runner = new AppRunner(a->m_id, code, a->m_sites, a.get());
    if (a->m_sites.contains(kYouTube))
        a->m_runner->setHelper([app = a.get()](const QJsonObject &wish, AppRunner::Reply reply) { app->help(wish, std::move(reply)); });
    return a.release();
}

void OutsideApp::setYouTube(YouTubeSource *youtube) { theYouTube = youtube; }

// Only these two, and only for what is a channel's or a video's name.
void OutsideApp::help(const QJsonObject &wish, std::function<void(const QJsonValue &, const QString &)> reply)
{
    const QString what = wish.value(QStringLiteral("what")).toString(), of = wish.value(QStringLiteral("of")).toString();
    if (!theYouTube)
        return reply({}, QStringLiteral("there's no YouTube on this box"));
    if (what == QLatin1String("channel") && theYouTube->channelIdOk(of)) {
        theYouTube->channel(of, qBound(1, wish.value(QStringLiteral("count")).toInt(30), kChannel), [reply](const QVariantList &videos, const QString &error) {
            QJsonArray out;
            for (const QVariant &v : videos) {
                const QVariantMap m = v.toMap();
                QJsonObject o{{"id", m.value(QStringLiteral("id")).toString()}, {"title", m.value(QStringLiteral("title")).toString()},
                              {"art", m.value(QStringLiteral("thumbUrl")).toString()}};
                if (const int seconds = m.value(QStringLiteral("durationSec")).toInt(); seconds > 0)
                    o.insert(QStringLiteral("seconds"), seconds);
                if (const qint64 at = m.value(QStringLiteral("timestamp")).toLongLong(); at > 0)
                    o.insert(QStringLiteral("about"), at);
                out.append(o);
            }
            reply(out, error);
        });
        return;
    }
    if (what == QLatin1String("video") && YouTubeSource::videoIdOk(of))
        return theYouTube->details(of, reply);
    reply({}, QStringLiteral("\"%1\" is no channel (\"@name\") or video").arg(of.left(80)));
}

QVariantMap OutsideApp::about() const
{
    return {{"key", m_id}, {"name", m_name}, {"about", m_about}, {"more", m_more}, {"by", m_by}, {"version", m_version}, {"sites", m_sites},
            {"icon", m_folder.startsWith(QLatin1Char(':')) ? QStringLiteral("qrc") + m_folder + QStringLiteral("/icon.png")
                                                          : QUrl::fromLocalFile(m_folder + QStringLiteral("/icon.png")).toString()}};
}

void OutsideApp::rest() { m_runner->stop(); }
void OutsideApp::forget() { m_runner->forget(); }
void OutsideApp::setPulled(bool pulled)
{
    m_pulled = pulled;
    m_runner->setBlocked(pulled);
}

QString OutsideApp::silent(const QString &error) const
{
    if (!error.isEmpty())
        return error;
    if (m_pulled)
        return tr("%1 is no longer available.").arg(m_name);
    if (AppRunner::deno().isEmpty())
        return tr("%1 can't be started, because Deno isn't installed on this box.").arg(m_name);
    return tr("%1 didn't answer. Try again in a moment.").arg(m_name);
}

// ---------------------------------------------------------------------------
// What it answers

QString OutsideApp::address(const QJsonValue &v) const
{
    const QString given = v.toString();
    const QUrl url(given, QUrl::StrictMode);
    if (given.size() > 2000 || !url.isValid() || url.scheme() != QLatin1String("https") || url.port() != -1 || !url.userInfo().isEmpty())
        return {};
    for (const QString &site : m_sites)
        if (url.host() == site || url.host().endsWith(QLatin1Char('.') + site))
            return url.toString(QUrl::FullyEncoded);
    // YouTube keeps its pictures somewhere else.
    if (m_sites.contains(kYouTube) && url.host() == QLatin1String("i.ytimg.com"))
        return url.toString(QUrl::FullyEncoded);
    return {};
}

QVariantMap OutsideApp::card(const QJsonValue &v) const
{
    const QString id = v[QStringLiteral("id")].toString(), title = text(v[QStringLiteral("title")], 200);
    if (id.isEmpty() || id.size() > 500 || title.isEmpty())
        return {};
    // Every video has an address, also as its name while it's being opened.
    QString web = address(v[QStringLiteral("web")]);
    if (web.isEmpty())
        web = QStringLiteral("https://%1/#%2").arg(m_sites.constFirst(), QString::fromLatin1(QUrl::toPercentEncoding(id)));
    return {{"key", m_id + QLatin1Char(':') + id}, {"app", m_id}, {"id", id}, {"title", title},
            {"channel", text(v[QStringLiteral("sub")], 100)}, {"channelId", QString()},
            {"thumbUrl", standIn(address(v[QStringLiteral("art")]))}, {"watchUrl", web},
            {"durationSec", int(qBound(0.0, v[QStringLiteral("seconds")].toDouble(), 1e6))}, {"timestamp", 0}, {"live", false},
            {"shape", v[QStringLiteral("kind")].toString() == QLatin1String("poster") ? QStringLiteral("poster") : QString()},
            {"page", m_runner->can().contains(QStringLiteral("open"))}};
}

QVariantList OutsideApp::rows(const QJsonValue &v) const
{
    QVariantList out;
    for (const QJsonValue &r : v.toArray()) {
        QVariantList videos;
        for (const QJsonValue &c : r[QStringLiteral("items")].toArray())
            if (const QVariantMap m = card(c); !m.isEmpty() && videos.size() < kCards)
                videos << m;
        const QString title = text(r[QStringLiteral("title")], 80);
        if (!videos.isEmpty() && out.size() < kRows)
            out << QVariantMap{{"id", QStringLiteral("own:") + title}, {"title", title}, {"videos", videos}};
    }
    return out;
}

void OutsideApp::home(PageReply reply)
{
    m_runner->ask(QStringLiteral("home"), {}, [this, reply](const QJsonValue &a, const QString &error) {
        if (!a.isArray())
            reply({}, silent(error));
        else
            reply({{"rows", rows(a)}}, {});
    }, [this, reply](const QJsonValue &soFar) {
        if (const QVariantList first = rows(soFar); !first.isEmpty())
            reply({{"rows", first}, {"more", true}}, {});
    });
}

void OutsideApp::page(const QString &id, PageReply reply)
{
    m_runner->ask(QStringLiteral("open"), id, [this, reply](const QJsonValue &a, const QString &error) {
        const QString title = text(a[QStringLiteral("title")], 200);
        if (title.isEmpty()) {
            reply({}, silent(error));
            return;
        }
        QStringList facts;
        for (const QJsonValue &f : a[QStringLiteral("facts")].toArray())
            if (const QString t = text(f, 80); !t.isEmpty() && facts.size() < 8)
                facts << t;
        reply({{"title", title}, {"facts", facts.join(QStringLiteral(" · "))}, {"text", a[QStringLiteral("text")].toString().trimmed().left(1200)},
               {"art", standIn(address(a[QStringLiteral("art")]))}, {"from", text(a[QStringLiteral("from")], 80)},
               {"rows", rows(a[QStringLiteral("rows")])}}, {});
    });
}

QObject *OutsideApp::search(const QString &words, Reply reply)
{
    auto *job = new QObject(this);
    const int asked = m_runner->ask(QStringLiteral("search"), words.left(200), [this, reply, job = QPointer<QObject>(job)](const QJsonValue &a, const QString &error) {
        if (job)
            job->deleteLater();
        QVariantList videos;
        for (const QJsonValue &c : a.toArray())
            if (const QVariantMap m = card(c); !m.isEmpty() && videos.size() < kCards)
                videos << m;
        reply(videos, a.isArray() ? QString() : silent(error));
    });
    job->setProperty("asked", asked);
    return job;
}

void OutsideApp::cancel(QObject *job)
{
    if (!job || job->parent() != this)
        return;
    m_runner->cancel(job->property("asked").toInt());
    job->deleteLater();
}

bool OutsideApp::resolve(const QVariantMap &video, bool simple, StreamReply reply)
{
    Q_UNUSED(simple)
    m_runner->ask(QStringLiteral("play"), video.value(QStringLiteral("id")).toString(), [this, reply](const QJsonValue &a, const QString &error) {
        // A part of it: from here to there, in seconds.
        const double from = qBound(0.0, a[QStringLiteral("from")].toDouble(), 1e6), to = qBound(0.0, a[QStringLiteral("to")].toDouble(), 1e6);
        QVariantMap streams{{"from", from}, {"to", to > from ? to : 0.0}};
        // On YouTube: where its streams are is for reely's yt-dlp to find.
        if (const QString id = a[QStringLiteral("youtube")].toString(); m_sites.contains(kYouTube) && YouTubeSource::videoIdOk(id)) {
            streams.insert(QStringLiteral("page"), QStringLiteral("https://www.youtube.com/watch?v=") + id);
            reply(streams, {});
            return;
        }
        const QString url = address(a[QStringLiteral("url")]);
        if (url.isEmpty()) {
            reply({}, silent(error));
            return;
        }
        streams.insert(QStringLiteral("url"), standIn(url));
        streams.insert(QStringLiteral("audioUrl"), QString());
        reply(streams, {});
    });
    return true;
}
