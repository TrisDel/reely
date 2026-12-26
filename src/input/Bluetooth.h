#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

class BluetoothAgent;

using BluezInterfaces = QMap<QString, QVariantMap>;
using BluezObjects = QMap<QDBusObjectPath, BluezInterfaces>;

// Bluetooth controllers, remotes and keyboards: finding, pairing and
// forgetting them from the TV. QML singleton "Bluetooth". The work is
// BlueZ's (Debian's bluez package), over the system bus; reely shows only
// what it can be controlled with, no headphones or phones.
//
// Controllers are the hurried ones: some stay in pairing mode for seconds only.
// So reely looks for their kind of Bluetooth (classic) most of the time, shows
// them before their name is known, and pairs one as soon as it's there.
//
// A controller can only belong to one thing. After it has been on a console
// it is still in BlueZ's list, but it has to be paired again: choosing it
// while it's in pairing mode forgets the old pairing first.
class Bluetooth : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // "none": no Bluetooth in the box; "stuck": there is, but it doesn't
    // start; "off", "on"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool wanted READ wanted NOTIFY changed)             // switched on in the settings
    // [{path, name, kind, connected, battery}]; battery -1: not known
    Q_PROPERTY(QVariantList paired READ paired NOTIFY changed)
    Q_PROPERTY(QVariantList found READ found NOTIFY changed)       // while looking
    Q_PROPERTY(bool looking READ looking NOTIFY changed)
    Q_PROPERTY(int nearby READ nearby NOTIFY changed)              // whatever was heard while looking
    Q_PROPERTY(QString pairing READ pairing NOTIFY changed)        // the one being paired
    Q_PROPERTY(QString code READ code NOTIFY changed)              // to type on a keyboard
    Q_PROPERTY(bool wake READ wake NOTIFY changed)                 // may wake the box from standby

public:
    explicit Bluetooth(QObject *parent = nullptr);
    ~Bluetooth() override;

    QString state() const;
    bool wanted() const { return m_wanted; }
    QVariantList paired() const;
    QVariantList found() const;
    bool looking() const { return m_looking; }
    int nearby() const { return int(m_heard.size()); }
    QString pairing() const { return m_pairing; }
    QString code() const { return m_code; }
    bool wake() const { return m_wake; }
    bool canWake() const;                                          // wake, and something to do it with

    // Bluetooth can be blocked in software (rfkill), and only root may lift
    // that: the updater's helper (main.cpp).
    void setUnblock(std::function<void()> unblock) { m_unblock = std::move(unblock); }
    void unblocked();                                              // it did
    // What the dongle does, for when it doesn't work: BlueZ's side is known
    // here, the kernel's only to root (the helper again). reported() follows.
    void setKernelReport(std::function<void(std::function<void(const QString &)>)> ask) { m_kernel = std::move(ask); }
    Q_INVOKABLE void report();
    void setPhases(int classicMs, int lowMs) { m_classicMs = classicMs; m_lowMs = lowMs; }      // tests

    Q_INVOKABLE void look();
    Q_INVOKABLE void stopLooking();
    Q_INVOKABLE void pair(const QString &path);
    Q_INVOKABLE void connectTo(const QString &path);
    Q_INVOKABLE void disconnectFrom(const QString &path);
    Q_INVOKABLE void forget(const QString &path);
    Q_INVOKABLE void setOn(bool on);
    Q_INVOKABLE void setWake(bool wake);

signals:
    void changed();
    void done(const QString &name, bool connected);                // paired
    void failed(const QString &message);
    void reported(const QString &text);

private slots:
    void added(const QDBusMessage &message);
    void removed(const QDBusMessage &message);
    void altered(const QDBusMessage &message);

private:
    friend class BluetoothAgent;
    using Reply = std::function<void(const QString &error, const QString &message)>;

    void start();                          // the service is there
    void gone();
    void load();
    QString adapter() const;
    QVariantMap device(const QString &path) const;
    QVariantMap row(const QString &path) const;
    bool isPaired(const QString &path) const { return device(path).value(QStringLiteral("Paired")).toBool(); }
    void call(const QString &path, const QString &interface, const QString &method, const QVariantList &args,
              Reply reply = {}, int timeout = 25000);
    void set(const QString &path, const QString &interface, const QString &name, const QVariant &value, Reply reply = {});
    void power(bool on);
    void discover(bool on);
    void nextPhase();
    void hear(const QString &path);
    void startPairing(const QString &path);
    void trust(const QString &path);
    void finish(const QString &path, int tries);
    void giveUp(const QString &error);

    QDBusConnection m_bus;
    BluetoothAgent *m_agent;
    BluezObjects m_objects;
    std::function<void()> m_unblock;
    bool m_here = false, m_wanted = true, m_wake = true, m_looking = false, m_stuck = false, m_askedUnblock = false;
    QString m_pairing, m_code;
    QString m_again;                       // an address: pair it as soon as it's found again
    std::function<void(std::function<void(const QString &)>)> m_kernel;
    QSet<QString> m_heard;                 // addresses, this time
    QHash<QString, int> m_tried;           // paired without being asked, this time
    QString m_lastError;
    bool m_classic = false;                // which kind it's looking for now
    int m_classicMs = 14000, m_lowMs = 6000;
    QTimer m_againTimer, m_check, m_phase;
};

// What BlueZ asks while pairing. Only the device chosen on the TV gets a yes.
class BluetoothAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")
public:
    explicit BluetoothAgent(Bluetooth *owner) : QObject(owner), m_owner(owner) {}

public slots:
    Q_SCRIPTABLE void Release() {}
    Q_SCRIPTABLE void Cancel();
    Q_SCRIPTABLE QString RequestPinCode(const QDBusObjectPath &device);
    Q_SCRIPTABLE uint RequestPasskey(const QDBusObjectPath &device);
    Q_SCRIPTABLE void DisplayPinCode(const QDBusObjectPath &device, const QString &code);
    Q_SCRIPTABLE void DisplayPasskey(const QDBusObjectPath &device, uint code, ushort entered);
    Q_SCRIPTABLE void RequestConfirmation(const QDBusObjectPath &device, uint code);
    Q_SCRIPTABLE void RequestAuthorization(const QDBusObjectPath &device);
    Q_SCRIPTABLE void AuthorizeService(const QDBusObjectPath &device, const QString &uuid);

private:
    bool chosen(const QDBusObjectPath &device);
    Bluetooth *m_owner;
};
