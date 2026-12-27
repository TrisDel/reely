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
//   (seconds, 0: unknown), live; from an app outside reely also shape
//   ("poster": a tall picture) and page (it has a page of its own)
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

    // An app from outside reely (src/apps): it's only there once it was
    // added, and has a first page and pages of its own instead of channels.
    //   home: {rows: [{id, title, videos}]}; with more: true there's a fuller
    //         answer to come
    //   page: {title, facts, text, art, from, rows}
    using PageReply = std::function<void(const QVariantMap &page, const QString &error)>;
    virtual bool outside() const { return false; }
    virtual bool follows() const { return true; }        // it has channels to follow
    virtual QVariantMap about() const { return {}; }
    virtual void home(PageReply reply) { reply({}, {}); }
    virtual void page(const QString &videoId, PageReply reply) { Q_UNUSED(videoId) reply({}, {}); }
    virtual void rest() {}               // off the home screen: nothing runs
    virtual void setPulled(bool pulled) { Q_UNUSED(pulled) }     // the store took it back: it does nothing any more
    virtual void forget() {}             // removed completely: what it keeps itself goes
    // Short messages over what plays (OutsideApp::watch): how often it wants
    // to look, in minutes (0: never), and looking.
    virtual int watchEvery() const { return 0; }
    virtual void watch(Reply reply) { reply({}, {}); }
    // A screen of its own (OutsideApp::screen).
    virtual void screen(const QString &what, const QString &of, PageReply reply) { Q_UNUSED(what) Q_UNUSED(of) reply({}, {}); }
    // Spoken to ("ask Radio to play jazz", "reely": 12): what it says back,
    // and something to open, play or search for. Empty: it doesn't listen.
    virtual bool listens() const { return false; }
    virtual void ask(const QString &words, PageReply reply) { Q_UNUSED(words) reply({}, {}); }
    // What people can choose for it (OutsideApp::settings).
    virtual QVariantList settings() const { return {}; }
    virtual bool setSetting(const QString &id, const QVariant &value) { Q_UNUSED(id) Q_UNUSED(value) return false; }

    // The streams of a video: {url, audioUrl, bitrate}. false: this source leaves it
    // to yt-dlp. simple: the first try didn't play, take the plainest.
    using StreamReply = std::function<void(const QVariantMap &streams, const QString &error)>;
    virtual bool resolve(const QVariantMap &video, bool simple, StreamReply reply)
    {
        Q_UNUSED(video) Q_UNUSED(simple) Q_UNUSED(reply)
        return false;
    }
};
