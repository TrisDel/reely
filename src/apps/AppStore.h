#pragma once

#include <QSet>
#include <QDateTime>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>

class OutsideApp;
class VideoHub;

// The store: github.com/TrisDel/reely-apps, QML singleton `Store`.
//
// Once a day the box reads one list (index.json on the gh-pages branch),
// signed with the store's key; the list has the SHA-256 of every app's
// files, so nothing gets in that the store didn't approve. A list older than
// the last one is refused, too.
//
// An app that's added lives in ~/.local/share/reely/apps/ID/VERSION. New
// versions are put in by themselves, unless one wants to connect to more
// websites than the owner said yes to: then it waits for allow(). An app the
// store takes back stops, with the reason (pulled).
//
// Apps that come along with reely (":/apps") are the same, just already here.
class AppStore : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Store)
    QML_SINGLETON
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)       // why the list couldn't be read, for the TV
    Q_PROPERTY(QDateTime checkedAt READ checkedAt NOTIFY changed)

public:
    explicit AppStore(QObject *parent = nullptr);

    // The apps that are on the box already, into the hub (at start).
    void setHub(VideoHub *hub);
    static QString folder();                 // ~/.local/share/reely/apps
    // An app that was part of reely and now lives in the store: a box that
    // used it gets it from there by itself, in the same place on the home
    // screen. Before anything reads the settings (main.cpp), once per app.
    // among: the order that reely's own apps had when nobody moved them.
    static void moveOut(const QString &key, const QStringList &sites, bool used, const QStringList &among = {});

    bool checking() const { return m_checking; }
    QString problem() const { return m_problem; }
    QDateTime checkedAt() const { return m_checkedAt; }

    // The apps of the store that aren't on the box: [{key, name, about, more,
    // by, version, sites, icon}].
    QVariantList offers() const;
    // What there is to say about an app, for its card: adding (being
    // fetched), update {version, sites: the new ones}, pulled (why).
    QVariantMap note(const QString &key) const;

    // Read the list, when the last time is long enough ago (or now).
    Q_INVOKABLE void refresh(bool force = false);
    // Fetch it (or its newest version), then added() or failed().
    Q_INVOKABLE bool add(const QString &key);
    // Yes to an update that connects to more websites.
    Q_INVOKABLE bool allow(const QString &key);
    Q_INVOKABLE void wantIcon(const QString &id);   // when its card is on the screen
    // Removed completely: its files go too.
    void forget(const QString &key);

signals:
    void changed();
    void added(const QString &key, const QString &name);
    void failed(const QString &key, const QString &message);
    void arrived(const QString &key);        // in the hub now, or a new version of it

private:
    struct Entry {
        QString id, name, version, about, more, by, path;
        QStringList sites;
        QVariantMap files;                   // name: SHA-256
        QVariantMap card() const;
    };
    using Done = std::function<void(const QByteArray &body, const QString &error)>;
    void get(const QString &path, qint64 most, Done done);
    void verify(const QByteArray &list, const QByteArray &signature, std::function<void(bool)> done);
    bool take(const QByteArray &list, bool fresh);     // false: not a list we understand
    bool waiting() const;                    // for one that was added, but isn't here yet
    void settle();                           // updates, icons, what was taken back
    void fetch(const Entry &entry, std::function<void(const QString &error)> done);
    void done(const QString &problem);
    QStringList accepted(const QString &key) const;    // the websites the owner said yes to
    static bool newer(const QString &a, const QString &b);
    static QString cache();
    const Entry *entry(const QString &key) const;

    VideoHub *m_hub = nullptr;
    QNetworkAccessManager m_net;
    QTimer m_daily;
    QList<Entry> m_entries;
    QHash<QString, QString> m_pulled;        // id: why
    QHash<QString, QString> m_here;          // on the box: id, version
    QStringList m_adding, m_fetching;
    qint64 m_serial = 0;
    QDateTime m_checkedAt, m_triedAt;
    bool m_checking = false;
    QString m_problem;
    QSet<QString> m_iconsAsked;
};
