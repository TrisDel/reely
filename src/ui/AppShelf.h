#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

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
    // in its order. One from outside reely also has more, sites and icon.
    Q_PROPERTY(QVariantList all READ all NOTIFY changed)
    Q_PROPERTY(QStringList keys READ keys NOTIFY keysChanged)      // the same, in a fixed order
    Q_PROPERTY(QStringList removed READ removed NOTIFY changed)

public:
    explicit AppShelf(QObject *parent = nullptr);
    ~AppShelf() override;

    // An app there is (main.cpp). outside: what an app from outside reely
    // says about itself (VideoHub::about); it's off until somebody adds it.
    void addApp(const QString &key, const QString &name, const QString &about, const QVariantMap &outside = {});

    QVariantList all() const;
    QStringList keys() const;
    QStringList removed() const;
    bool isOn(const QString &key) const;

    // Onto the home screen (at the end) or off it; false: no such app.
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
    void keep();

    QVariantList m_apps;
    QList<App> m_known;
    QStringList m_order, m_removed;            // may name apps that aren't there (now)
};
