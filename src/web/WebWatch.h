#pragma once

#include <QDateTime>
#include <QFuture>
#include <QHash>
#include <QHttpServerResponse>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>

class LibraryApi;

// Watching on a phone or laptop: a film or episode from the media server, in
// a browser (web/watch.html, /watch/<session>).
//
// The media server makes a version every browser plays (HLS, H.264 + AAC;
// Backend::webInfo) and reely passes it on, under addresses of its own, so
// the server's address and sign-in never leave the box. Playlists are
// rewritten line by line; only what they list can be fetched, and only from
// that same server.
//
// Starting a session takes being signed in (WebServer). From then on its id,
// 128 random bits, is the key: a <video> can't send a sign-in along, and the
// phone app can open the page in the phone's browser as it is.
class WebWatch : public QObject
{
    Q_OBJECT
public:
    using Response = QHttpServerResponse;
    explicit WebWatch(QObject *parent = nullptr);

    // {id, position?, audio?}: {session, url} or {error}
    QFuture<Response> start(LibraryApi *library, const QJsonObject &wish);

    Response page(const QString &session) const;
    // What the page shows; a session that ended (the page was reloaded)
    // starts again where it was.
    QFuture<Response> info(LibraryApi *library, const QString &session);
    QFuture<Response> playlist(const QString &session);            // the first one
    QFuture<Response> piece(const QString &session, const QString &key);
    QFuture<Response> subtitles(const QString &session, int index);     // as WebVTT
    // progress {position, paused}, stop {position}, audio {id, position},
    // next {position}, tv {position}: the TV goes on from there.
    QFuture<Response> act(LibraryApi *library, const QString &session, const QString &action, const QJsonObject &body);

    static QByteArray toVtt(const QByteArray &srt);
    // The playlist with every address in it replaced by what `address` gives.
    static QByteArray rewrite(const QByteArray &playlist, const QUrl &from, const std::function<QByteArray(const QUrl &)> &address);

    static constexpr int kMaxSessions = 8;
    static constexpr int kIdleMinutes = 15;

signals:
    void used();             // somebody is watching: the box stays on

private:
    struct Session {
        QVariantMap info;                    // LibraryApi::watchOpen's answer
        QJsonObject wish;                    // to start it again
        double position = 0;
        bool running = false;
        QDateTime lastUsed;
        QHash<QString, QUrl> pieces;
    };
    QFuture<Response> open(LibraryApi *library, const QString &session, const QJsonObject &wish);
    void stop(LibraryApi *library, const QString &session, double position);
    QFuture<Response> fetch(const QString &session, const QUrl &url);
    void tidy();

    QHash<QString, Session> m_sessions;
    QNetworkAccessManager m_net;
    QTimer m_tidy;
    LibraryApi *m_library = nullptr;
};
