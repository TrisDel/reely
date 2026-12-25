#include "AppShelf.h"

#include <QSettings>

#ifdef REEL_WEB
#include "web/WebServer.h"
#endif

AppShelf::AppShelf(QObject *parent)
    : QObject(parent)
    , m_order(QSettings().value(QStringLiteral("home/order")).toStringList())
    , m_removed(QSettings().value(QStringLiteral("home/removed")).toStringList())
{
#ifdef REEL_WEB
    WebServer::setShelf(this);
#endif
}

AppShelf::~AppShelf() = default;

void AppShelf::addApp(const QString &key, const QString &name, const QString &about, const QVariantMap &outside)
{
    if (has(key))
        return;
    m_known.append({key, name, about, outside});
    emit keysChanged();
    emit changed();
}

bool AppShelf::has(const QString &key) const
{
    for (const App &a : m_known)
        if (a.key == key)
            return true;
    return false;
}

bool AppShelf::isOn(const QString &key) const
{
    for (const App &a : m_known)
        if (a.key == key)
            return !m_removed.contains(key) && (a.outside.isEmpty() || m_order.contains(key));
    return false;
}

QStringList AppShelf::keys() const
{
    QStringList out;
    for (const App &a : m_known)
        out << a.key;
    return out;
}

QStringList AppShelf::shown() const
{
    QStringList out;
    for (const QString &key : m_order)
        if (isOn(key) && !out.contains(key))
            out << key;
    for (const App &a : m_known)          // never moved, or new in this version
        if (isOn(a.key) && !out.contains(a.key))
            out << a.key;
    return out;
}

QStringList AppShelf::removed() const
{
    QStringList out;
    for (const App &a : m_known)
        if (!isOn(a.key))
            out << a.key;
    return out;
}

QVariantList AppShelf::all() const
{
    QVariantList out;
    const auto add = [&](const QStringList &keys, bool on) {
        for (const QString &key : keys)
            for (const App &a : m_known)
                if (a.key == key) {
                    QVariantMap m{{"key", a.key}, {"name", a.name}, {"about", a.about}, {"on", on}};
                    for (const char *more : {"more", "sites", "icon"})
                        if (a.outside.contains(QLatin1String(more)))
                            m.insert(QLatin1String(more), a.outside.value(QLatin1String(more)));
                    if (m_erasable.contains(key))
                        m.insert(QStringLiteral("kept"), m_kept(key));
                    out << m;
                }
    };
    add(shown(), true);
    add(removed(), false);
    return out;
}

bool AppShelf::setOn(const QString &key, bool on)
{
    if (!has(key))
        return false;
    if (isOn(key) == on)
        return true;
    QStringList order = shown();
    if (on) {
        m_removed.removeAll(key);
        order << key;
    } else {
        m_removed << key;
        order.removeAll(key);
    }
    m_order = order;
    keep();
    emit switched(key, on);
    return true;
}

void AppShelf::setErasable(const QStringList &keys, std::function<QVariantMap(const QString &)> kept,
                           std::function<void(const QString &)> forget)
{
    m_erasable = keys;
    m_kept = std::move(kept);
    m_forget = std::move(forget);
    emit changed();
}

bool AppShelf::erase(const QString &key)
{
    if (!m_erasable.contains(key) || !setOn(key, false))
        return false;
    m_forget(key);                       // after its work has stopped
    emit changed();
    return true;
}

void AppShelf::move(const QString &key, int to)
{
    QStringList order = shown();
    const int from = int(order.indexOf(key));
    to = qBound(0, to, int(order.size()) - 1);
    if (from < 0 || from == to)
        return;
    order.move(from, to);
    m_order = order;
    keep();
}

void AppShelf::setOrder(const QStringList &keys)
{
    const QStringList was = shown();
    QStringList order;
    for (const QString &key : keys + was)
        if (was.contains(key) && !order.contains(key))
            order << key;
    if (order == was)
        return;
    m_order = order;
    keep();
}

void AppShelf::keep()
{
    QSettings s;
    s.setValue(QStringLiteral("home/order"), m_order);
    s.setValue(QStringLiteral("home/removed"), m_removed);
    emit changed();
}
