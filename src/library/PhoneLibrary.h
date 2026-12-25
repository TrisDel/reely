#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

#include "MediaItem.h"
#include "web/LibraryApi.h"

class Backend;
class LibraryClient;

// The library for the phone app (/api/library/...), on top of the backend
// the TV uses: the TV's own screens aren't touched. Items go out as JSON with
// picture keys instead of server addresses (WebServer fetches a picture only
// by a key handed out here), and play/watched/favourite take ids that were
// handed out, so the phone can only act on what it was shown.
class PhoneLibrary : public QObject, public LibraryApi
{
    Q_OBJECT
public:
    explicit PhoneLibrary(LibraryClient *client, QObject *parent = nullptr);
    ~PhoneLibrary() override;

    bool available() const override;
    void home(Reply reply) override;
    void items(const QString &parentId, Reply reply) override;
    void item(const QString &id, int season, Reply reply) override;
    void search(const QString &text, Reply reply) override;
    QString imageUrl(const QString &key) const override;
    bool play(const QString &id, bool fromStart) override;
    bool playAt(const QString &id, double seconds) override;
    void watchOpen(const QString &id, const QVariantMap &wish, WatchReply reply) override;
    void watchReport(const QString &key, const QString &what, double position, bool paused) override;
    void watchNext(const QString &key, std::function<void(QString id)> reply) override;
    bool setPlayed(const QString &id, bool played) override;
    bool setFavorite(const QString &id, bool favorite) override;

    // One item as the phone gets it (also remembers it, and its pictures).
    QJsonObject json(const MediaItem &item);
    QJsonArray jsonList(const QList<MediaItem> &items);

private:
    QString pictureKey(const QString &url);
    void forgetIfLarge();

    struct Watch { QPointer<Backend> backend; MediaItem item; };
    QPointer<LibraryClient> m_client;
    QHash<QString, Watch> m_watching;       // in browsers now
    QHash<QString, MediaItem> m_known;      // id → item, as last handed out
    QHash<QString, QString> m_pictures;     // key → server address
};
