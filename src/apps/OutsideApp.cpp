#include "OutsideApp.h"

#include <limits>

#include "AppRunner.h"
#include "videos/Listening.h"
#include "videos/PeerTubeSource.h"
#include "videos/YouTubeSource.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSaveFile>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kRows = 20, kCards = 60, kChannel = 300;
// A page to read: blocks, the longest paragraph, and the text of all of them.
constexpr int kSettings = 10, kShapes = 600;
constexpr int kBlocks = 300, kParagraph = 5000, kReading = 120000;
constexpr int kChartPoints = 60;   // labels on a chart
const QString kYouTube = QStringLiteral("youtube.com");
const QString kPeerTube = QStringLiteral("sepiasearch.org");
const QString kRadio = QStringLiteral("radio-browser.info");
const QString kPodcasts = QStringLiteral("itunes.apple.com");
constexpr qsizetype kMemory = 64 * 1024;
QPointer<YouTubeSource> theYouTube;
QPointer<PeerTubeSource> thePeerTube;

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
    a->m_kit = o.value(QStringLiteral("reely")).toInt();
    for (const QJsonValue &v : o.value(QStringLiteral("sites")).toArray()) {
        if (!siteOk(v.toString()))
            return no(QStringLiteral("app.json: \"%1\" is no website's name").arg(v.toString()));
        a->m_sites << v.toString();
    }
    // Without any: a game or a clock, from "reely": 9 on.
    if ((a->m_sites.isEmpty() && o.value(QStringLiteral("reely")).toInt() < 9) || a->m_sites.size() > 10)
        return no(QStringLiteral("app.json: sites has to name one to ten websites"));
    // Short messages: how often it looks, in minutes.
    if (const QJsonValue w = o.value(QStringLiteral("watch")); !w.isUndefined()) {
        if (!w.isDouble() || w.toInt() < 5 || w.toInt() > 1440)
            return no(QStringLiteral("app.json: watch is how often it looks, in minutes: 5 to 1440"));
        a->m_watchEvery = w.toInt();
    }
    // Its settings: what it may ask people, each with what's chosen at first.
    const QJsonValue wanted = o.value(QStringLiteral("settings"));
    if (!wanted.isUndefined() && !(wanted.isArray() && wanted.toArray().size() <= kSettings))
        return no(QStringLiteral("app.json: settings is a list of up to %1").arg(kSettings));
    for (const QJsonValue &v : wanted.toArray()) {
        const QString id = v[QStringLiteral("id")].toString(), label = text(v[QStringLiteral("label")], 60), kind = v[QStringLiteral("kind")].toString();
        if (!matches("[a-z][a-z0-9_-]{0,39}", id) || label.isEmpty())
            return no(QStringLiteral("app.json: a setting needs an id (small letters) and a label"));
        QJsonObject s{{"id", id}, {"label", label}, {"kind", kind}};
        if (kind == QLatin1String("switch")) {
            s.insert(QStringLiteral("default"), v[QStringLiteral("default")].toBool());
        } else if (kind == QLatin1String("choice")) {
            QJsonArray choices;
            for (const QJsonValue &c : v[QStringLiteral("choices")].toArray()) {
                const QString value = c[QStringLiteral("value")].toString(), shown = text(c[QStringLiteral("label")], 60);
                if (value.size() <= 100 && !shown.isEmpty() && choices.size() < 40)
                    choices.append(QJsonObject{{"value", value}, {"label", shown}});
            }
            const QString first = v[QStringLiteral("default")].toString();
            if (choices.size() < 2 || std::none_of(choices.cbegin(), choices.cend(), [&](const QJsonValue &c) { return c[QStringLiteral("value")].toString() == first; }))
                return no(QStringLiteral("app.json: the setting \"%1\" needs 2 to 40 choices, and one of them as its default").arg(id));
            s.insert(QStringLiteral("choices"), choices);
            s.insert(QStringLiteral("default"), first);
        } else {
            return no(QStringLiteral("app.json: a setting is a \"choice\" or a \"switch\""));
        }
        a->m_settings.append(s);
    }
    a->m_runner = new AppRunner(a->m_id, code, a->m_sites, a.get());
    a->m_follow = o.value(QStringLiteral("follow")).toBool();
    a->m_runner->setHelper([app = a.get()](const QJsonObject &wish, AppRunner::Reply reply) { app->help(wish, std::move(reply)); });
    return a.release();
}

void OutsideApp::setYouTube(YouTubeSource *youtube) { theYouTube = youtube; }

void OutsideApp::setPeerTube(PeerTubeSource *peertube) { thePeerTube = peertube; }

namespace {
// A video as an app gets it (Tube and Card in apps/reely.ts).
QJsonObject forApp(const QVariantMap &m, bool card)
{
    QJsonObject o{{"id", m.value(QStringLiteral("id")).toString()}, {"title", m.value(QStringLiteral("title")).toString()},
                  {"art", m.value(QStringLiteral("thumbUrl")).toString()}};
    if (const int seconds = m.value(QStringLiteral("durationSec")).toInt(); seconds > 0)
        o.insert(QStringLiteral("seconds"), seconds);
    if (const qint64 at = m.value(QStringLiteral("timestamp")).toLongLong(); at > 0)
        o.insert(card ? QStringLiteral("at") : QStringLiteral("about"), at);
    if (m.value(QStringLiteral("live")).toBool())
        o.insert(QStringLiteral("live"), true);
    const QString id = m.value(QStringLiteral("channelId")).toString(), name = m.value(QStringLiteral("channel")).toString();
    if (!id.isEmpty() && !name.isEmpty())
        o.insert(QStringLiteral("by"), QJsonObject{{"id", id}, {"name", name}});
    if (card) {
        o.insert(QStringLiteral("kind"), QStringLiteral("video"));
        o.insert(QStringLiteral("sub"), name);
        o.insert(QStringLiteral("web"), m.value(QStringLiteral("watchUrl")).toString());
    }
    return o;
}
QJsonArray forApp(const QVariantList &videos, bool cards)
{
    QJsonArray out;
    for (const QVariant &v : videos)
        out.append(forApp(v.toMap(), cards));
    return out;
}
} // namespace

// What an app may ask of reely: nothing but these, and only of the sites it
// named (the person who added it saw them).
void OutsideApp::help(const QJsonObject &wish, std::function<void(const QJsonValue &, const QString &)> reply)
{
    const QString what = wish.value(QStringLiteral("what")).toString(), of = wish.value(QStringLiteral("of")).toString();
    const int count = qBound(1, wish.value(QStringLiteral("count")).toInt(30), kChannel);
    if (what == QLatin1String("settings"))
        return reply(settingValues(), {});
    if (what == QLatin1String("recall") || what == QLatin1String("remember"))
        return remember(of, what == QLatin1String("recall") ? QJsonValue(QJsonValue::Undefined) : wish.value(QStringLiteral("value")), std::move(reply));
    if (what.startsWith(QLatin1String("radio-")) || what.startsWith(QLatin1String("podcast"))) {
        const bool radio = what.startsWith(QLatin1String("radio-"));
        if (!m_sites.contains(radio ? kRadio : kPodcasts))
            return reply({}, QStringLiteral("this app can't use %1: \"%2\" isn't in its sites").arg(radio ? QStringLiteral("radio") : QStringLiteral("podcasts"), radio ? kRadio : kPodcasts));
        Listening *l = Listening::the();
        if (!l)
            return reply({}, QStringLiteral("there's no radio on this box"));
        if (what == QLatin1String("radio-search") && !of.trimmed().isEmpty())
            return l->radioSearch(of, qMin(count, 100), std::move(reply));
        if (what == QLatin1String("radio-tag") && !of.trimmed().isEmpty())
            return l->radioTag(of, qMin(count, 100), std::move(reply));
        if (what == QLatin1String("radio-top"))
            return l->radioTop(of, qMin(count, 100), std::move(reply));
        if (what == QLatin1String("podcast-search") && !of.trimmed().isEmpty())
            return l->podcastSearch(of, qMin(count, 50), std::move(reply));
        if (what == QLatin1String("podcast") && Listening::podcastIdOk(of))
            return l->podcast(of, std::move(reply));
        return reply({}, QStringLiteral("\"%1\" is nothing to look for").arg(of.left(80)));
    }
    if (what.startsWith(QLatin1String("peertube-"))) {
        if (!m_sites.contains(kPeerTube))
            return reply({}, QStringLiteral("this app can't use PeerTube: \"%1\" isn't in its sites").arg(kPeerTube));
        return helpPeerTube(what, of, count, std::move(reply));
    }
    if (!m_sites.contains(kYouTube))
        return reply({}, QStringLiteral("this app can't use YouTube: \"%1\" isn't in its sites").arg(kYouTube));
    helpYouTube(what, of, count, std::move(reply));
}

void OutsideApp::endSearch()
{
    if (m_search && theYouTube)
        theYouTube->cancel(m_search);
    m_search = nullptr;
    ++m_searchGen;
    if (const auto reply = std::exchange(m_searchReply, nullptr))
        reply({}, QStringLiteral("another search came after it"));
}

void OutsideApp::helpYouTube(const QString &what, const QString &of, int count, std::function<void(const QJsonValue &, const QString &)> reply)
{
    if (!theYouTube)
        return reply({}, QStringLiteral("there's no YouTube on this box"));
    if (what == QLatin1String("search") && !of.trimmed().isEmpty()) {
        endSearch();
        m_searchReply = std::move(reply);
        m_search = theYouTube->search(of.left(200), [app = QPointer<OutsideApp>(this), gen = m_searchGen](const QVariantList &videos, const QString &error) {
            if (!app || app->m_searchGen != gen)
                return;
            app->m_search = nullptr;
            if (const auto answer = std::exchange(app->m_searchReply, nullptr))
                answer(forApp(videos, false), error);
        });
        return;
    }
    if (what == QLatin1String("channel") && theYouTube->channelIdOk(of)) {
        theYouTube->channel(of, count, [reply](const QVariantList &videos, const QString &error) { reply(forApp(videos, false), error); });
        return;
    }
    if (what == QLatin1String("video") && YouTubeSource::videoIdOk(of))
        return theYouTube->details(of, reply);
    reply({}, QStringLiteral("\"%1\" is no channel (\"@name\") or video").arg(of.left(80)));
}

void OutsideApp::helpPeerTube(const QString &what, const QString &of, int count, std::function<void(const QJsonValue &, const QString &)> reply)
{
    if (!thePeerTube)
        return reply({}, QStringLiteral("there's no PeerTube on this box"));
    const VideoSource::Reply cards = [reply](const QVariantList &videos, const QString &error) { reply(forApp(videos, true), error); };
    if (what == QLatin1String("peertube-search") && !of.trimmed().isEmpty())
        thePeerTube->search(of.left(200), cards);
    else if (what == QLatin1String("peertube-channel") && thePeerTube->channelIdOk(of))
        thePeerTube->channel(of, qMin(count, 100), cards);
    else if (what == QLatin1String("peertube-newest") && PeerTubeSource::siteOk(of))
        thePeerTube->newest(of, qMin(count, 100), cards);
    else
        reply({}, QStringLiteral("\"%1\" is no channel (\"name@site\") or site").arg(of.left(80)));
}

// ---------------------------------------------------------------------------
// What it remembers: one small file per app, which only reely touches.

QString OutsideApp::memoryPath(const QString &id)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/app-memory/%1.json").arg(id);
}

// value undefined: only look. null: forget it.
void OutsideApp::remember(const QString &key, const QJsonValue &value, std::function<void(const QJsonValue &, const QString &)> reply)
{
    if (key.isEmpty() || key.size() > 100)
        return reply({}, QStringLiteral("a name of 1 to 100 characters is needed to remember something"));
    const QString path = memoryPath(m_id);
    QJsonObject all = QJsonDocument::fromJson(contents(path)).object();
    if (value.isUndefined())
        return reply(all.contains(key) ? all.value(key) : QJsonValue(), {});
    if (value.isNull())
        all.remove(key);
    else
        all.insert(key, value);
    const QByteArray text = QJsonDocument(all).toJson(QJsonDocument::Compact);
    if (text.size() > kMemory)
        return reply({}, QStringLiteral("An app can remember 64 kB, and this is more."));
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size() || !f.commit())
        return reply({}, QStringLiteral("it couldn't be written"));
    reply({}, {});
}

QVariantMap OutsideApp::about() const
{
    return {{"key", m_id}, {"name", m_name}, {"about", m_about}, {"more", m_more}, {"by", m_by}, {"version", m_version}, {"sites", m_sites}, {"follow", m_follow},
            {"search", m_runner && m_runner->can().contains(QStringLiteral("search"))}, {"watch", m_watchEvery},
            {"icon", m_folder.startsWith(QLatin1Char(':')) ? QStringLiteral("qrc") + m_folder + QStringLiteral("/icon.png")
                                                          : QUrl::fromLocalFile(m_folder + QStringLiteral("/icon.png")).toString()}};
}

void OutsideApp::rest()
{
    m_runner->stop();
    endSearch();
}
void OutsideApp::forget()
{
    m_runner->forget();
    QFile::remove(memoryPath(m_id));
    QFile::remove(settingsPath(m_id));
}

namespace {
// One of a choice's values, or true or false for a switch.
bool allowed(const QJsonValue &setting, const QJsonValue &v)
{
    if (setting[QStringLiteral("kind")].toString() == QLatin1String("switch"))
        return v.isBool();
    const QJsonArray choices = setting[QStringLiteral("choices")].toArray();
    return v.isString() && std::any_of(choices.cbegin(), choices.cend(), [&](const QJsonValue &c) { return c[QStringLiteral("value")].toString() == v.toString(); });
}
} // namespace

QString OutsideApp::settingsPath(const QString &id)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/app-settings/%1.json").arg(id);
}

QJsonObject OutsideApp::settingValues() const
{
    const QJsonObject chosen = QJsonDocument::fromJson(contents(settingsPath(m_id))).object();
    QJsonObject out;
    for (const QJsonValue &s : m_settings) {
        const QString id = s[QStringLiteral("id")].toString();
        QJsonValue v = chosen.value(id);
        // Only what may be chosen now: a newer version may have other choices.
        const bool fine = allowed(s, v);
        out.insert(id, fine ? v : s[QStringLiteral("default")]);
    }
    return out;
}

QVariantList OutsideApp::settings() const
{
    const QJsonObject values = settingValues();
    QVariantList out;
    for (const QJsonValue &s : m_settings) {
        QVariantMap m = s.toObject().toVariantMap();
        m.insert(QStringLiteral("value"), values.value(s[QStringLiteral("id")].toString()).toVariant());
        out << m;
    }
    return out;
}

bool OutsideApp::setSetting(const QString &id, const QVariant &value)
{
    QJsonObject all = QJsonDocument::fromJson(contents(settingsPath(m_id))).object();
    for (const QJsonValue &s : m_settings) {
        if (s[QStringLiteral("id")].toString() != id)
            continue;
        const QJsonValue v = QJsonValue::fromVariant(value);
        const bool fine = allowed(s, v);
        if (!fine)
            return false;
        all.insert(id, v);
        const QString path = settingsPath(m_id);
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile f(path);
        const QByteArray bytes = QJsonDocument(all).toJson(QJsonDocument::Compact);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
    }
    return false;
}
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
    // Radio stations and podcasts: the pictures reely got for it.
    if ((m_sites.contains(kRadio) || m_sites.contains(kPodcasts)) && Listening::the() && Listening::the()->gave(given))
        return given;
    const QUrl url(given, QUrl::StrictMode);
    if (given.size() > 2000 || !url.isValid() || url.scheme() != QLatin1String("https") || url.port() != -1 || !url.userInfo().isEmpty())
        return {};
    for (const QString &site : m_sites)
        if (url.host() == site || url.host().endsWith(QLatin1Char('.') + site))
            return url.toString(QUrl::FullyEncoded);
    // YouTube keeps its pictures somewhere else.
    if (m_sites.contains(kYouTube) && url.host() == QLatin1String("i.ytimg.com"))
        return url.toString(QUrl::FullyEncoded);
    // PeerTube is many sites: only their pictures, and a video's page.
    if (m_sites.contains(kPeerTube) && PeerTubeSource::siteOk(url.host())
        && (url.path().startsWith(QLatin1String("/lazy-static/")) || url.path().startsWith(QLatin1String("/static/"))
            || url.path().startsWith(QLatin1String("/videos/watch/"))))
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
        web = QStringLiteral("%1/#%2").arg(m_sites.isEmpty() ? QStringLiteral("app://") + m_id : QStringLiteral("https://") + m_sites.constFirst(),
                                           QString::fromLatin1(QUrl::toPercentEncoding(id)));
    // The channel, when people can follow it here.
    const QJsonValue by = v[QStringLiteral("by")];
    const QString channelId = channelIdOk(by[QStringLiteral("id")].toString()) ? by[QStringLiteral("id")].toString() : QString();
    const QString sub = text(channelId.isEmpty() ? v[QStringLiteral("sub")] : by[QStringLiteral("name")], 100);
    // Something to listen to plays at once, in reely's music player.
    const QString kind = v[QStringLiteral("kind")].toString();
    const bool sound = kind == QLatin1String("sound");
    // A screen of its own: a game, a board. OK opens it.
    const bool screen = kind == QLatin1String("screen") && m_runner->can().contains(QStringLiteral("screen"));
    return {{"key", m_id + QLatin1Char(':') + id}, {"app", m_id}, {"id", id}, {"title", title},
            {"channel", sub}, {"channelId", sub.isEmpty() ? QString() : channelId},
            {"thumbUrl", screen && address(v[QStringLiteral("art")]).isEmpty() ? about().value(QStringLiteral("icon")).toString() : standIn(address(v[QStringLiteral("art")]))}, {"watchUrl", web},
            {"durationSec", int(qBound(0.0, v[QStringLiteral("seconds")].toDouble(), 1e6))}, {"timestamp", qint64(qBound(0.0, v[QStringLiteral("at")].toDouble(), 1e11))}, {"live", v[QStringLiteral("live")].toBool()},
            {"shape", kind == QLatin1String("poster") ? QStringLiteral("poster") : sound || kind == QLatin1String("album") ? QStringLiteral("square") : QString()},
            {"read", kind == QLatin1String("article")}, {"sound", sound}, {"screen", screen},
            {"page", !sound && !screen && m_runner->can().contains(QStringLiteral("open"))}};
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
               {"rows", rows(a[QStringLiteral("rows")])}, {"read", reading(a[QStringLiteral("read")])}}, {});
    });
}

namespace {
QString colour(const QJsonValue &v, const QString &otherwise)
{
    static const QRegularExpression hex(QStringLiteral("^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    const QString c = v.toString();
    if (!hex.match(c).hasMatch())
        return otherwise;
    // Qt reads #aarrggbb; the web, and apps, write #rrggbbaa.
    return c.size() == 9 ? QLatin1Char('#') + c.right(2) + c.mid(1, 6) : c;
}
double number(const QJsonValue &v, double lowest, double highest, double otherwise = 0)
{
    return v.isDouble() && std::isfinite(v.toDouble()) ? qBound(lowest, v.toDouble(), highest) : otherwise;
}
} // namespace

QVariantMap OutsideApp::scene(const QJsonValue &v) const
{
    if (!v.isObject())
        return {};
    QVariantList shapes;
    for (const QJsonValue &s : v[QStringLiteral("shapes")].toArray()) {
        if (shapes.size() >= kShapes)
            break;
        const QString kind = s[QStringLiteral("kind")].toString();
        const auto at = [&](const char *k) { return number(s[QLatin1String(k)], -4000, 6000); };
        QVariantMap m{{"kind", kind}, {"x", at("x")}, {"y", at("y")}, {"opacity", number(s[QStringLiteral("opacity")], 0, 1, 1)}};
        if (kind == QLatin1String("box")) {
            m.insert({{"w", number(s[QStringLiteral("w")], 0, 6000)}, {"h", number(s[QStringLiteral("h")], 0, 6000)},
                      {"color", colour(s[QStringLiteral("color")], QStringLiteral("#00000000"))}, {"radius", number(s[QStringLiteral("radius")], 0, 3000)},
                      {"border", number(s[QStringLiteral("border")], 0, 200)}, {"borderColor", colour(s[QStringLiteral("borderColor")], QStringLiteral("#ffffff"))}});
        } else if (kind == QLatin1String("circle")) {
            m.insert({{"r", number(s[QStringLiteral("r")], 0, 3000)}, {"color", colour(s[QStringLiteral("color")], QStringLiteral("#00000000"))},
                      {"border", number(s[QStringLiteral("border")], 0, 200)}, {"borderColor", colour(s[QStringLiteral("borderColor")], QStringLiteral("#ffffff"))}});
        } else if (kind == QLatin1String("line")) {
            m.insert({{"x2", at("x2")}, {"y2", at("y2")}, {"width", number(s[QStringLiteral("width")], 0, 200, 4)},
                      {"color", colour(s[QStringLiteral("color")], QStringLiteral("#ffffff"))}});
        } else if (kind == QLatin1String("text")) {
            const QString words = s[QStringLiteral("text")].toString().left(500);
            if (words.trimmed().isEmpty())
                continue;
            const QString align = s[QStringLiteral("align")].toString();
            m.insert({{"text", words}, {"size", number(s[QStringLiteral("size")], 8, 600, 40)}, {"w", number(s[QStringLiteral("w")], 0, 6000)},
                      {"color", colour(s[QStringLiteral("color")], QStringLiteral("#ffffff"))}, {"bold", s[QStringLiteral("bold")].toBool()},
                      {"align", align == QLatin1String("center") || align == QLatin1String("right") ? align : QStringLiteral("left")}});
        } else if (kind == QLatin1String("picture")) {
            const QString url = standIn(address(s[QStringLiteral("url")]));
            if (url.isEmpty())
                continue;
            m.insert({{"url", url}, {"w", number(s[QStringLiteral("w")], 0, 6000)}, {"h", number(s[QStringLiteral("h")], 0, 6000)},
                      {"radius", number(s[QStringLiteral("radius")], 0, 3000)}});
        } else {
            continue;
        }
        shapes << m;
    }
    return {{"background", colour(v[QStringLiteral("background")], QStringLiteral("#0b0c0f"))}, {"shapes", shapes},
            {"after", v[QStringLiteral("after")].isDouble() ? int(number(v[QStringLiteral("after")], 100, 600000)) : 0},
            {"say", text(v[QStringLiteral("say")], 200)}, {"done", v[QStringLiteral("done")].toBool()}};
}

QVariantList OutsideApp::notes(const QJsonValue &v) const
{
    QVariantList out;
    for (const QJsonValue &n : v.toArray()) {
        const QString id = n[QStringLiteral("id")].toString(), words = text(n[QStringLiteral("text")], 140);
        if (id.isEmpty() || id.size() > 200 || words.isEmpty() || out.size() >= 5)
            continue;
        out << QVariantMap{{"id", id}, {"text", words}, {"sub", text(n[QStringLiteral("sub")], 140)}, {"art", standIn(address(n[QStringLiteral("art")]))}};
    }
    return out;
}

void OutsideApp::watch(Reply reply)
{
    // Asked also before it ran once: what it can is only known after that.
    if (!m_watchEvery)
        return reply({}, {});
    m_runner->ask(QStringLiteral("watch"), {}, [this, reply](const QJsonValue &a, const QString &error) { reply(notes(a), silent(error)); });
}

void OutsideApp::screen(const QString &what, const QString &of, PageReply reply)
{
    if (!m_runner->can().contains(what == QLatin1String("start") ? QStringLiteral("screen") : what))
        return reply({}, QStringLiteral("this app has no screen"));
    static const QStringList keys{QStringLiteral("up"), QStringLiteral("down"), QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("ok"),
                                  QStringLiteral("menu"), QStringLiteral("play"), QStringLiteral("previous"), QStringLiteral("next")};
    if (what == QLatin1String("key") && !keys.contains(of))
        return reply({}, QStringLiteral("no such key"));
    m_runner->ask(what == QLatin1String("start") ? QStringLiteral("screen") : what, of.left(500), [this, reply](const QJsonValue &a, const QString &error) {
        const QVariantMap s = scene(a);
        reply(s, s.isEmpty() ? silent(error) : QString());
    });
}

// Spoken to: from "reely": 12 on, when its main.ts has voice.
bool OutsideApp::listens() const
{
    return m_kit >= 12 && m_runner->can().contains(QStringLiteral("voice"));
}

void OutsideApp::ask(const QString &words, PageReply reply)
{
    if (m_kit < 12)
        return reply({}, {});
    m_runner->ask(QStringLiteral("voice"), words.left(300), [this, reply](const QJsonValue &a, const QString &error) {
        if (!a.isObject())
            return reply({}, silent(error));
        QVariantMap out;
        if (const QString say = text(a[QStringLiteral("say")], 200); !say.isEmpty())
            out.insert(QStringLiteral("say"), say);
        if (const QString look = text(a[QStringLiteral("search")], 100); !look.isEmpty())
            out.insert(QStringLiteral("search"), look);
        for (const char *what : {"open", "play"})
            if (const QVariantMap c = card(a[QLatin1String(what)]); !c.isEmpty())
                out.insert(QLatin1String(what), c);
        reply(out, out.isEmpty() ? QStringLiteral("nothing") : QString());
    });
}

QVariantList OutsideApp::reading(const QJsonValue &v) const
{
    QVariantList out;
    qsizetype all = 0;
    for (const QJsonValue &b : v.toArray()) {
        if (out.size() >= kBlocks || all >= kReading)
            break;
        QVariantMap m;
        if (const QString t = text(b[QStringLiteral("heading")], 200); !t.isEmpty()) {
            m = {{"kind", "heading"}, {"text", t}};
        } else if (const QString para = b[QStringLiteral("text")].toString().trimmed(); !para.isEmpty()) {
            // A paragraph keeps its own line breaks, not much more.
            QString p = para.left(kParagraph);
            p.replace(QRegularExpression(QStringLiteral("[ \\t\\r]+")), QStringLiteral(" ")).replace(QRegularExpression(QStringLiteral("\\n{3,}")), QStringLiteral("\n\n"));
            m = {{"kind", "text"}, {"text", p}};
        } else if (const QString url = standIn(address(b[QStringLiteral("picture")])); !url.isEmpty()) {
            m = {{"kind", "picture"}, {"url", url}, {"caption", text(b[QStringLiteral("caption")], 300)}};
        } else if (const QString q = text(b[QStringLiteral("quote")], 1000); !q.isEmpty()) {
            m = {{"kind", "quote"}, {"text", q}, {"by", text(b[QStringLiteral("by")], 100)}};
        } else if (b[QStringLiteral("list")].isArray()) {
            QStringList items;
            for (const QJsonValue &i : b[QStringLiteral("list")].toArray())
                if (const QString item = text(i, 500); !item.isEmpty() && items.size() < 30)
                    items << item;
            if (!items.isEmpty())
                m = {{"kind", "list"}, {"items", items}};
        } else if (const QString words = text(b[QStringLiteral("link")], 200), id = b[QStringLiteral("id")].toString();
                   !words.isEmpty() && !id.isEmpty() && id.size() <= 500 && m_runner->can().contains(QStringLiteral("open"))) {
            m = {{"kind", "link"}, {"text", words}, {"id", id}, {"key", m_id + QLatin1Char(':') + id}, {"app", m_id}};
        } else if (m_kit >= 11 && b[QStringLiteral("chart")].isObject()) {
            m = chart(b[QStringLiteral("chart")]);
        } else if (m_kit >= 11 && b[QStringLiteral("map")].isObject()) {
            m = map(b[QStringLiteral("map")]);
        }
        if (m.isEmpty())
            continue;
        all += m.value(QStringLiteral("text")).toString().size() + 50;
        out << m;
    }
    return out;
}

// A chart: lines or bars over a few labels, up to four series. Numbers only;
// a value that isn't a number is a gap. The scale goes from the lowest to the
// highest value (from 0 for bars, unless values go below it).
QVariantMap OutsideApp::chart(const QJsonValue &c) const
{
    const QString kind = c[QStringLiteral("kind")].toString();
    if (kind != QLatin1String("line") && kind != QLatin1String("bar"))
        return {};
    QStringList labels;
    for (const QJsonValue &l : c[QStringLiteral("labels")].toArray())
        if (labels.size() < kChartPoints)
            labels << text(l, 40);
    if (labels.size() < 2)
        return {};
    QVariantList series;
    double low = std::numeric_limits<double>::max(), high = std::numeric_limits<double>::lowest();
    for (const QJsonValue &one : c[QStringLiteral("series")].toArray()) {
        if (series.size() >= 4)
            break;
        QVariantList values;
        bool any = false;
        const QJsonArray given = one[QStringLiteral("values")].toArray();
        for (int i = 0; i < labels.size(); ++i) {
            const QJsonValue v = given.at(i);
            if (v.isDouble() && std::isfinite(v.toDouble())) {
                values << v.toDouble();
                low = std::min(low, v.toDouble());
                high = std::max(high, v.toDouble());
                any = true;
            } else {
                values << QVariant();       // a gap
            }
        }
        if (any)
            series << QVariantMap{{"name", text(one[QStringLiteral("name")], 40)}, {"values", values}};
    }
    if (series.isEmpty())
        return {};
    if (kind == QLatin1String("bar"))
        low = std::min(low, 0.0), high = std::max(high, 0.0);
    if (high - low < 1e-9)
        high = low + 1;
    return {{"kind", "chart"}, {"type", kind}, {"title", text(c[QStringLiteral("title")], 120)}, {"unit", text(c[QStringLiteral("unit")], 20)},
            {"labels", labels}, {"series", series}, {"low", low}, {"high", high}, {"caption", text(c[QStringLiteral("caption")], 300)}};
}

// A map: a place and how near (zoom 2, the world, to 17, a street), with up
// to 50 pins. reely draws it from OpenStreetMap's pictures itself, so the app
// needs no site for it.
QVariantMap OutsideApp::map(const QJsonValue &m) const
{
    const auto place = [](const QJsonValue &v, double &lat, double &lon) {
        lat = v[QStringLiteral("lat")].toDouble(qQNaN());
        lon = v[QStringLiteral("lon")].toDouble(qQNaN());
        return std::isfinite(lat) && std::isfinite(lon) && std::abs(lat) <= 85 && std::abs(lon) <= 180;
    };
    double lat = 0, lon = 0;
    QVariantList pins;
    for (const QJsonValue &p : m[QStringLiteral("pins")].toArray()) {
        double a = 0, b = 0;
        if (pins.size() < 50 && place(p, a, b))
            pins << QVariantMap{{"lat", a}, {"lon", b}, {"label", text(p[QStringLiteral("label")], 60)}};
    }
    if (!place(m, lat, lon)) {
        if (pins.isEmpty())
            return {};
        lat = pins.first().toMap().value(QStringLiteral("lat")).toDouble();      // around the first pin
        lon = pins.first().toMap().value(QStringLiteral("lon")).toDouble();
    }
    const int zoom = qBound(2, m[QStringLiteral("zoom")].toInt(10), 17);
    // REEL_MAP_TILES: a stand-in for the tiles, for testing.
    static const QString tiles = qEnvironmentVariable("REEL_MAP_TILES", QStringLiteral("https://tile.openstreetmap.org"));
    return {{"kind", "map"}, {"lat", lat}, {"lon", lon}, {"zoom", zoom}, {"pins", pins}, {"caption", text(m[QStringLiteral("caption")], 300)}, {"tiles", tiles}};
}

bool OutsideApp::channelIdOk(const QString &channelId) const
{
    return m_follow && !channelId.isEmpty() && channelId.size() <= 200
        && std::none_of(channelId.cbegin(), channelId.cend(), [](QChar c) { return c.unicode() < 32; });
}

QObject *OutsideApp::channel(const QString &channelId, int count, Reply reply)
{
    if (!m_follow) {
        reply({}, {});
        return nullptr;
    }
    m_runner->ask(QStringLiteral("channel"), channelId, [this, reply, count](const QJsonValue &a, const QString &error) {
        QVariantList videos;
        for (const QJsonValue &c : a.toArray())
            if (const QVariantMap m = card(c); !m.isEmpty() && videos.size() < count)
                videos << m;
        reply(videos, a.isArray() ? QString() : silent(error));
    }, {}, count);
    return nullptr;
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
    endSearch();
    job->deleteLater();
}

bool OutsideApp::resolve(const QVariantMap &video, bool simple, StreamReply reply)
{
    m_runner->ask(QStringLiteral("play"), video.value(QStringLiteral("id")).toString(), [this, reply, simple](const QJsonValue &a, const QString &error) {
        // A part of it: from here to there, in seconds.
        const double from = qBound(0.0, a[QStringLiteral("from")].toDouble(), 1e6), to = qBound(0.0, a[QStringLiteral("to")].toDouble(), 1e6);
        QVariantMap streams{{"from", from}, {"to", to > from ? to : 0.0}};
        // On YouTube: where its streams are is for reely's yt-dlp to find.
        if (const QString id = a[QStringLiteral("youtube")].toString(); m_sites.contains(kYouTube) && YouTubeSource::videoIdOk(id)) {
            streams.insert(QStringLiteral("page"), QStringLiteral("https://www.youtube.com/watch?v=") + id);
            reply(streams, {});
            return;
        }
        // Radio and podcasts: where it is, the directory and the feed say.
        const QString station = a[QStringLiteral("radio")].toString(), episode = a[QStringLiteral("podcast")].toString();
        if (Listening *l = Listening::the(); l && ((!station.isEmpty() && m_sites.contains(kRadio)) || (!episode.isEmpty() && m_sites.contains(kPodcasts)))) {
            const auto found = [reply](const QVariantMap &sound, const QString &problem) {
                const QVariantMap heard{{"url", sound.value(QStringLiteral("url"))}, {"audioUrl", QString()}, {"sound", sound}};
                reply(problem.isEmpty() ? heard : QVariantMap(), problem);
            };
            if (!station.isEmpty())
                l->station(station, found);
            else
                l->episode(episode, found);
            return;
        }
        // On PeerTube: its site says where the film is.
        if (const QString id = a[QStringLiteral("peertube")].toString(); !id.isEmpty() && m_sites.contains(kPeerTube) && thePeerTube) {
            thePeerTube->resolve({{"id", id}}, simple, [reply, streams](const QVariantMap &found, const QString &problem) {
                QVariantMap all = streams;
                all.insert(found);
                reply(all, problem);
            });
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
