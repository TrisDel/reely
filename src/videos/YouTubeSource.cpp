#include "YouTubeSource.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kTimeoutMs = 45000;
constexpr int kSearchResults = 24;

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
        return tr("YouTube wants a sign-in from this connection right now. Try again later.");
    if (text.contains(QLatin1String("Temporary failure in name resolution")) || text.contains(QLatin1String("Failed to resolve"))
        || text.contains(QLatin1String("Network is unreachable")))
        return tr("No internet connection.");
    if (text.contains(QLatin1String("404")) || text.contains(QLatin1String("does not exist")))
        return tr("YouTube doesn't know that channel.");
    if (text.contains(QLatin1String("429")))
        return tr("YouTube says that was too many questions at once. Try again in a while.");
    return tr("YouTube didn't answer as expected. reely keeps its YouTube part up to date by itself: try again later.");
}

QObject *YouTubeSource::run(const QStringList &args, Reply reply)
{
    const QString program = m_program ? m_program() : QString();
    if (program.isEmpty()) {
        QTimer::singleShot(0, this, [reply] { reply({}, tr("The YouTube part is still being downloaded. Try again in a minute.")); });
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
            reply({}, tr("The YouTube part couldn't be started."));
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
