#pragma once
// A stand-in for BlueZ (Bluetooth) on the session bus: a dongle, a PS5
// controller and a keyboard in pairing mode, and headphones that reely
// should leave alone. For test_bluetooth, and fake_bluez for a TV on a desk.
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QMap>
#include <QStringList>
#include <QTimer>

using FakeInterfaces = QMap<QString, QVariantMap>;
using FakeObjects = QMap<QDBusObjectPath, FakeInterfaces>;

class FakeBluez : public QDBusVirtualObject
{
    Q_OBJECT
public:
    const QString adapter = QStringLiteral("/org/bluez/hci0"), pad = adapter + "/dev_AA_00_00_00_00_01",
                  keys = adapter + "/dev_AA_00_00_00_00_02", ears = adapter + "/dev_AA_00_00_00_00_03";
    FakeObjects objects;
    QStringList calls;
    bool blocked = false, refuse = false, nameless = false;
    QStringList transports;
    int delay = 50;

    explicit FakeBluez(bool dongle = true) : m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fakebluez")))
    {
        qDBusRegisterMetaType<FakeInterfaces>();
        qDBusRegisterMetaType<FakeObjects>();
        if (dongle)
            objects.insert(QDBusObjectPath(adapter), adapterData());
        m_bus.registerVirtualObject(QStringLiteral("/"), this, QDBusConnection::SubPath);
        m_bus.registerService(QStringLiteral("org.bluez"));
    }
    ~FakeBluez() override
    {
        m_bus.unregisterService(QStringLiteral("org.bluez"));
        m_bus.unregisterObject(QStringLiteral("/"));
    }
    void plugIn() { add(adapter, adapterData()); }
    void pullOut()
    {
        for (const QString &p : {pad, keys, ears}) drop(p);
        drop(adapter);
    }
    void change(const QString &path, const QString &interface, const QVariantMap &now, const QStringList &without = {})
    {
        QVariantMap &have = objects[QDBusObjectPath(path)][interface];
        for (auto it = now.cbegin(); it != now.cend(); ++it) have.insert(it.key(), it.value());
        for (const QString &w : without) have.remove(w);
        QDBusMessage m = QDBusMessage::createSignal(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        m << interface << now << without;
        m_bus.send(m);
    }
    QVariant value(const QString &path, const QString &name) const { return objects.value(QDBusObjectPath(path)).value(dev).value(name); }
    void show(const QString &path)
    {
        if (objects.contains(QDBusObjectPath(path))) {
            change(path, dev, {{"RSSI", QVariant::fromValue(short(-50))}});
            return;
        }
        QVariantMap d{{"Address", path.right(17).replace('_', ':')}, {"Adapter", QVariant::fromValue(QDBusObjectPath(adapter))},
                      {"Paired", false}, {"Connected", false}, {"Trusted", false}, {"WakeAllowed", false}, {"RSSI", QVariant::fromValue(short(-50))}};
        const QString name = path == pad ? QStringLiteral("DualSense Wireless Controller") : path == keys ? QStringLiteral("Living room keyboard") : QStringLiteral("Some headphones");
        if (!nameless) d.insert(QStringLiteral("Name"), name);
        d.insert(QStringLiteral("Alias"), nameless ? path.right(17).replace('_', '-') : name);
        d.insert(QStringLiteral("Icon"), path == pad ? QStringLiteral("input-gaming") : path == keys ? QStringLiteral("input-keyboard") : QStringLiteral("audio-headset"));
        d.insert(QStringLiteral("UUIDs"), QStringList{path == ears ? QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb") : QStringLiteral("00001124-0000-1000-8000-00805f9b34fb")});
        add(path, {{dev, d}});
    }

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        const QString what = m.member(), path = m.path();
        calls << what;
        const auto ok = [&] { c.send(m.createReply()); return true; };
        if (what == QLatin1String("GetManagedObjects")) return c.send(m.createReply(QVariant::fromValue(objects)));
        if (what == QLatin1String("RegisterAgent")) { m_agent = m.service(); m_agentPath = m.arguments().at(0).value<QDBusObjectPath>().path(); return ok(); }
        if (what == QLatin1String("Set")) {
            const QString interface = m.arguments().at(0).toString(), name = m.arguments().at(1).toString();
            const QVariant v = m.arguments().at(2).value<QDBusVariant>().variant();
            if (name == QLatin1String("Powered") && v.toBool() && blocked)
                return c.send(m.createErrorReply(QStringLiteral("org.bluez.Error.Blocked"), QStringLiteral("Blocked through rfkill")));
            calls.last() = QStringLiteral("Set ") + name;
            ok();
            change(path, interface, {{name, v}});
            return true;
        }
        if (what == QLatin1String("SetDiscoveryFilter")) { transports << qdbus_cast<QVariantMap>(m.arguments().at(0)).value(QStringLiteral("Transport")).toString(); return ok(); }
        if (what == QLatin1String("StartDiscovery")) {
            for (const QString &p : {ears, pad, keys})
                QTimer::singleShot(delay * (p == ears ? 1 : p == pad ? 2 : 3), this, [this, p] { if (m_visible.contains(p)) show(p); });
            return ok();
        }
        if (what == QLatin1String("Pair")) {
            if (refuse) return c.send(m.createErrorReply(QStringLiteral("org.bluez.Error.AuthenticationFailed"), QStringLiteral("no")));
            m.setDelayedReply(true);
            const QString code = path == keys ? QStringLiteral("DisplayPasskey") : QStringLiteral("RequestAuthorization");
            QDBusMessage ask = QDBusMessage::createMethodCall(m_agent, m_agentPath, QStringLiteral("org.bluez.Agent1"), code);
            ask << QVariant::fromValue(QDBusObjectPath(path));
            if (path == keys) ask << 4711u << QVariant::fromValue(ushort(0));
            auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(ask), this);
            connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, m, c, path] {
                w->deleteLater();
                if (w->isError()) { c.send(m.createErrorReply(QStringLiteral("org.bluez.Error.AuthenticationRejected"), w->error().message())); return; }
                QTimer::singleShot(delay * (path == keys ? 20 : 4), this, [this, m, c, path] {
                    change(path, dev, {{"Paired", true}}, {QStringLiteral("RSSI")});
                    m_visible.removeAll(path);
                    c.send(m.createReply());
                });
            });
            return true;
        }
        if (what == QLatin1String("Connect")) { ok(); change(path, dev, {{"Connected", true}}); if (path == pad) change(path, QStringLiteral("org.bluez.Battery1"), {{"Percentage", QVariant::fromValue(uchar(80))}}); return true; }
        if (what == QLatin1String("Disconnect")) { ok(); change(path, dev, {{"Connected", false}}); return true; }
        if (what == QLatin1String("RemoveDevice")) {
            const QString gone = m.arguments().at(0).value<QDBusObjectPath>().path();
            ok();
            drop(gone);
            if (m_visible.contains(gone)) QTimer::singleShot(delay, this, [this, gone] { show(gone); });
            return true;
        }
        return ok();
    }
    QStringList m_visible{pad, keys, ears};      // in pairing mode
    QString m_agent, m_agentPath;
    QDBusConnection m_bus;

private:
    const QString dev = QStringLiteral("org.bluez.Device1");
    FakeInterfaces adapterData() const { return {{QStringLiteral("org.bluez.Adapter1"), {{"Address", "00:11:22:33:44:55"}, {"Powered", false}}}}; }
    void add(const QString &path, const FakeInterfaces &interfaces)
    {
        objects.insert(QDBusObjectPath(path), interfaces);
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"));
        m << QVariant::fromValue(QDBusObjectPath(path)) << QVariant::fromValue(interfaces);
        m_bus.send(m);
    }
    void drop(const QString &path)
    {
        const auto was = objects.take(QDBusObjectPath(path));
        if (was.isEmpty()) return;
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"));
        m << QVariant::fromValue(QDBusObjectPath(path)) << QStringList(was.keys());
        m_bus.send(m);
    }
};
