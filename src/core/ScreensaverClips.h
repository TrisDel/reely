#pragma once

#include <QFile>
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
//  * a ready-made set: NASA footage of Earth from the space station
//    (public domain), downloaded by the box itself, resuming where it
//    stopped if the connection drops;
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
    void setFolder(const QString &folder) { m_folder = folder; }
    // Where the set's files are fetched from (tests: a local server).
    void setSourceBase(const QString &base) { m_sourceBase = base; }
    void setSpaceCheck(bool on) { m_spaceCheck = on; }

    // What the screensaver plays: [{url, file, name, seconds}] (seconds 0 =
    // unknown; the screensaver finds out once the file is open).
    Q_INVOKABLE QVariantList clips() const;

    // For the web page: {sets: [...], clips: [...], freeBytes}.
    QVariantMap status() const;

    // The ready-made set: download what's missing / stop / delete it.
    // Return an error for the page, or an empty string.
    QString getSet(const QString &id);
    void cancel();
    QString removeSet(const QString &id);
    // One video (a file name from clips()).
    QString remove(const QString &file);

    // Uploads, in pieces: offset 0 starts the file (total = its size, to
    // check the space), later pieces must follow on exactly; done renames it
    // into place. Return an error, or empty; *have = bytes received so far.
    QString uploadPiece(const QString &file, qint64 offset, qint64 total, const QByteArray &data,
                        qint64 *have);
    QString uploadDone(const QString &file, QString *savedAs);

    static bool fileNameOk(const QString &file);
    static constexpr qint64 kPieceMax = 16 * 1024 * 1024;

signals:
    void changed();

private:
    struct SetFile { const char *file; const char *source; const char *name; qint64 bytes; int seconds; };
    struct Set { const char *id; const char *name; const char *about; const char *credit; QList<SetFile> files; };
    static const QList<Set> &sets();
    static const Set *findSet(const QString &id);
    static const SetFile *findSetFile(const QString &file);

    void startNext();
    void finishCurrent();
    void fail(const QString &why);
    QString path(const QString &file) const;

    QString m_folder;
    QString m_sourceBase;
    bool m_spaceCheck = true;
    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    // The download in progress: which set, what's left, how far.
    QString m_setId;
    QList<const SetFile *> m_queue;
    const SetFile *m_current = nullptr;
    qint64 m_bytesDone = 0;    // finished files of this run
    qint64 m_bytesTotal = 0;   // everything this run fetches
    qint64 m_currentStart = 0; // the part file's size when this request began
    qint64 m_received = 0;
    qint64 m_lastNote = 0;
    int m_filesDone = 0;
    int m_filesTotal = 0;
    QString m_error;
    QString m_errorSet;
};
