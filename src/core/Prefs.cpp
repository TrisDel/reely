#include "Prefs.h"

#include <QHash>
#include <QSettings>
#include <QStringList>

namespace {
struct Pref { QVariant standard; int min = 0, max = 0; };
const QHash<QString, Pref> &prefs()
{
    static const QHash<QString, Pref> all{
        {QStringLiteral("audio/delayMs"), {0, -2000, 2000}},
        {QStringLiteral("audio/maxChannels"), {0, 0, 8}},
        {QStringLiteral("audio/passthrough"), {QString()}},
        {QStringLiteral("display/matchFrameRate"), {true}},
        {QStringLiteral("display/intro"), {true}},
        {QStringLiteral("home/recentlyAdded"), {false}},
        {QStringLiteral("screensaver/minutes"), {5, 0, 120}},
    };
    return all;
}
} // namespace

QVariant Prefs::value(const QString &key) const
{
    const auto p = prefs().constFind(key);
    if (p == prefs().cend())
        return {};
    const QVariant v = QSettings().value(key, p->standard);
    switch (p->standard.typeId()) {
    case QMetaType::Bool: return v.toBool();
    case QMetaType::Int: return qBound(p->min, v.toInt(), p->max);
    default:                       // "ac3,eac3" without quotes is read as a list
        return v.typeId() == QMetaType::QStringList ? v.toStringList().join(QLatin1Char(',')) : v.toString().trimmed();
    }
}

bool Prefs::set(const QString &key, const QVariant &value)
{
    const auto p = prefs().constFind(key);
    if (p == prefs().cend())
        return false;
    QVariant v = value;
    if (!v.convert(p->standard.metaType()))
        return false;
    if (p->standard.typeId() == QMetaType::Int && (v.toInt() < p->min || v.toInt() > p->max))
        return false;
    QSettings().setValue(key, v);
    ++m_count;
    emit changed(key);
    return true;
}
