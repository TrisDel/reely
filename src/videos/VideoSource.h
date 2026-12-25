#pragma once

#include <QObject>
#include <QVariantMap>
#include <functional>

// A video app on the home screen (YouTube, ...): where its videos come from.
// Everything else is shared: the screens, search page and player, Continue
// watching, Watch later, followed channels, the phone page (VideoHub, qml/
// VideosView.qml). A new app is one class like this, handed to
// VideoHub::addSource.
//
// A video is a map:
//   key        "<app>:<id>", unique over all apps
//   app, id, title, channel, channelId, thumbUrl, watchUrl (a web page that
//   yt-dlp can turn into streams), durationSec (0: unknown), timestamp
//   (seconds, 0: unknown), live
class VideoSource : public QObject
{
    Q_OBJECT
public:
    using Reply = std::function<void(const QVariantList &videos, const QString &error)>;
    using QObject::QObject;

    virtual QString id() const = 0;      // "youtube": letters only, never changes
    virtual QString name() const = 0;    // on the tile

    // Both answer once, later, unless cancelled. The job is only for cancel().
    virtual QObject *search(const QString &text, Reply reply) = 0;
    // A channel's newest videos.
    virtual QObject *channel(const QString &channelId, int count, Reply reply) = 0;
    virtual void cancel(QObject *job) = 0;

    // What somebody typed or pasted to follow a channel ("@name", an
    // address) as something channel() takes; empty when it isn't one.
    virtual QString channelFromText(const QString &text) const = 0;
    virtual bool channelIdOk(const QString &channelId) const = 0;

    // Something to look at before you follow anyone: a list channel()
    // understands, with the row's title. Empty id: none.
    struct Featured { QString id, title; };
    virtual Featured featured() const { return {}; }

    // The streams of a video: {url, audioUrl}. false: this source leaves it
    // to yt-dlp. simple: the first try didn't play, take the plainest.
    using StreamReply = std::function<void(const QVariantMap &streams, const QString &error)>;
    virtual bool resolve(const QVariantMap &video, bool simple, StreamReply reply)
    {
        Q_UNUSED(video) Q_UNUSED(simple) Q_UNUSED(reply)
        return false;
    }
};
