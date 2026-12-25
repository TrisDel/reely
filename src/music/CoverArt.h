#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QTimer>

// Covers the media server doesn't have: looked up by artist and album at
// MusicBrainz (a free music encyclopedia), the picture from its Cover Art
// Archive, and kept in ~/.local/share/reely/covers. No account or key. Only
// the artist's and album's names are sent. [music] findCovers=false turns it
// off.
class CoverArt : public QObject
{
    Q_OBJECT
public:
    explicit CoverArt(QObject *parent = nullptr);

    static QString folder();
    static bool enabled();
    // The kept cover's file address, or "" (then it's looked up, and found()
    // follows if there is one).
    QString cover(const QString &artist, const QString &album);

    // The best match in MusicBrainz's answer (a release group's id), or "".
    static QString bestMatch(const QByteArray &json, const QString &artist, const QString &album);
    // For tests: both sites' address, and the pause between questions.
    void setSites(const QString &musicBrainz, const QString &archive, int pauseMs);

signals:
    void found(const QString &artist, const QString &album, const QString &url);

private:
    struct Wanted { QString artist, album, file; };
    void next();
    void fetch(const Wanted &w, const QUrl &url);
    void missing(const Wanted &w);
    QNetworkRequest request(const QUrl &url) const;

    QNetworkAccessManager m_net;
    QString m_musicBrainz = QStringLiteral("https://musicbrainz.org");
    QString m_archive = QStringLiteral("https://coverartarchive.org");
    QList<Wanted> m_queue;
    QSet<QString> m_asked;       // in this run
    QTimer m_pause;              // MusicBrainz allows one question a second
    bool m_busy = false;
};
