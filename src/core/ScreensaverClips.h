#pragma once

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <qqmlintegration.h>

class QNetworkAccessManager;
class QNetworkReply;

// Screensaver videos kept on the box itself, in ~/.local/share/reely/screensaver.
// The screensaver plays them (shuffled, round after round) together with the
// server's "Screensaver" library, Plex or Jellyfin, or on their own.
//
// They come from two places:
//  * Apple TV's own aerials: the box reads Apple's current catalogue (the
//    one Apple TVs use), sorts the videos into groups (cities, nature and
//    coasts, under the sea, Earth from space) and downloads the groups you
//    tick, in 1080p H.264, straight from Apple. They're Apple's videos:
//    fetched for this box, the way the Aerial screensaver for Mac does;
//    reely doesn't carry or pass them on. Resumes where it stopped.
//  * the viewer's own files, uploaded from the web page in pieces
//    (any size; nothing is held in memory).
// QML singleton "ScreensaverClips"; also behind /api/screensaver.
class ScreensaverClips : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit ScreensaverClips(QObject *parent = nullptr);
    ~ScreensaverClips() override;

    // The folder (made on first use). Tests point it elsewhere.
    QString folder() const;
    void setFolder(const QString &folder);
    // Tests: where the catalogue comes from, and which certificate the
    // video site's chain must contain (SHA-256, hex) for it to be trusted.
    void setCatalogueUrls(const QStringList &urls) { m_catalogueUrls = urls; }
    void setPinnedCa(const QByteArray &sha256Hex) { m_pinnedCa = sha256Hex; }
    void setSpaceCheck(bool on) { m_spaceCheck = on; }

    // What the screensaver plays: [{url, file, name, seconds, bytes, set,
    // onBox, places}] (seconds 0 = unknown; the screensaver finds out once the file
    // is open).
    Q_INVOKABLE QVariantList clips() const;

    // For the web page: {sets: [...], clips: [...], freeBytes}. Asks Apple
    // for its catalogue first when there's none yet or it's a week old.
    QVariantMap status();
    void refreshCatalogue(bool force = false);

    // Download the ticked groups (each: how many per group should be on the
    // box, spread over different places; 0 = all) / stop / delete. Return an
    // error for the page, or an empty string.
    QString getAerials(const QStringList &groups, int each = 0);
    void cancel();
    QString removeSet(const QString &id, const QStringList &groups = {});
    // One video (a file name from clips()).
    QString remove(const QString &file);

    // Uploads, in pieces: offset 0 starts the file (total = its size, to
    // check the space), later pieces must follow on exactly; done renames it
    // into place. Return an error, or empty; *have = bytes received so far.
    QString uploadPiece(const QString &file, qint64 offset, qint64 total, const QByteArray &data,
                        qint64 *have);
    QString uploadDone(const QString &file, QString *savedAs);

    static bool fileNameOk(const QString &file);
    // The parts the box needs from Apple's catalogue (a tar with
    // entries.json inside): [{id, name, group, time, url, places}] or empty.
    // places: what is in view from which second on, [[0, "Half Dome in…"], …].
    static QVariantList parseCatalogue(const QByteArray &tar);
    // The texts of a .strings file (a binary property list), by their key.
    static QHash<QString, QString> strings(const QByteArray &bplist);
    static QString groupOf(const QString &scene, const QString &label, const QString &url);
    static constexpr qint64 kPieceMax = 16 * 1024 * 1024;

signals:
    void changed();

private:
    struct Aerial { QString id, name, group, time, url, file; qint64 bytes = -1; QVariantList places = {}; };
    struct Job { QString file, url, name; qint64 bytes = 0; };

    void loadCache();
    void saveCache() const;
    void fetchCatalogue(int index);
    void sizeNext();
    void startNext();
    void finishCurrent();
    void fail(const QString &why);
    void trustApple(QNetworkReply *reply) const;
    QNetworkAccessManager *net();
    QString path(const QString &file) const;
    QString nameOf(const QString &file) const;

    QString m_folder;
    QStringList m_catalogueUrls;
    QByteArray m_pinnedCa;
    bool m_spaceCheck = true, m_oldList = false;      // the list on the box is from before the places
    QNetworkAccessManager *m_net = nullptr;

    // Apple's catalogue (also kept on disk, so names survive without it).
    QList<Aerial> m_aerials;
    QDateTime m_catalogueAt;
    bool m_catalogueLoading = false;
    QString m_catalogueError;
    int m_sizing = 0;            // size checks under way
    QList<int> m_sizeQueue;      // indexes into m_aerials

    // The download in progress.
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    bool m_downloading = false;
    QList<Job> m_queue;
    Job m_current;
    qint64 m_bytesDone = 0;    // finished files of this run
    qint64 m_bytesTotal = 0;   // everything this run fetches (estimated)
    qint64 m_currentStart = 0; // the part file's size when this request began
    qint64 m_received = 0;
    qint64 m_lastNote = 0;
    int m_filesDone = 0;
    int m_filesTotal = 0;
    QString m_error;
};
