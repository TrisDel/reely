#pragma once

#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

class QNetworkReply;

// Moments, QML singleton `Moments`: your own photos and videos, together.
// They come from Immich (immich.app), which already knows faces, places,
// albums and which photos are near-copies of each other; reely only asks it
// and shows the answers well.
//
// It signs in once with an email and a password, like Jellyfin, and keeps
// the token (not the password) in reely.conf, [moments].
//
// What it knows of every photo is kept in a small file, so the first page
// is there at once: ~/.cache/reely/moments/index.json, a list of
// {id, at (local time, seconds), video, seconds, city, country, lat, lon, ratio}.
class Moments : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool signedIn READ signedIn NOTIFY accountChanged)
    // Something to show: Immich, a shared folder, or both.
    Q_PROPERTY(bool ready READ ready NOTIFY accountChanged)
    // The shared folder on the NAS: "" (none), connecting, connected, failed.
    Q_PROPERTY(QString folderState READ folderState NOTIFY folderChanged)
    Q_PROPERTY(QString folderShare READ folderShare NOTIFY folderChanged)
    Q_PROPERTY(QString folderMessage READ folderMessage NOTIFY folderChanged)
    // While it's being read: "1,200 of 6,112"; after: how many, and how many
    // of those are left out because Immich has them already.
    Q_PROPERTY(QString folderProgress READ folderProgress NOTIFY folderChanged)
    Q_PROPERTY(QString server READ server NOTIFY accountChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY accountChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY indexChanged)
    // [{key: "2026-12", title: "December 2026", count, cover}], newest first.
    Q_PROPERTY(QVariantList months READ months NOTIFY indexChanged)
    // [{title: "1 year ago", sub, cover, ids}]
    Q_PROPERTY(QVariantList onThisDay READ onThisDay NOTIFY indexChanged)
    // [{key, title, sub, cover, from, to}]: away from home, newest first.
    Q_PROPERTY(QVariantList trips READ trips NOTIFY indexChanged)
    Q_PROPERTY(QVariantList people READ people NOTIFY indexChanged)     // [{id, title, cover}]
    Q_PROPERTY(QVariantList albums READ albums NOTIFY indexChanged)     // [{id, title, sub, cover}]
    Q_PROPERTY(bool hideSimilar READ hideSimilar WRITE setHideSimilar NOTIFY settingsChanged)
    // Your own photos on the screensaver, instead of Apple's films.
    Q_PROPERTY(bool onScreensaver READ onScreensaver WRITE setOnScreensaver NOTIFY settingsChanged)

public:
    explicit Moments(QObject *parent = nullptr);
    static Moments *the();

    bool signedIn() const { return !m_token.isEmpty() || !m_key.isEmpty(); }
    bool ready() const { return signedIn() || m_folderState == QLatin1String("connected"); }
    QString folderState() const { return m_folderState; }
    QString folderShare() const { return m_folderShare; }
    QString folderMessage() const { return m_folderMessage; }
    QString folderProgress() const { return m_folderProgress; }
    // Connect the shared folder (reely-share-helper does it, as root), or forget it.
    Q_INVOKABLE void connectFolder(const QString &share, const QString &user, const QString &password);
    Q_INVOKABLE void forgetFolder();
    // Read the folder again: new files only, the rest is known.
    Q_INVOKABLE void readFolder();
    QString server() const { return m_server; }
    QString userName() const { return m_user; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    int count() const { return int(m_all.size()); }
    QVariantList months() const { return m_months; }
    QVariantList onThisDay() const { return m_onThisDay; }
    QVariantList trips() const { return m_trips; }
    QVariantList people() const { return m_people; }
    QVariantList albums() const { return m_albums; }
    bool hideSimilar() const { return m_hideSimilar; }
    void setHideSimilar(bool on);
    bool onScreensaver() const { return m_onScreensaver && ready() && !m_all.isEmpty(); }
    void setOnScreensaver(bool on);
    // Photos for the screensaver, in a random order: wide ones, no videos, no
    // near-copies: [{backdropUrl, name: "Riva del Garda, 4 August 2026"}].
    Q_INVOKABLE QVariantList screensaverItems(int count = 300) const;

    Q_INVOKABLE void signIn(const QString &server, const QString &email, const QString &password);
    static QStringList addressesFor(const QString &typed);
    // With an API key made in Immich (Account Settings → API Keys): for an
    // Immich that signs in only through OAuth, or with a second step.
    Q_INVOKABLE void signInWithKey(const QString &server, const QString &key);
    Q_INVOKABLE void signOut();
    // Everything again from Immich: new photos, people, albums.
    Q_INVOKABLE void refresh();

    // A set of photos and videos, grouped by day, oldest first:
    // listReady(kind, key, {title, sub, days: [{title, sub, items: [asset]}], items: [all]}).
    // kind: "month" (key "2026-12"), "trip" (its key), "day" ("2026-12-24"),
    // "ids" (key: ids joined by ","), "person" or "album" (Immich's id).
    Q_INVOKABLE void list(const QString &kind, const QString &key);
    // What's known of one: detailsReady(id, {when, place, people, camera, from, name}).
    Q_INVOKABLE void details(const QString &id);
    // A picture of one, for an Image: "image://moments/<id>/thumbnail" or /preview.
    Q_INVOKABLE QString picture(const QString &id, bool big = false) const;
    // A video: its address and the header that goes with it.
    Q_INVOKABLE QString videoUrl(const QString &id) const;
    Q_INVOKABLE QString authHeader() const;

    // For the pictures (MomentsImages).
    QNetworkReply *get(const QString &pathAndQuery);
    // An asset as QML gets it, from the index.
    QVariantMap asset(const QJsonObject &a) const;
    // Days away from home, from the index (also for tests).
    static QVariantList findTrips(const QList<QJsonObject> &index);

signals:
    void accountChanged();
    void stateChanged();
    void indexChanged();
    void settingsChanged();
    void signInFailed(const QString &message);
    // Immich has password sign-in turned off: an API key is the way in.
    void needsKey();
    void folderChanged();
    void listReady(const QString &kind, const QString &key, const QVariantMap &list);
    void detailsReady(const QString &id, const QVariantMap &details);

private:
    void trySignIn(QStringList left, const QString &email, const QString &password, const QString &key, const QString &firstProblem);
    void addAuth(QNetworkRequest &r) const;
    void json(const QString &method, const QString &pathAndQuery, const QJsonObject &body,
              std::function<void(const QJsonValue &, int status)> done);
    void loadIndex();
    void saveIndex() const;
    void fetchBuckets(bool withSize);
    void fetchNextBucket();
    void fetchExtras();
    void rebuild();
    QVariantMap unreachable(const QString &title, int status) const;
    QVariantMap grouped(const QString &title, const QString &sub, QList<QJsonObject> items, bool byMonth = false, bool newestFirst = false) const;
    void setBusy(bool on, const QString &error = {});

    QNetworkAccessManager m_net;
    QString m_server, m_token, m_key, m_tryKey, m_user, m_error;
    bool m_busy = false, m_hideSimilar = true, m_withSize = false, m_onScreensaver = false;
    QList<QJsonObject> m_index;            // newest first
    QList<QJsonObject> m_all;              // Immich's and the folder's, newest first
    QSet<QString> m_similar;               // near-copies Immich found: not shown
    QStringList m_buckets;                 // still to fetch
    QList<QJsonObject> m_fresh;            // what this refresh found so far
    QVariantList m_months, m_onThisDay, m_trips, m_people, m_albums;
    int m_generation = 0;
    // The shared folder.
    QString m_folderState, m_folderShare, m_folderMessage, m_folderProgress, m_folderAsked;
    QList<QJsonObject> m_folder;           // what's shown of it, as in m_index
    QTimer m_folderWait;
    std::shared_ptr<std::atomic_bool> m_folderStop;
    bool m_folderReading = false;
    void folderRead(const QVariantList &found);
    void checkWithImmich(QList<QJsonObject> left, const QList<QJsonObject> &todo);
    QString shareState() const;
    void setFolder(const QString &state, const QString &message = {});
};
