#include "TrackMemory.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <algorithm>

namespace TrackMemory {

namespace {
constexpr auto kGroup = "tracks";
// QSettings keys can't contain '/' or ':' safely in every backend.
QString settingsKey(const QString &key) { return QString(key).replace(':', '_').replace('/', '_'); }
// Stored as one line of JSON: readable in reely.conf.
QVariantMap read(const QSettings &s, const QString &key)
{
    return QJsonDocument::fromJson(s.value(key).toString().toUtf8()).object().toVariantMap();
}
} // namespace

RememberedTracks load(const QString &key)
{
    if (key.isEmpty())
        return {};
    QSettings s;
    s.beginGroup(kGroup);
    return RememberedTracks::fromVariantMap(read(s, settingsKey(key)));
}

void save(const QString &key, const RememberedTracks &tracks)
{
    if (key.isEmpty())
        return;
    QSettings s;
    s.beginGroup(kGroup);
    QVariantMap m = tracks.toVariantMap();
    m.insert("used", QDateTime::currentMSecsSinceEpoch());
    s.setValue(settingsKey(key),
               QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Compact)));

    // Forget the least recently used beyond the limit.
    QStringList keys = s.childKeys();
    if (keys.size() <= kMaxEntries)
        return;
    std::sort(keys.begin(), keys.end(), [&](const QString &a, const QString &b) {
        return read(s, a).value("used").toLongLong() < read(s, b).value("used").toLongLong();
    });
    for (qsizetype i = 0; i < keys.size() - kMaxEntries; ++i)
        s.remove(keys[i]);
}

} // namespace TrackMemory
