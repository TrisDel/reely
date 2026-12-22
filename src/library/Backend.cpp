#include "Backend.h"
#include "LibraryClient.h"

#include <QNetworkReply>

Backend::Backend(LibraryClient *client, const Account &account)
    : QObject(client)
    , m_client(client)
    , m_account(account)
{
}

void Backend::call(const QByteArray &verb, const QUrl &url, const Headers &headers, const QByteArray &body,
                   std::function<void(const Reply &)> done, bool quiet, int timeoutMs)
{
    if (!m_client)
        return;
    QNetworkRequest req(url);
    for (const auto &[name, value] : headers)
        req.setRawHeader(name, value);
    req.setTransferTimeout(timeoutMs);
    if (!body.isNull() && !req.hasRawHeader("Content-Type"))
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = m_client->nam()->sendCustomRequest(req, verb, body);
    QPointer<Backend> self(this);
    const QString accountId = m_account.id;
    connect(reply, &QNetworkReply::finished, reply, [self, reply, done, quiet, accountId] {
        reply->deleteLater();
        Reply r;
        r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r.ok = reply->error() == QNetworkReply::NoError;
        r.body = reply->readAll();
        r.error = reply->errorString();
        if (!self || !self->m_client)
            return;
        if (!quiet && !r.ok) {
            if (r.status == 401)
                self->m_client->sessionExpired(accountId);
            else
                emit self->m_client->errorOccurred(r.error);
            return;
        }
        if (done)
            done(r);
    });
}
