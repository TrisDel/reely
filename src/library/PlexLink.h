#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "Backend.h"

class LibraryClient;

// Signing in to Plex on the TV (Library.plex):
//   "code"     a code to enter at plex.tv/link (on a phone or computer)
//   "users"    the account has more than one Plex Home user: who's watching
//   "servers"  the servers of the account, own and shared, with whether
//              this box can reach them; addServers() adds the chosen ones
//   "failed"   something went wrong (message); start() tries again
// Back to "" once servers are added or cancel() is called.
class PlexLink : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Library.plex")
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString code READ code NOTIFY changed)
    Q_PROPERTY(QString linkUrl READ linkUrl CONSTANT)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString userName READ userName NOTIFY changed)
    // [{id, name, protected}]
    Q_PROPERTY(QVariantList users READ users NOTIFY changed)
    // [{id, name, owner, owned, state: checking/online/offline, address}]
    Q_PROPERTY(QVariantList servers READ servers NOTIFY changed)

public:
    explicit PlexLink(LibraryClient *client);

    QString state() const { return m_state; }
    QString code() const { return m_code; }
    QString linkUrl() const;
    QString message() const { return m_message; }
    QString userName() const { return m_userName; }
    QVariantList users() const { return m_users; }
    QVariantList servers() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void chooseUser(const QString &id, const QString &pin);
    // machine ids from `servers`; the first one is used from then on.
    Q_INVOKABLE void addServers(const QStringList &ids);

signals:
    void changed();
    // Servers added: the TV goes on to the library.
    void finished(int added);

private:
    struct Server {
        QString id, name, owner, token;
        bool owned = true;
        QStringList candidates;   // addresses to try, best first
        QString address;          // the one that answered
        QString state;            // checking / online / offline
    };
    void setState(const QString &state, const QString &message = {});
    void poll();
    void signedIn(const QString &token);
    void loadUsers();
    void loadResources();
    void probe(int index, QStringList left);
    QUrl tv(const QString &path) const;

    QPointer<LibraryClient> m_client;
    QString m_state, m_code, m_message, m_userName, m_userId;
    qint64 m_pinId = 0;
    QString m_token;      // the plex.tv token of the user watching
    QVariantList m_users;
    QList<Server> m_servers;
    QTimer m_poll;
    int m_gen = 0;        // answers for an older attempt are ignored
};
