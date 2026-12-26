#pragma once

#include <QNetworkAccessManager>

#include "VideoSource.h"

class QNetworkReply;

// PeerTube: free video sites run by people and groups all over the world.
// Searched through Sepia Search (sepiasearch.org, by Framasoft, who make
// PeerTube); a channel and the video itself come straight from the site they
// are on. No account, no key. Videos marked sensitive are left out.
//
// A channel's id is "name@site"; a video's is "<uuid>@site".
class PeerTubeSource : public VideoSource
{
    Q_OBJECT
public:
    using VideoSource::VideoSource;

    QString id() const override { return QStringLiteral("peertube"); }
    QString name() const override { return QStringLiteral("PeerTube"); }
    QObject *search(const QString &text, Reply reply) override;
    QObject *channel(const QString &channelId, int count, Reply reply) override;
    QObject *newest(const QString &site, int count, Reply reply);
    void cancel(QObject *job) override;
    QString channelFromText(const QString &text) const override;
    bool channelIdOk(const QString &channelId) const override;
    Featured featured() const override;
    bool resolve(const QVariantMap &video, bool simple, StreamReply reply) override;

    // One video of an answer; `site` it came from ("" when the answer says
    // which). Empty for what can't be shown.
    static QVariantMap parseVideo(const QJsonObject &o, const QString &site);
    // The best stream of a video's page: {url, audioUrl, bitrate (of a
    // playlist: no more than this, 0 for no limit)}; up to 1080p.
    // simple: the second best way, when the best didn't play.
    static QVariantMap streams(const QJsonObject &video, bool simple);
    // A site's name that may be asked: a real domain, never an address or
    // something on the home network.
    static bool siteOk(const QString &site);

private:
    QNetworkReply *get(const QString &site, const QString &pathAndQuery);
    QObject *list(const QString &site, const QString &pathAndQuery, const QString &from, Reply reply);
    QNetworkAccessManager m_net;
};
