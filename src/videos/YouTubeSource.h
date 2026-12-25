#pragma once

#include "VideoSource.h"

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>

// YouTube, through reely's own yt-dlp (the one the highlights use): no
// account, no API key.
class YouTubeSource : public VideoSource
{
    Q_OBJECT
public:
    // program: yt-dlp's path when asked for ("" while it isn't there yet).
    explicit YouTubeSource(std::function<QString()> program, QObject *parent = nullptr);

    QString id() const override { return QStringLiteral("youtube"); }
    QString name() const override { return QStringLiteral("YouTube"); }
    QObject *search(const QString &text, Reply reply) override;
    QObject *channel(const QString &channelId, int count, Reply reply) override;
    void cancel(QObject *job) override;
    QString channelFromText(const QString &text) const override;
    bool channelIdOk(const QString &channelId) const override;

    // One video, exactly (for the apps from the store): {title, seconds, at:
    // when it was put there, chapters: [{title, from, to}]}. Asked once and
    // then kept: ~/.cache/reely/youtube-videos.json.
    using Details = std::function<void(const QJsonValue &video, const QString &error)>;
    void details(const QString &videoId, Details reply);
    static bool videoIdOk(const QString &videoId);
    static QJsonObject parseDetails(const QByteArray &json);
    static QString detailsPath();

    // One line of `yt-dlp --flat-playlist --dump-json`; empty for what isn't
    // a video to show (Shorts, premieres to come, members only, channels).
    static QVariantMap parseVideo(const QByteArray &line);
    // yt-dlp's complaint in words for the TV.
    static QString friendlyError(const QString &stderrText);

private:
    void nextDetails();
    QObject *run(const QStringList &args, Reply reply);
    std::function<QString()> m_program;
    QHash<QString, QJsonObject> m_details;
    bool m_detailsRead = false;
    QHash<QString, QList<Details>> m_asking;   // by video
    QStringList m_waiting;
    int m_running = 0;
};
