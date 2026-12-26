#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// The settings in reely.conf that the TV's Settings screen shows, QML
// singleton "Prefs". Only these: anything else is refused. `count` goes up
// with every change, so a page that reads it is drawn again.
class Prefs : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    explicit Prefs(QObject *parent = nullptr) : QObject(parent) {}
    int count() const { return m_count; }
    Q_INVOKABLE QVariant value(const QString &key) const;
    Q_INVOKABLE bool set(const QString &key, const QVariant &value);

signals:
    void changed(const QString &key);

private:
    int m_count = 0;
};
