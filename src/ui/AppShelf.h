#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

// The apps on the TV's home screen, QML singleton `Shelf`: which there are,
// which are on the home screen, and in what order (kept in reely.conf,
// [home]; so part of a backup). Removing one only takes its tile away and
// ends its work in the background (switched); what belongs to it stays, so
// adding it back brings everything back.
//
// Also the tiles as the phone sees them: AppsHome.qml keeps `apps`
// ([{key, name, sub, enabled}]), and a tile tapped on the phone comes back as
// openRequested.
class AppShelf : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Shelf)
    QML_SINGLETON
    Q_PROPERTY(QVariantList apps MEMBER m_apps NOTIFY appsChanged)
    // Every app: [{key, name, about, on}], those on the home screen first,
    // in its order. One from outside reely also has more, sites and icon;
    // one that can be removed completely has kept: what would go, counted
    // ({channels, later, started}). Those of the store that aren't on the box
    // yet are there too, and what the store has to say: adding, update, pulled.
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QStringList keys READ keys NOTIFY keysChanged)      // the same, in a fixed order
    Q_PROPERTY(QStringList removed READ removed NOTIFY changed)

public:
    explicit AppShelf(QObject *parent = nullptr);
    ~AppShelf() override;

    // An app there is (main.cpp). outside: what an app from outside reely
    // says about itself (VideoHub::about); it's off until somebody adds it.
    void addApp(const QString &key, const QString &name, const QString &about, const QVariantMap &outside = {});
    void dropApp(const QString &key);        // it isn't on the box any more

    // The store (AppStore): what it offers, what it has to say about an app,
    // and adding one (which may take a moment; then place()).
    void setStore(std::function<QVariantList()> offers, std::function<QVariantMap(const QString &)> note,
                  std::function<bool(const QString &)> add, std::function<bool(const QString &)> allow);
    void touch();                            // the store has something new to say
    void place(const QString &key);          // onto the home screen, now
    // Yes to an update that connects to more websites.
    Q_INVOKABLE bool allow(const QString &key) { return m_allow && m_allow(key); }

    QVariantList all() const;
    QStringList keys() const { return m_keys; }
    QStringList removed() const;
    QStringList outsideKeys() const;         // of the apps here, those from outside reely
    bool isOn(const QString &key) const;

    // These can be removed completely: what the box keeps for one, and
    // letting go of it (main.cpp).
    void setErasable(const QStringList &keys, std::function<QVariantMap(const QString &)> kept,
                     std::function<void(const QString &)> forget);
    // Off the home screen, and everything that belongs to it deleted. false:
    // no such app, or one that stays.
    Q_INVOKABLE bool erase(const QString &key);

    // Onto the home screen (at the end) or off it; false: no such app. One
    // from outside reely comes by way of the store.
    Q_INVOKABLE bool setOn(const QString &key, bool on);
    // To this place among those on the home screen.
    Q_INVOKABLE void move(const QString &key, int to);
    // The whole order at once (from the phone); what it leaves out keeps
    // its place after the rest.
    Q_INVOKABLE void setOrder(const QStringList &keys);

signals:
    void appsChanged();
    void changed();
    void keysChanged();
    void switched(const QString &key, bool on);
    void openRequested(const QString &key);

private:
    struct App { QString key, name, about; QVariantMap outside; };
    bool has(const QString &key) const;
    QStringList shown() const;                 // on the home screen, in order
    void keep(QStringList order);

    std::function<QVariantList()> m_offers;
    std::function<QVariantMap(const QString &)> m_note;
    std::function<bool(const QString &)> m_add, m_allow;
    QVariantList offered() const;            // that aren't known here
    QStringList m_keys;
    QStringList m_erasable;
    std::function<QVariantMap(const QString &)> m_kept;
    std::function<void(const QString &)> m_forget;
    QVariantList m_apps;
    QList<App> m_known;
    QStringList m_order, m_removed;            // may name apps that aren't there (now)
};
