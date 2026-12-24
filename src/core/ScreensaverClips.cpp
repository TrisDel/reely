#include "ScreensaverClips.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#ifdef REEL_WEB
#include "../web/WebServer.h"
#endif

namespace {

const QStringList kVideoSuffixes = {
    QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mov"), QStringLiteral("mkv"),
    QStringLiteral("webm"), QStringLiteral("avi"), QStringLiteral("ts"), QStringLiteral("m2ts"),
    QStringLiteral("mpg"), QStringLiteral("mpeg"), QStringLiteral("wmv"),
};
constexpr qint64 kSpareBytes = 512LL * 1024 * 1024; // never fill the disk to the brim
constexpr int kTimeoutMs = 60000;                    // no data for this long: stop

QString partName(const QString &file) { return QLatin1Char('.') + file + QStringLiteral(".part"); }
QString uploadName(const QString &file) { return QLatin1Char('.') + file + QStringLiteral(".upload"); }

} // namespace

// The ready-made set. Every file: NASA Johnson Space Center footage on the
// Internet Archive, marked "Public Domain Mark 1.0" there (checked one by
// one); 720p H.264, light enough for any box. Sizes from the archive's
// listings (for the space check and progress; the real size comes with
// the download).
const QList<ScreensaverClips::Set> &ScreensaverClips::sets()
{
    constexpr qint64 MB = 1024 * 1024;
    static const QList<Set> all = {
        {"nasa-earth", "Earth from space",
         "Views of Earth from the International Space Station: the planet by day and by night, "
         "the southern lights, storms seen from above.",
         "NASA Johnson Space Center · public domain",
         {
             {"nasa-earth-views.mov",
              "ISSVideoResourceEarthViews720p/ISS%20Video%20Resource_Earth_Views_720p.mov",
              "Earth from the space station", 647 * MB, 336},
             {"nasa-station-over-earth.mov",
              "ISSVideoResourceExteriorViews720p/ISS%20Video%20Resource_ExteriorViews_720p.mov",
              "The space station over Earth", 566 * MB, 267},
             {"nasa-africa-middle-east.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AfricaAndMideast_720p.mov",
              "Africa and the Middle East", 19 * MB, 0},
             {"nasa-aurora-asia-guam.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AuroraAustalis_Asia_Guam_720p.mov",
              "Southern lights over Asia and Guam", 17 * MB, 0},
             {"nasa-aurora-australia-new-zealand.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AuroraAustalis_AustraliaNewZealand_720p.mov",
              "Southern lights over Australia and New Zealand", 11 * MB, 0},
             {"nasa-aurora-indian-ocean.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AuroraAustalis_IndianOcean_720p.mov",
              "Southern lights over the Indian Ocean", 10 * MB, 0},
             {"nasa-aurora-madagascar.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AuroraAustalis_Madagascar_720p.mov",
              "Southern lights near Madagascar", 13 * MB, 0},
             {"nasa-aurora-americas.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_AuroraAustalis_USandSouthAmerica_720p.mov",
              "Southern lights, the Americas", 21 * MB, 0},
             {"nasa-cuba-bahamas.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_CubaAndTheBahamas_720p.mov",
              "Cuba and the Bahamas", 9 * MB, 0},
             {"nasa-hurricane-irene.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_HurricanIrene_720p.mov",
              "Hurricane Irene", 11 * MB, 0},
             {"nasa-california-hudson-bay.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_SouthCaliforniatoHudsonBay_720p.mov",
              "Southern California to Hudson Bay", 15 * MB, 0},
             {"nasa-tropical-storm-lee.mov",
              "Time-lapseAstronautPhotographyOfEarth/TimeLapse_TropicalStormLee_720p.mov",
              "Tropical Storm Lee", 14 * MB, 0},
         }},
    };
    return all;
}

const ScreensaverClips::Set *ScreensaverClips::findSet(const QString &id)
{
    for (const Set &s : sets())
        if (id == QLatin1String(s.id))
            return &s;
    return nullptr;
}

const ScreensaverClips::SetFile *ScreensaverClips::findSetFile(const QString &file)
{
    for (const Set &s : sets())
        for (const SetFile &f : s.files)
            if (file == QLatin1String(f.file))
                return &f;
    return nullptr;
}

ScreensaverClips::ScreensaverClips(QObject *parent)
    : QObject(parent)
    , m_sourceBase(QStringLiteral("https://archive.org/download/"))
{
#ifdef REEL_WEB
    WebServer::setScreensaver(this);
#endif
}

ScreensaverClips::~ScreensaverClips()
{
#ifdef REEL_WEB
    if (WebServer::screensaver() == this)
        WebServer::setScreensaver(nullptr);
#endif
    if (m_reply)
        m_reply->abort();
}

QString ScreensaverClips::folder() const
{
    const QString f = m_folder.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/reely/screensaver")
        : m_folder;
    QDir().mkpath(f);
    return f;
}

QString ScreensaverClips::path(const QString &file) const
{
    return folder() + QLatin1Char('/') + file;
}

// A plain file name with a video's ending: no folders, nothing hidden.
bool ScreensaverClips::fileNameOk(const QString &file)
{
    if (file.isEmpty() || file.size() > 150 || file.startsWith(QLatin1Char('.'))
        || file.contains(QLatin1Char('/')) || file.contains(QLatin1Char('\\')))
        return false;
    for (const QChar c : file)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            return false;
    return kVideoSuffixes.contains(QFileInfo(file).suffix().toLower());
}

QVariantList ScreensaverClips::clips() const
{
    QVariantList out;
    const QDir dir(folder());
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name)) {
        if (!fileNameOk(fi.fileName()) || fi.size() == 0)
            continue;
        const SetFile *known = findSetFile(fi.fileName());
        out.append(QVariantMap{
            {"url", QUrl::fromLocalFile(fi.absoluteFilePath()).toString()},
            {"file", fi.fileName()},
            {"name", known ? QString::fromUtf8(known->name) : fi.completeBaseName()},
            {"seconds", known ? known->seconds : 0},
            {"bytes", fi.size()},
            {"set", known ? QStringLiteral("nasa-earth") : QString()},
            {"onBox", true},
        });
    }
    return out;
}

QVariantMap ScreensaverClips::status() const
{
    QVariantList setList;
    for (const Set &s : sets()) {
        int have = 0;
        qint64 bytes = 0;
        for (const SetFile &f : s.files) {
            bytes += f.bytes;
            if (QFileInfo::exists(path(QString::fromUtf8(f.file))))
                ++have;
        }
        QVariantMap one{
            {"id", QString::fromUtf8(s.id)},
            {"name", QString::fromUtf8(s.name)},
            {"about", QString::fromUtf8(s.about)},
            {"credit", QString::fromUtf8(s.credit)},
            {"files", int(s.files.size())},
            {"bytes", bytes},
            {"have", have},
        };
        if (m_setId == QLatin1String(s.id)) {
            const qint64 now = m_bytesDone + m_received;
            one.insert(QStringLiteral("downloading"), QVariantMap{
                {"file", m_filesDone + 1},
                {"files", m_filesTotal},
                {"bytes", now},
                {"total", m_bytesTotal},
                {"percent", m_bytesTotal > 0 ? int(qMin<qint64>(99, now * 100 / m_bytesTotal)) : 0},
            });
        }
        if (m_errorSet == QLatin1String(s.id) && !m_error.isEmpty())
            one.insert(QStringLiteral("error"), m_error);
        setList.append(one);
    }
    return {
        {"sets", setList},
        {"clips", clips()},
        {"freeBytes", QStorageInfo(folder()).bytesAvailable()},
    };
}

QString ScreensaverClips::getSet(const QString &id)
{
    const Set *s = findSet(id);
    if (!s)
        return QStringLiteral("there's no such set");
    if (!m_setId.isEmpty())
        return m_setId == id ? QString() : QStringLiteral("another download is still running");
    m_queue.clear();
    m_bytesTotal = 0;
    qint64 needed = 0;
    for (const SetFile &f : s->files) {
        const QString file = QString::fromUtf8(f.file);
        if (QFileInfo::exists(path(file)))
            continue;
        m_queue.append(&f);
        m_bytesTotal += f.bytes;
        needed += f.bytes - QFileInfo(path(partName(file))).size(); // a part already here counts
    }
    m_error.clear();
    m_errorSet.clear();
    if (m_queue.isEmpty()) {
        emit changed();
        return {};
    }
    const qint64 free = QStorageInfo(folder()).bytesAvailable();
    if (m_spaceCheck && free >= 0 && needed + kSpareBytes > free) {
        constexpr double GB = 1024.0 * 1024 * 1024;
        return QStringLiteral("not enough space on the box: it needs %1 GB and has %2 GB free")
            .arg(QString::number((needed + kSpareBytes) / GB, 'f', 1), QString::number(free / GB, 'f', 1));
    }
    m_setId = id;
    m_bytesDone = 0;
    m_filesDone = 0;
    m_filesTotal = int(m_queue.size());
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    qInfo("reely: screensaver: downloading %d videos of \"%s\"", m_filesTotal, s->name);
    startNext();
    emit changed();
    return {};
}

void ScreensaverClips::startNext()
{
    if (m_queue.isEmpty()) {
        qInfo("reely: screensaver: \"%s\" is on the box", qPrintable(m_setId));
        m_setId.clear();
        m_current = nullptr;
        emit changed();
        return;
    }
    m_current = m_queue.takeFirst();
    const QString file = QString::fromUtf8(m_current->file);
    m_part.close();
    m_part.setFileName(path(partName(file)));
    if (!m_part.open(QIODevice::ReadWrite)) { // keeps what an earlier try fetched
        fail(QStringLiteral("couldn't write to the box's disk"));
        return;
    }
    m_currentStart = m_part.size();
    m_part.seek(m_currentStart);
    m_received = m_currentStart;

    QNetworkRequest req(QUrl(m_sourceBase + QString::fromUtf8(m_current->source)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(kTimeoutMs);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArrayLiteral("reely (screensaver videos)"));
    if (m_currentStart > 0)
        req.setRawHeader("Range", "bytes=" + QByteArray::number(m_currentStart) + '-');
    m_reply = m_net->get(req);

    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this] {
        if (!m_reply)
            return;
        const int code = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 200 && m_currentStart > 0) { // the server ignored the range: start over
            m_part.resize(0);
            m_part.seek(0);
            m_currentStart = 0;
            m_received = 0;
        }
    });
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        if (!m_reply)
            return;
        const int code = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code != 200 && code != 206)
            return; // an error page: not written; finished() says what
        const QByteArray chunk = m_reply->readAll();
        if (m_part.write(chunk) != chunk.size()) {
            m_reply->abort();
            fail(QStringLiteral("the box's disk is full"));
            return;
        }
        m_received += chunk.size();
        if (m_received - m_lastNote > 4 * 1024 * 1024 || m_received < m_lastNote) {
            m_lastNote = m_received;
            emit changed();
        }
    });
    connect(m_reply, &QNetworkReply::finished, this, &ScreensaverClips::finishCurrent);
}

void ScreensaverClips::finishCurrent()
{
    QNetworkReply *reply = m_reply;
    if (!reply || !m_current)
        return;
    reply->deleteLater();
    m_reply = nullptr;
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() == QNetworkReply::OperationCanceledError && m_setId.isEmpty())
        return; // cancelled; cancel() has tidied up
    // 416: asked for bytes past the end, i.e. the part file is already whole.
    const bool whole = code == 416 && m_currentStart > 0;
    if (!whole && (reply->error() != QNetworkReply::NoError || (code != 200 && code != 206))) {
        const QString why = reply->error() == QNetworkReply::OperationCanceledError
            ? QStringLiteral("the connection stopped (no data for a minute)")
            : code >= 400 ? QStringLiteral("the video site answered %1").arg(code)
                          : reply->errorString();
        qWarning("reely: screensaver: %s failed: %s", m_current->file, qPrintable(why));
        fail(QStringLiteral("couldn't download \"%1\": %2 · try again to carry on where it stopped")
                 .arg(QString::fromUtf8(m_current->name), why));
        return;
    }
    if (!whole)
        m_part.write(reply->readAll());
    const qint64 size = m_part.size();
    m_part.close();
    if (size < 64 * 1024) {
        QFile::remove(m_part.fileName());
        fail(QStringLiteral("\"%1\" came back empty").arg(QString::fromUtf8(m_current->name)));
        return;
    }
    const QString final = path(QString::fromUtf8(m_current->file));
    QFile::remove(final);
    if (!QFile::rename(m_part.fileName(), final)) {
        fail(QStringLiteral("couldn't write to the box's disk"));
        return;
    }
    m_bytesDone += m_current->bytes;
    m_received = 0;
    ++m_filesDone;
    m_current = nullptr;
    emit changed();
    startNext();
}

void ScreensaverClips::fail(const QString &why)
{
    m_error = why;
    m_errorSet = m_setId;
    m_setId.clear();
    m_queue.clear();
    m_current = nullptr;
    m_part.close();
    emit changed();
}

void ScreensaverClips::cancel()
{
    if (m_setId.isEmpty())
        return;
    m_setId.clear();
    m_queue.clear();
    m_current = nullptr;
    if (m_reply)
        m_reply->abort(); // the part file stays: getting the set again carries on
    m_part.close();
    emit changed();
}

QString ScreensaverClips::removeSet(const QString &id)
{
    const Set *s = findSet(id);
    if (!s)
        return QStringLiteral("there's no such set");
    if (m_setId == id)
        cancel();
    for (const SetFile &f : s->files) {
        const QString file = QString::fromUtf8(f.file);
        QFile::remove(path(file));
        QFile::remove(path(partName(file)));
    }
    if (m_errorSet == id) {
        m_error.clear();
        m_errorSet.clear();
    }
    emit changed();
    return {};
}

QString ScreensaverClips::remove(const QString &file)
{
    if (!fileNameOk(file) || !QFileInfo::exists(path(file)))
        return QStringLiteral("there's no such video on the box");
    if (!QFile::remove(path(file)))
        return QStringLiteral("couldn't delete it");
    emit changed();
    return {};
}

QString ScreensaverClips::uploadPiece(const QString &file, qint64 offset, qint64 total,
                                      const QByteArray &data, qint64 *have)
{
    *have = 0;
    if (!fileNameOk(file))
        return QStringLiteral("that isn't a video file reely plays (mp4, mkv, mov, webm, …)");
    if (data.size() > kPieceMax)
        return QStringLiteral("piece too large");
    QFile part(path(uploadName(file)));
    if (offset == 0) {
        const qint64 free = QStorageInfo(folder()).bytesAvailable();
        if (m_spaceCheck && total > 0 && free >= 0 && total + kSpareBytes > free)
            return QStringLiteral("not enough space on the box for this video");
        if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return QStringLiteral("couldn't write to the box's disk");
    } else {
        *have = part.size();
        if (!part.exists() || part.size() != offset)
            return QStringLiteral("pieces out of order");
        if (!part.open(QIODevice::WriteOnly | QIODevice::Append))
            return QStringLiteral("couldn't write to the box's disk");
    }
    if (part.write(data) != data.size()) {
        part.close();
        part.remove();
        return QStringLiteral("the box's disk is full");
    }
    *have = part.size();
    return {};
}

QString ScreensaverClips::uploadDone(const QString &file, QString *savedAs)
{
    if (!fileNameOk(file))
        return QStringLiteral("that isn't a video file reely plays");
    const QString part = path(uploadName(file));
    if (QFileInfo(part).size() == 0)
        return QStringLiteral("nothing arrived");
    // Never over another video: "name (2).mp4" instead.
    QString name = file;
    const QFileInfo fi(file);
    for (int n = 2; QFileInfo::exists(path(name)); ++n)
        name = QStringLiteral("%1 (%2).%3").arg(fi.completeBaseName()).arg(n).arg(fi.suffix());
    if (!QFile::rename(part, path(name)))
        return QStringLiteral("couldn't write to the box's disk");
    *savedAs = name;
    qInfo("reely: screensaver: added %s", qPrintable(name));
    emit changed();
    return {};
}
