#include "WebWatch.h"

#include "LibraryApi.h"

#include <QCryptographicHash>
#include <QFile>
#include <QHttpHeaders>
#include <QJsonArray>
#include <QNetworkReply>
#include <QPromise>
#include <QRegularExpression>
#include <QUuid>
#include <memory>

namespace {

using Response = QHttpServerResponse;
using Status = QHttpServerResponse::StatusCode;

constexpr qint64 kMaxPiece = 96 * 1024 * 1024;

QFuture<Response> ready(Response &&r)
{
    QPromise<Response> p;
    p.start();
    p.addResult(std::move(r));
    p.finish();
    return p.future();
}
QFuture<Response> failed(Status status, const QString &why)
{
    return ready(Response(QJsonObject{{"ok", false}, {"error", why}}, status));
}
QFuture<Response> gone() { return failed(Status::Gone, QStringLiteral("this has ended: open it again from the list")); }

// One answer, given once.
struct Later {
    std::shared_ptr<QPromise<Response>> promise = std::make_shared<QPromise<Response>>();
    Later() { promise->start(); }
    void operator()(Response &&r) const
    {
        promise->addResult(std::move(r));
        promise->finish();
    }
};

} // namespace

WebWatch::WebWatch(QObject *parent)
    : QObject(parent)
{
    m_net.setTransferTimeout(60000);      // converting may take a while to get going
    m_tidy.setInterval(60000);
    connect(&m_tidy, &QTimer::timeout, this, &WebWatch::tidy);
    m_tidy.start();
}

QFuture<Response> WebWatch::start(LibraryApi *library, const QJsonObject &wish)
{
    if (!library || !library->available())
        return failed(Status::Conflict, QStringLiteral("reely isn't signed in to a media server yet: sign in on the TV first"));
    return open(library, QUuid::createUuid().toString(QUuid::Id128), wish);
}

QFuture<Response> WebWatch::open(LibraryApi *library, const QString &session, const QJsonObject &wish)
{
    m_library = library;
    // The oldest one makes room.
    while (m_sessions.size() >= kMaxSessions && !m_sessions.contains(session)) {
        auto oldest = m_sessions.cbegin();
        for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it)
            if (it->lastUsed < oldest->lastUsed)
                oldest = it;
        const QString id = oldest.key();
        stop(library, id, oldest->position);
        m_sessions.remove(id);
    }
    QVariantMap how;
    if (wish.value(QStringLiteral("position")).isDouble())
        how.insert(QStringLiteral("position"), qMax(0.0, wish.value(QStringLiteral("position")).toDouble()));
    if (const QString audio = wish.value(QStringLiteral("audio")).toString(); !audio.isEmpty())
        how.insert(QStringLiteral("audio"), audio);
    const Later answer;
    auto done = std::make_shared<bool>(false);
    QTimer::singleShot(30000, this, [answer, done] {
        if (!std::exchange(*done, true))
            answer(Response(QJsonObject{{"ok", false}, {"error", "the media server didn't answer"}}, Status::GatewayTimeout));
    });
    library->watchOpen(wish.value(QStringLiteral("id")).toString().left(200), how,
                       [this, library, session, wish, answer, done](const QVariantMap &info) {
        const QString error = info.value(QStringLiteral("error")).toString();
        if (std::exchange(*done, true)) {       // too late: nobody watches it
            if (error.isEmpty())
                library->watchReport(info.value(QStringLiteral("key")).toString(), QStringLiteral("stopped"),
                                     info.value(QStringLiteral("position")).toDouble(), true);
            return;
        }
        if (!error.isEmpty()) {
            answer(Response(QJsonObject{{"ok", false}, {"error", error}}, Status::BadGateway));
            return;
        }
        Session s;
        s.info = info;
        s.wish = wish;
        s.position = info.value(QStringLiteral("position")).toDouble();
        s.running = true;
        s.lastUsed = QDateTime::currentDateTimeUtc();
        m_sessions.insert(session, s);
        emit used();
        answer(Response(QJsonObject{{"ok", true}, {"session", session}, {"url", QStringLiteral("/watch/") + session}}));
    });
    return answer.promise->future();
}

void WebWatch::stop(LibraryApi *library, const QString &session, double position)
{
    const auto it = m_sessions.find(session);
    if (it == m_sessions.end() || !it->running)
        return;
    it->running = false;
    it->position = position;
    it->pieces.clear();
    if (library)
        library->watchReport(it->info.value(QStringLiteral("key")).toString(), QStringLiteral("stopped"), position, true);
}

// A browser that went away without a word: where it was is kept.
void WebWatch::tidy()
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QStringList ids = m_sessions.keys();
    for (const QString &id : ids) {
        const Session &s = m_sessions[id];
        const qint64 minutes = s.lastUsed.secsTo(now) / 60;
        if (s.running && minutes >= kIdleMinutes)
            stop(m_library, id, s.position);
        else if (!s.running && minutes >= 12 * 60)
            m_sessions.remove(id);
    }
}

Response WebWatch::page(const QString &session) const
{
    if (!m_sessions.contains(session))
        return QHttpServerResponse(QStringLiteral("This has ended. Open it again from reely's page."), Status::NotFound);
    QFile f(QStringLiteral(":/web/watch.html"));
    if (!f.open(QIODevice::ReadOnly))
        return QHttpServerResponse(Status::InternalServerError);
    QHttpServerResponse r("text/html; charset=utf-8", f.readAll());
    QHttpHeaders h = r.headers();
    h.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
    h.append("Referrer-Policy", "no-referrer");      // the address is the key
    r.setHeaders(std::move(h));
    return r;
}

QFuture<Response> WebWatch::info(LibraryApi *library, const QString &session)
{
    const auto it = m_sessions.find(session);
    if (it == m_sessions.end())
        return gone();
    if (!it->running) {                      // reloaded: on from where it was
        QJsonObject wish = it->wish;
        wish.insert(QStringLiteral("position"), it->position);
        const Later answer;
        open(library, session, wish).then(this, [this, library, session, answer](QFuture<Response> f) {
            const auto now = m_sessions.constFind(session);
            if (now == m_sessions.cend() || !now->running)
                answer(f.takeResult());
            else
                info(library, session).then([answer](QFuture<Response> g) { answer(g.takeResult()); });
        });
        return answer.promise->future();
    }
    const QVariantMap &i = it->info;
    const auto text = [&i](const char *key) { return i.value(QLatin1String(key)).toString(); };
    QJsonArray subs;
    const QVariantList list = i.value(QStringLiteral("subtitles")).toList();
    for (qsizetype n = 0; n < list.size(); ++n)
        subs.append(QJsonObject{{"label", list.at(n).toMap().value(QStringLiteral("label")).toString()},
                                {"lang", list.at(n).toMap().value(QStringLiteral("lang")).toString()},
                                {"url", QStringLiteral("/w/%1/subtitles/%2").arg(session).arg(n)}});
    return ready(Response(QJsonObject{
        {"title", text("title")}, {"subtitle", text("subtitle")}, {"position", it->position},
        {"duration", i.value(QStringLiteral("duration")).toDouble()}, {"hasNext", i.value(QStringLiteral("hasNext")).toBool()},
        {"audio", QJsonArray::fromVariantList(i.value(QStringLiteral("audio")).toList())}, {"subtitles", subs},
        {"video", QStringLiteral("/w/%1/index.m3u8").arg(session)}}));
}

QByteArray WebWatch::rewrite(const QByteArray &playlist, const QUrl &from, const std::function<QByteArray(const QUrl &)> &address)
{
    static const QRegularExpression attribute(QStringLiteral("URI=\"([^\"]+)\""));
    QByteArray out;
    for (const QByteArray &raw : playlist.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (!line.startsWith('#')) {
            out += address(from.resolved(QUrl(QString::fromUtf8(line))));
        } else if (const auto m = attribute.match(QString::fromUtf8(line)); m.hasMatch()) {
            QString l = QString::fromUtf8(line);
            l.replace(m.capturedStart(1), m.capturedLength(1), QString::fromUtf8(address(from.resolved(QUrl(m.captured(1))))));
            out += l.toUtf8();
        } else {
            out += line;
        }
        out += '\n';
    }
    return out;
}

QFuture<Response> WebWatch::fetch(const QString &session, const QUrl &url)
{
    const auto it = m_sessions.find(session);
    if (it == m_sessions.end() || !it->running)
        return gone();
    it->lastUsed = QDateTime::currentDateTimeUtc();
    emit used();
    QNetworkRequest request(url);
    // Its sign-in goes to the media server and to nothing it points at.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    const QStringList headers = it->info.value(QStringLiteral("headers")).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &h : headers)
        request.setRawHeader(h.section(QLatin1Char(':'), 0, 0).trimmed().toUtf8(), h.section(QLatin1Char(':'), 1).trimmed().toUtf8());
    QNetworkReply *reply = m_net.get(request);
    const Later answer;
    connect(reply, &QNetworkReply::finished, this, [this, reply, session, answer] {
        reply->deleteLater();
        const auto s = m_sessions.find(session);
        if (reply->error() != QNetworkReply::NoError || s == m_sessions.end() || reply->bytesAvailable() > kMaxPiece) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            qInfo("reely: watching: %s (%d)", qPrintable(reply->errorString()), status);
            answer(Response(status == 404 ? Status::NotFound : Status::BadGateway));
            return;
        }
        QByteArray body = reply->readAll();
        QByteArray type = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
        if (body.startsWith("#EXTM3U")) {
            type = "application/vnd.apple.mpegurl";
            const QUrl from = reply->url();
            body = rewrite(body, from, [&](const QUrl &to) -> QByteArray {
                if (to.scheme() != from.scheme() || to.host() != from.host() || to.port() != from.port())
                    return "/w/elsewhere";              // only the media server itself
                const QString key = QString::fromLatin1(
                    QCryptographicHash::hash(to.toEncoded(), QCryptographicHash::Sha1).toHex().left(20));
                s->pieces.insert(key, to);
                return "/w/" + session.toLatin1() + "/p/" + key.toLatin1();
            });
        } else if (type.isEmpty() || type.startsWith("text/html")) {
            type = "video/mp2t";
        }
        Response r(type, body);
        QHttpHeaders h = r.headers();
        h.append(QHttpHeaders::WellKnownHeader::CacheControl, "no-store");
        r.setHeaders(std::move(h));
        answer(std::move(r));
    });
    return answer.promise->future();
}

QFuture<Response> WebWatch::playlist(const QString &session)
{
    return fetch(session, m_sessions.value(session).info.value(QStringLiteral("url")).toUrl());
}

QFuture<Response> WebWatch::piece(const QString &session, const QString &key)
{
    const QUrl url = m_sessions.value(session).pieces.value(key);
    return url.isValid() && !url.isEmpty() ? fetch(session, url) : failed(Status::NotFound, QStringLiteral("no such piece"));
}

QByteArray WebWatch::toVtt(const QByteArray &srt)
{
    if (srt.trimmed().startsWith("WEBVTT") || srt.startsWith("\xEF\xBB\xBFWEBVTT"))
        return srt;
    static const QRegularExpression comma(QStringLiteral("(\\d{2}:\\d{2}:\\d{2}),(\\d{3})"));
    QString text = QString::fromUtf8(srt.startsWith("\xEF\xBB\xBF") ? srt.mid(3) : srt);
    text.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(comma, QStringLiteral("\\1.\\2"));
    return "WEBVTT\n\n" + text.toUtf8();
}

QFuture<Response> WebWatch::subtitles(const QString &session, int index)
{
    const QVariantList list = m_sessions.value(session).info.value(QStringLiteral("subtitles")).toList();
    if (index < 0 || index >= list.size())
        return failed(Status::NotFound, QStringLiteral("no such subtitles"));
    const Later answer;
    fetch(session, list.at(index).toMap().value(QStringLiteral("url")).toUrl()).then(this, [answer](QFuture<Response> f) {
        Response r = f.takeResult();
        if (r.statusCode() == Status::Ok)
            answer(Response("text/vtt; charset=utf-8", toVtt(r.data())));
        else
            answer(std::move(r));
    });
    return answer.promise->future();
}

QFuture<Response> WebWatch::act(LibraryApi *library, const QString &session, const QString &action, const QJsonObject &body)
{
    const auto it = m_sessions.find(session);
    if (it == m_sessions.end())
        return gone();
    const double duration = it->info.value(QStringLiteral("duration")).toDouble();
    const QJsonValue at = body.value(QStringLiteral("position"));
    const double position = at.isDouble() ? qBound(0.0, at.toDouble(), duration > 0 ? duration : 1e6) : it->position;
    const QString item = it->info.value(QStringLiteral("itemId")).toString();
    const auto fine = [] { return ready(Response(QJsonObject{{"ok", true}})); };
    if (action == QLatin1String("progress")) {
        if (!it->running)
            return gone();
        it->position = position;
        it->lastUsed = QDateTime::currentDateTimeUtc();
        library->watchReport(it->info.value(QStringLiteral("key")).toString(), action, position, body.value(QStringLiteral("paused")).toBool());
        emit used();
        return fine();
    }
    if (action == QLatin1String("stop")) {
        stop(library, session, position);
        return fine();
    }
    if (action == QLatin1String("tv")) {
        stop(library, session, position);
        return library->playAt(item, position) ? fine() : failed(Status::NotFound, QStringLiteral("the TV can't play that now"));
    }
    if (action == QLatin1String("audio")) {      // the server makes it anew, with the other sound
        QJsonObject wish{{"id", item}, {"position", position}, {"audio", body.value(QStringLiteral("id")).toString()}};
        stop(library, session, position);
        return open(library, session, wish);
    }
    if (action == QLatin1String("next")) {
        const Later answer;
        library->watchNext(it->info.value(QStringLiteral("key")).toString(), [this, library, session, position, answer](const QString &id) {
            stop(library, session, position);
            if (id.isEmpty()) {
                answer(Response(QJsonObject{{"ok", false}, {"error", "that was the last one"}}, Status::NotFound));
                return;
            }
            open(library, session, {{"id", id}, {"position", 0}}).then(this, [answer](QFuture<Response> f) { answer(f.takeResult()); });
        });
        return answer.promise->future();
    }
    return failed(Status::NotFound, QStringLiteral("unknown action"));
}
