#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#ifdef REEL_WEB
#include "../web/WebServer.h"
#endif

// The tiles of the TV's home screen as the phone sees them, QML singleton
// `Shelf`: AppsHome.qml keeps the list ([{key, name, sub, enabled}]), and a
// tile tapped on the phone comes back as openRequested.
class AppShelf : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Shelf)
    QML_SINGLETON
    Q_PROPERTY(QVariantList apps MEMBER m_apps NOTIFY appsChanged)

public:
    explicit AppShelf(QObject *parent = nullptr)
        : QObject(parent)
    {
#ifdef REEL_WEB
        WebServer::setShelf(this);
#endif
    }

signals:
    void appsChanged();
    void openRequested(const QString &key);

private:
    QVariantList m_apps;
};
