#include "AppShelf.h"

#include <QSettings>
#include <algorithm>
#include <utility>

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
    for (App &a : m_known)
        if (a.key == key) {                  // a new version of it
            if (!outside.isEmpty())
                a = {key, name, about, outside};
            emit changed();
            return;
        }
    m_known.append({key, name, about, outside});
    touch();
}

void AppShelf::dropApp(const QString &key)
{
    if (m_known.removeIf([&](const App &a) { return a.key == key; }) > 0)
        touch();
}

void AppShelf::setStore(std::function<QVariantList()> offers, std::function<QVariantMap(const QString &)> note,
                        std::function<bool(const QString &)> add, std::function<bool(const QString &)> allow)
{
    m_offers = std::move(offers);
    m_note = std::move(note);
    m_add = std::move(add);
    m_allow = std::move(allow);
    touch();
}

QVariantList AppShelf::offered() const
{
    QVariantList out = m_offers ? m_offers() : QVariantList();
    out.removeIf([this](const QVariant &v) { return has(v.toMap().value(QStringLiteral("key")).toString()); });
    return out;
}

// The keys stay where they are in the list, so the cards on the Apps page
// aren't all made anew when one comes or goes.
void AppShelf::touch()
{
    QStringList now;
    for (const App &a : std::as_const(m_known))
        now << a.key;
    for (const QVariant &v : offered())
        now << v.toMap().value(QStringLiteral("key")).toString();
    QStringList keys = m_keys;
    keys.removeIf([&](const QString &k) { return !now.contains(k); });
    for (const QString &k : std::as_const(now))
        if (!keys.contains(k))
            keys << k;
    if (keys != m_keys) {
        m_keys = keys;
        emit keysChanged();
    }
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

QStringList AppShelf::outsideKeys() const
{
    QStringList out;
    for (const App &a : m_known)
        if (!a.outside.isEmpty())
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
                    for (const char *more : {"more", "sites", "icon", "by", "version"})
                        if (a.outside.contains(QLatin1String(more)))
                            m.insert(QLatin1String(more), a.outside.value(QLatin1String(more)));
                    if (m_note && !a.outside.isEmpty())
                        m.insert(m_note(key));
                    if (m_kept && (m_erasable.contains(key) || !a.outside.isEmpty()))
                        m.insert(QStringLiteral("kept"), m_kept(key));
                    out << m;
                }
    };
    add(shown(), true);
    add(removed(), false);
    for (const QVariant &v : offered()) {
        QVariantMap m = v.toMap();
        m.insert(QStringLiteral("on"), false);
        if (m_note)
            m.insert(m_note(m.value(QStringLiteral("key")).toString()));
        out << m;
    }
    return out;
}

void AppShelf::place(const QString &key)
{
    const auto add = std::exchange(m_add, nullptr);      // it's here: no detour
    setOn(key, true);
    m_add = add;
}

bool AppShelf::setOn(const QString &key, bool on)
{
    const auto known = std::find_if(m_known.cbegin(), m_known.cend(), [&](const App &a) { return a.key == key; });
    if (on && m_add && !isOn(key) && (known == m_known.cend() || !known->outside.isEmpty()))
        return m_add(key);
    if (known == m_known.cend())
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
    keep(order);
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
    const bool outside = std::any_of(m_known.cbegin(), m_known.cend(), [&](const App &a) { return a.key == key && !a.outside.isEmpty(); });
    if (!m_forget || (!m_erasable.contains(key) && !outside) || !setOn(key, false))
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
    keep(order);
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
    keep(order);
}

void AppShelf::keep(QStringList order)
{
    // One that isn't here (yet) keeps its place, behind what it was behind.
    for (qsizetype i = 0; i < m_order.size(); ++i)
        if (const QString &key = m_order.at(i); !has(key) && !order.contains(key)) {
            qsizetype at = 0;
            for (qsizetype before = i - 1; before >= 0 && at == 0; --before)
                at = order.indexOf(m_order.at(before)) + 1;
            order.insert(at, key);
        }
    m_order = order;
    QSettings s;
    s.setValue(QStringLiteral("home/order"), m_order);
    s.setValue(QStringLiteral("home/removed"), m_removed);
    emit changed();
}
