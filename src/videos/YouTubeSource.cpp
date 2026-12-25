#include "YouTubeSource.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kTimeoutMs = 45000;
constexpr int kSearchResults = 24;
constexpr int kDetailsJobs = 2;          // a small box has two cores
constexpr int kDetailsKept = 400;

bool matches(const char *pattern, const QString &text)
{
    return QRegularExpression(QRegularExpression::anchoredPattern(QLatin1String(pattern))).match(text).hasMatch();
}

QString firstOf(const QJsonObject &o, std::initializer_list<const char *> keys)
{
    for (const char *k : keys) {
        const QString v = o.value(QLatin1String(k)).toString();
        if (!v.isEmpty())
            return v;
    }
    return {};
}

} // namespace

YouTubeSource::YouTubeSource(std::function<QString()> program, QObject *parent)
    : VideoSource(parent), m_program(std::move(program))
{
}

QVariantMap YouTubeSource::parseVideo(const QByteArray &line)
{
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    const QString id = o.value(QStringLiteral("id")).toString();
    const QString url = firstOf(o, {"webpage_url", "url"});
    const QString title = o.value(QStringLiteral("title")).toString().trimmed();
    if (!matches("[A-Za-z0-9_-]{11}", id) || title.isEmpty() || url.contains(QLatin1String("/shorts/")))
        return {};
    const QString live = o.value(QStringLiteral("live_status")).toString();
    const QString access = o.value(QStringLiteral("availability")).toString();
    if (live == QLatin1String("is_upcoming") || access == QLatin1String("subscriber_only")
        || access == QLatin1String("premium_only") || access == QLatin1String("private")
        || title == QLatin1String("[Private video]") || title == QLatin1String("[Deleted video]"))
        return {};
    qint64 at = qint64(o.value(QStringLiteral("timestamp")).toDouble());
    if (at <= 0) {
        const QDate day = QDate::fromString(o.value(QStringLiteral("upload_date")).toString(), QStringLiteral("yyyyMMdd"));
        at = day.isValid() ? day.startOfDay().toSecsSinceEpoch() : 0;
    }
    return {
        {"key", QStringLiteral("youtube:") + id},
        {"app", QStringLiteral("youtube")},
        {"id", id},
        {"title", title},
        // A channel's own listing names the channel once, for the whole list.
        {"channel", firstOf(o, {"channel", "uploader", "playlist_channel", "playlist_uploader"})},
        {"channelId", firstOf(o, {"channel_id", "playlist_channel_id"})},
        {"thumbUrl", QStringLiteral("https://i.ytimg.com/vi/%1/hqdefault.jpg").arg(id)},
        {"watchUrl", QStringLiteral("https://www.youtube.com/watch?v=") + id},
        {"durationSec", int(o.value(QStringLiteral("duration")).toDouble())},
        {"timestamp", at},
        {"live", live == QLatin1String("is_live")},
    };
}

QString YouTubeSource::friendlyError(const QString &text)
{
    if (text.contains(QLatin1String("not a bot")))
        return tr("YouTube is asking this connection to sign in. Try again later.");
    if (text.contains(QLatin1String("Temporary failure in name resolution")) || text.contains(QLatin1String("Failed to resolve"))
        || text.contains(QLatin1String("Network is unreachable")))
        return tr("No internet connection.");
    if (text.contains(QLatin1String("404")) || text.contains(QLatin1String("does not exist")))
        return tr("YouTube doesn't know that channel.");
    if (text.contains(QLatin1String("429")))
        return tr("YouTube says there were too many requests. Try again in a while.");
    return tr("Something isn't working with YouTube right now. reely updates its YouTube support by itself, so try again later.");
}

QObject *YouTubeSource::run(const QStringList &args, Reply reply)
{
    const QString program = m_program ? m_program() : QString();
    if (program.isEmpty()) {
        QTimer::singleShot(0, this, [reply] { reply({}, tr("YouTube is still being set up. Try again in a minute.")); });
        return nullptr;
    }
    auto *p = new QProcess(this);
    p->setProgram(program);
    p->setArguments(QStringList{QStringLiteral("--flat-playlist"), QStringLiteral("--skip-download"),
                                QStringLiteral("--no-warnings"), QStringLiteral("--dump-json"),
                                QStringLiteral("--extractor-args"), QStringLiteral("youtubetab:approximate_date")}
                    + args);
    connect(p, &QProcess::finished, this, [p, reply](int exitCode, QProcess::ExitStatus status) {
        p->deleteLater();
        if (p->property("cancelled").toBool())
            return;
        QVariantList videos;
        for (const QByteArray &line : p->readAllStandardOutput().split('\n')) {
            const QVariantMap v = line.isEmpty() ? QVariantMap() : parseVideo(line);
            if (!v.isEmpty())
                videos.append(v);
        }
        const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (videos.isEmpty() && (status != QProcess::NormalExit || exitCode != 0)) {
            qWarning("reely: YouTube: %s", err.isEmpty() ? "no answer in time" : qPrintable(err));
            reply({}, err.isEmpty() ? tr("YouTube took too long to answer.") : friendlyError(err));
            return;
        }
        reply(videos, {});
    });
    connect(p, &QProcess::errorOccurred, this, [p, reply](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return; // finished() reports the rest
        p->deleteLater();
        if (!p->property("cancelled").toBool())
            reply({}, tr("YouTube couldn't be started."));
    });
    const QPointer<QProcess> guard(p);
    QTimer::singleShot(kTimeoutMs, this, [guard] {
        if (guard && guard->state() != QProcess::NotRunning)
            guard->kill();
    });
    p->start();
    return p;
}

void YouTubeSource::cancel(QObject *job)
{
    auto *p = qobject_cast<QProcess *>(job);
    if (!p)
        return;
    p->setProperty("cancelled", true);
    if (p->state() != QProcess::NotRunning)
        p->kill();
}

// ---------------------------------------------------------------------------
// One video, exactly

bool YouTubeSource::videoIdOk(const QString &videoId) { return matches("[A-Za-z0-9_-]{11}", videoId); }

QString YouTubeSource::detailsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/youtube-videos.json");
}

QJsonObject YouTubeSource::parseDetails(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (!videoIdOk(o.value(QStringLiteral("id")).toString()))
        return {};
    QJsonArray chapters;
    for (const QJsonValue &c : o.value(QStringLiteral("chapters")).toArray()) {
        const double from = c[QStringLiteral("start_time")].toDouble(-1), to = c[QStringLiteral("end_time")].toDouble(-1);
        const QString title = c[QStringLiteral("title")].toString().simplified().left(200);
        if (from >= 0 && to > from && !title.isEmpty() && chapters.size() < 100)
            chapters.append(QJsonObject{{"title", title}, {"from", from}, {"to", to}});
    }
    QJsonObject out{{"title", o.value(QStringLiteral("title")).toString().left(300)}, {"chapters", chapters}};
    if (const double seconds = o.value(QStringLiteral("duration")).toDouble(); seconds > 0)
        out.insert(QStringLiteral("seconds"), seconds);
    if (const double at = o.value(QStringLiteral("timestamp")).toDouble(); at > 0)
        out.insert(QStringLiteral("at"), at);
    return out;
}

void YouTubeSource::details(const QString &videoId, Details reply)
{
    if (!m_detailsRead) {
        m_detailsRead = true;
        QFile f(detailsPath());
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        for (auto it = o.begin(); it != o.end(); ++it)
            if (videoIdOk(it.key()))
                m_details.insert(it.key(), it->toObject());
    }
    if (const auto it = m_details.constFind(videoId); it != m_details.cend()) {
        QJsonObject known = *it;
        known.remove(QStringLiteral("kept"));
        QTimer::singleShot(0, this, [reply, known] { reply(known, {}); });
        return;
    }
    if (!m_asking.contains(videoId))
        m_waiting << videoId;
    m_asking[videoId] << std::move(reply);
    nextDetails();
}

void YouTubeSource::nextDetails()
{
    while (m_running < kDetailsJobs && !m_waiting.isEmpty()) {
        const QString id = m_waiting.takeFirst();
        ++m_running;
        const auto done = [this, id](const QJsonObject &found, const QString &error) {
            --m_running;
            if (!found.isEmpty()) {
                const qint64 now = QDateTime::currentSecsSinceEpoch();
                QJsonObject keep = found;
                keep.insert(QStringLiteral("kept"), now);
                // Its chapters may still be on their way: don't settle for none yet.
                const bool fresh = now - qint64(found.value(QStringLiteral("at")).toDouble()) < 12 * 3600;
                if (!found.value(QStringLiteral("chapters")).toArray().isEmpty() || !fresh) {
                    m_details.insert(id, keep);
                    while (m_details.size() > kDetailsKept) {
                        auto oldest = m_details.begin();
                        for (auto it = m_details.begin(); it != m_details.end(); ++it)
                            if (it->value(QStringLiteral("kept")).toInteger() < oldest->value(QStringLiteral("kept")).toInteger())
                                oldest = it;
                        m_details.erase(oldest);
                    }
                    QJsonObject all;
                    for (auto it = m_details.cbegin(); it != m_details.cend(); ++it)
                        all.insert(it.key(), *it);
                    QDir().mkpath(QFileInfo(detailsPath()).path());
                    QSaveFile f(detailsPath());
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
                        f.commit();
                    }
                }
            }
            const QList<Details> asked = m_asking.take(id);
            for (const Details &r : asked)
                r(found.isEmpty() ? QJsonValue() : QJsonValue(found), error);
            nextDetails();
        };
        const QString program = m_program ? m_program() : QString();
        if (program.isEmpty()) {
            QTimer::singleShot(0, this, [done] { done({}, tr("YouTube is still being set up. Try again in a minute.")); });
            continue;
        }
        auto *p = new QProcess(this);
        p->setProgram(program);
        // Only what it says about the video: which formats there are doesn't matter here.
        p->setArguments({QStringLiteral("--skip-download"), QStringLiteral("--no-warnings"), QStringLiteral("--no-playlist"),
                         QStringLiteral("--ignore-no-formats-error"), QStringLiteral("--dump-json"), QStringLiteral("--"),
                         QStringLiteral("https://www.youtube.com/watch?v=") + id});
        connect(p, &QProcess::finished, this, [p, done](int, QProcess::ExitStatus) {
            p->deleteLater();
            const QJsonObject found = parseDetails(p->readAllStandardOutput());
            const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed();
            if (found.isEmpty())
                qWarning("reely: YouTube: %s", err.isEmpty() ? "no answer in time" : qPrintable(err.left(300)));
            done(found, !found.isEmpty() ? QString() : err.isEmpty() ? tr("YouTube took too long to answer.") : friendlyError(err));
        });
        connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart)
                return;                      // finished() reports the rest
            p->deleteLater();
            done({}, tr("YouTube couldn't be started."));
        });
        const QPointer<QProcess> guard(p);
        QTimer::singleShot(kTimeoutMs, this, [guard] {
            if (guard && guard->state() != QProcess::NotRunning)
                guard->kill();
        });
        p->start();
    }
}

QObject *YouTubeSource::search(const QString &text, Reply reply)
{
    // "--": what was typed can't be read as an option.
    return run({QStringLiteral("--"), QStringLiteral("ytsearch%1:%2").arg(kSearchResults).arg(text.simplified())},
               std::move(reply));
}

QObject *YouTubeSource::channel(const QString &channelId, int count, Reply reply)
{
    const QString path = channelId.startsWith(QLatin1Char('@')) ? channelId : QStringLiteral("channel/") + channelId;
    return run({QStringLiteral("--playlist-end"), QString::number(count), QStringLiteral("--"),
                QStringLiteral("https://www.youtube.com/%1/videos").arg(path)}, std::move(reply));
}

bool YouTubeSource::channelIdOk(const QString &channelId) const
{
    return matches("UC[A-Za-z0-9_-]{22}|@[\\w.·-]{2,60}", channelId);
}

QString YouTubeSource::channelFromText(const QString &text) const
{
    static const QRegularExpression address(
        QStringLiteral("^(?:https?://)?(?:www\\.|m\\.)?youtube\\.com/(?:channel/(UC[A-Za-z0-9_-]{22})|(@[^/?#\\s]+))"),
        QRegularExpression::CaseInsensitiveOption);
    QString t = text.trimmed();
    if (const auto m = address.match(t); m.hasMatch())
        t = m.captured(1).isEmpty() ? QUrl::fromPercentEncoding(m.captured(2).toUtf8()) : m.captured(1);
    else if (matches("[\\w.-]{2,60}", t) && !t.startsWith(QLatin1String("UC")))
        t.prepend(QLatin1Char('@'));   // "veritasium" for "@veritasium"
    return channelIdOk(t) ? t : QString();
}
