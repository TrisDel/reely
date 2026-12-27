#include "MomentsImages.h"

#include "Moments.h"
#include "MomentsFolder.h"

#include <QDir>
#include <QFile>
#include <QBuffer>
#include <QImageReader>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThreadPool>

namespace {
class Response : public QQuickImageResponse
{
public:
    Response(const QString &id, const QSize &size) : m_size(size)
    {
        static const QRegularExpression ok(QStringLiteral("^(person:|nas:)?[0-9a-fA-F-]{1,64}/(thumbnail|preview)$"));
        if (!ok.match(id).hasMatch()) {
            QThreadPool::globalInstance()->start([this] { finish({}); });
            return;
        }
        // From the shared folder: made when it was read.
        if (id.startsWith(QLatin1String("nas:"))) {
            m_file = MomentsFolder::pictureFile(id.mid(4).section(QLatin1Char('/'), 0, 0), id.endsWith(QLatin1String("/preview")));
            QThreadPool::globalInstance()->start([this] { finish(read(QFile::encodeName(m_file))); });
            return;
        }
        m_file = MomentsImages::cacheFolder() + QLatin1Char('/') + QString(id).replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char(':'), QLatin1Char('-'));
        if (QFile::exists(m_file)) {
            QThreadPool::globalInstance()->start([this] { finish(read(QFile::encodeName(m_file))); });
            return;
        }
        // The network is the main thread's.
        QMetaObject::invokeMethod(Moments::the(), [this, id] {
            Moments *m = Moments::the();
            if (!m || !m->signedIn()) {
                QThreadPool::globalInstance()->start([this] { finish({}); });
                return;
            }
            const QString asset = id.section(QLatin1Char('/'), 0, 0), which = id.section(QLatin1Char('/'), 1);
            QNetworkReply *r = asset.startsWith(QLatin1String("person:"))
                ? m->get(QStringLiteral("/api/people/%1/thumbnail").arg(asset.mid(7)))
                : m->get(QStringLiteral("/api/assets/%1/thumbnail?size=%2").arg(asset, which));
            QObject::connect(r, &QNetworkReply::finished, r, [this, r] {
                r->deleteLater();
                const QByteArray bytes = r->error() == QNetworkReply::NoError ? r->readAll() : QByteArray();
                if (!bytes.isEmpty()) {
                    QDir().mkpath(MomentsImages::cacheFolder());
                    QFile f(m_file);
                    if (f.open(QIODevice::WriteOnly))
                        f.write(bytes);
                }
                QThreadPool::globalInstance()->start([this, bytes] { finish(fromBytes(bytes)); });
            });
        }, Qt::QueuedConnection);
    }
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }

private:
    QImage read(const QByteArray &path) const
    {
        QFile f(QString::fromLocal8Bit(path));
        return f.open(QIODevice::ReadOnly) ? fromBytes(f.readAll()) : QImage();
    }
    QImage fromBytes(QByteArray bytes) const
    {
        QBuffer buffer(&bytes);
        QImageReader reader(&buffer);
        reader.setAutoTransform(true);
        if (m_size.isValid() && m_size.width() > 0) {
            const QSize full = reader.size();
            if (full.isValid() && full.width() > m_size.width())
                reader.setScaledSize(full.scaled(m_size.width(), m_size.height() > 0 ? m_size.height() : full.height() * m_size.width() / full.width(), Qt::KeepAspectRatio));
        }
        return reader.read();
    }
    void finish(const QImage &image)
    {
        m_image = image;
        emit finished();
    }
    QSize m_size;
    QString m_file;
    QImage m_image;
};
} // namespace

QString MomentsImages::cacheFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/reely/moments/pictures");
}

QQuickImageResponse *MomentsImages::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    return new Response(id, requestedSize);
}
