#include "Bluetooth.h"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QSettings>

namespace {
const QString kBluez = QStringLiteral("org.bluez");
const QString kAdapter = QStringLiteral("org.bluez.Adapter1");
const QString kDevice = QStringLiteral("org.bluez.Device1");
const QString kBattery = QStringLiteral("org.bluez.Battery1");
const QString kManager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kAgentPath = QStringLiteral("/reely/bluetooth");
constexpr int kPairMs = 60000;

QDBusConnection bus()
{
    return qEnvironmentVariable("REEL_BLUEZ_BUS") == QLatin1String("session") ? QDBusConnection::sessionBus()
                                                                              : QDBusConnection::systemBus();
}

// The kernel sees Bluetooth, whether or not BlueZ could start it.
bool kernelHasIt()
{
    const QString sys = qEnvironmentVariable("REEL_SYS", QStringLiteral("/sys"));
    return !QDir(sys + QStringLiteral("/class/bluetooth")).entryList({QStringLiteral("hci*")}, QDir::Dirs | QDir::System).isEmpty();
}

// "controller", "keyboard", "remote" or "mouse"; "" for what reely can't be
// controlled with (headphones, phones...).
QString kindOf(const QVariantMap &d)
{
    const QString icon = d.value(QStringLiteral("Icon")).toString();
    const QStringList uuids = d.value(QStringLiteral("UUIDs")).toStringList();
    if (icon == QLatin1String("input-gaming"))
        return QStringLiteral("controller");
    if (icon == QLatin1String("input-keyboard"))
        return QStringLiteral("keyboard");
    if (icon == QLatin1String("input-mouse") || icon == QLatin1String("input-tablet"))
        return QStringLiteral("mouse");
    // Human interface device, classic and low energy: a remote mostly.
    const bool hid = uuids.contains(QStringLiteral("00001124-0000-1000-8000-00805f9b34fb"))
        || uuids.contains(QStringLiteral("00001812-0000-1000-8000-00805f9b34fb"));
    return hid && !icon.startsWith(QLatin1String("audio")) && icon != QLatin1String("phone")
            && icon != QLatin1String("computer") ? QStringLiteral("remote") : QString();
}
} // namespace

Bluetooth::Bluetooth(QObject *parent)
    : QObject(parent)
    , m_bus(bus())
    , m_agent(new BluetoothAgent(this))
{
    qDBusRegisterMetaType<BluezInterfaces>();
    qDBusRegisterMetaType<BluezObjects>();
    QSettings s;
    m_wanted = s.value(QStringLiteral("bluetooth/on"), true).toBool();
    m_wake = s.value(QStringLiteral("bluetooth/wake"), true).toBool();
    m_againTimer.setSingleShot(true);
    m_againTimer.setInterval(25000);
    connect(&m_againTimer, &QTimer::timeout, this, [this] { giveUp({}); });
    m_phase.setSingleShot(true);
    connect(&m_phase, &QTimer::timeout, this, &Bluetooth::nextPhase);
    if (!m_bus.isConnected())
        return;

    m_bus.registerObject(kAgentPath, m_agent, QDBusConnection::ExportScriptableSlots);
    m_bus.connect(kBluez, QStringLiteral("/"), kManager, QStringLiteral("InterfacesAdded"), this, SLOT(added(QDBusMessage)));
    m_bus.connect(kBluez, QStringLiteral("/"), kManager, QStringLiteral("InterfacesRemoved"), this, SLOT(removed(QDBusMessage)));
    m_bus.connect(kBluez, QString(), kProperties, QStringLiteral("PropertiesChanged"), this, SLOT(altered(QDBusMessage)));
    auto *watcher = new QDBusServiceWatcher(kBluez, m_bus,
        QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Bluetooth::start);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &Bluetooth::gone);
    // Asking starts BlueZ when it isn't running; without any Bluetooth in the
    // box it can't, so then wait for a dongle (udev starts BlueZ for it).
    if (kernelHasIt())
        load();
    // A dongle that's there while BlueZ stays away (no firmware for it) says
    // nothing by itself.
    m_check.setInterval(5000);
    connect(&m_check, &QTimer::timeout, this, [this, was = QString()]() mutable {
        if (const QString now = state(); now != was) {
            was = now;
            emit changed();
        }
    });
    m_check.start();
}

Bluetooth::~Bluetooth()
{
    if (m_looking && m_bus.isConnected())
        discover(false);
}

void Bluetooth::call(const QString &path, const QString &interface, const QString &method, const QVariantList &args,
                     Reply reply, int timeout)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kBluez, path, interface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, timeout), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, reply = std::move(reply), method] {
        w->deleteLater();
        const QDBusError e = w->error();
        if (e.isValid()) {
            qInfo("reely: bluetooth: %s: %s (%s)", qPrintable(method), qPrintable(e.message()), qPrintable(e.name()));
            m_lastError = method + QStringLiteral(": ") + e.message();
        }
        if (reply)
            reply(e.isValid() ? (e.name().isEmpty() ? QStringLiteral("error") : e.name()) : QString(), e.message());
    });
}

void Bluetooth::set(const QString &path, const QString &interface, const QString &name, const QVariant &value, Reply reply)
{
    call(path, kProperties, QStringLiteral("Set"),
         {interface, name, QVariant::fromValue(QDBusVariant(value))}, std::move(reply));
}

// ---------------------------------------------------------------- what there is
void Bluetooth::start()
{
    if (!m_here)
        load();
}

void Bluetooth::load()
{
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(
        QDBusMessage::createMethodCall(kBluez, QStringLiteral("/"), kManager, QStringLiteral("GetManagedObjects")), 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<BluezObjects> r = *w;
        if (r.isError()) {
            qInfo("reely: bluetooth: %s", qPrintable(r.error().message()));
            emit changed();
            return;
        }
        if (m_here)
            return;
        m_here = true;
        m_objects = r.value();
        call(QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.AgentManager1"), QStringLiteral("RegisterAgent"),
             {QVariant::fromValue(QDBusObjectPath(kAgentPath)), QStringLiteral("KeyboardDisplay")}, [this](const QString &error, const QString &) {
                 if (error.isEmpty())
                     call(QStringLiteral("/org/bluez"), QStringLiteral("org.bluez.AgentManager1"),
                          QStringLiteral("RequestDefaultAgent"), {QVariant::fromValue(QDBusObjectPath(kAgentPath))});
             });
        qInfo("reely: bluetooth: %s", adapter().isEmpty() ? "no adapter" : "here");
        if (!adapter().isEmpty())
            power(m_wanted);
        emit changed();
    });
}

void Bluetooth::gone()
{
    m_here = m_looking = false;
    m_objects.clear();
    m_againTimer.stop();
    m_again.clear();
    m_pairing.clear();
    m_code.clear();
    emit changed();
}

void Bluetooth::added(const QDBusMessage &message)
{
    if (!m_here || message.arguments().size() < 2)
        return;
    const auto path = message.arguments().at(0).value<QDBusObjectPath>();
    const auto interfaces = qdbus_cast<BluezInterfaces>(message.arguments().at(1));
    BluezInterfaces &have = m_objects[path];
    for (auto it = interfaces.cbegin(); it != interfaces.cend(); ++it)
        have.insert(it.key(), it.value());
    if (interfaces.contains(kAdapter)) {                // a dongle that was plugged in
        m_stuck = m_askedUnblock = false;
        power(m_wanted);
    }
    if (!m_again.isEmpty() && interfaces.value(kDevice).value(QStringLiteral("Address")).toString() == m_again) {
        m_again.clear();
        m_againTimer.stop();
        m_pairing.clear();
        pair(path.path());
    }
    hear(path.path());
    emit changed();
}

void Bluetooth::removed(const QDBusMessage &message)
{
    if (message.arguments().size() < 2)
        return;
    const auto path = message.arguments().at(0).value<QDBusObjectPath>();
    const auto it = m_objects.find(path);
    if (it == m_objects.end())
        return;
    for (const QString &interface : message.arguments().at(1).toStringList())
        it->remove(interface);
    if (it->isEmpty())
        m_objects.erase(it);
    if (adapter().isEmpty())
        m_looking = false;
    emit changed();
}

void Bluetooth::altered(const QDBusMessage &message)
{
    const auto it = m_objects.find(QDBusObjectPath(message.path()));
    if (it == m_objects.end() || message.arguments().size() < 3)
        return;
    QVariantMap &have = (*it)[message.arguments().at(0).toString()];
    const QVariantMap now = qdbus_cast<QVariantMap>(message.arguments().at(1));
    for (auto p = now.cbegin(); p != now.cend(); ++p)
        have.insert(p.key(), p.value());
    for (const QString &name : message.arguments().at(2).toStringList())
        have.remove(name);
    if (now.value(QStringLiteral("Powered")).toBool())
        m_stuck = false;
    const int before = nearby();
    hear(message.path());
    // Only how strong the signal is: nothing on the screen changes.
    if (nearby() == before && now.size() == 1 && now.contains(QStringLiteral("RSSI")) && !isPaired(message.path()))
        return;
    emit changed();
}

// The first that's on, else the first.
QString Bluetooth::adapter() const
{
    QString first;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (!it->contains(kAdapter))
            continue;
        if (it->value(kAdapter).value(QStringLiteral("Powered")).toBool())
            return it.key().path();
        if (first.isEmpty())
            first = it.key().path();
    }
    return first;
}

QVariantMap Bluetooth::device(const QString &path) const
{
    return path.isEmpty() ? QVariantMap() : m_objects.value(QDBusObjectPath(path)).value(kDevice);
}

QString Bluetooth::state() const
{
    const QString a = adapter();
    if (a.isEmpty())
        return kernelHasIt() ? QStringLiteral("stuck") : QStringLiteral("none");
    if (m_objects.value(QDBusObjectPath(a)).value(kAdapter).value(QStringLiteral("Powered")).toBool())
        return QStringLiteral("on");
    return m_stuck ? QStringLiteral("stuck") : QStringLiteral("off");
}

QVariantMap Bluetooth::row(const QString &path) const
{
    const QVariantMap d = device(path);
    const QString kind = kindOf(d);
    // The name comes seconds after the device. Until then BlueZ gives the
    // address, which says nothing.
    QString name = d.value(QStringLiteral("Name")).toString().isEmpty() ? QString()
        : d.value(QStringLiteral("Alias"), d.value(QStringLiteral("Name"))).toString().simplified().left(60);
    if (name.isEmpty())
        name = kind == QLatin1String("controller") ? tr("Game controller") : kind == QLatin1String("keyboard") ? tr("Keyboard")
             : kind == QLatin1String("mouse") ? tr("Mouse") : tr("Remote");
    QVariantMap out{{"path", path}, {"kind", kind}, {"connected", d.value(QStringLiteral("Connected")).toBool()}, {"name", name}};
    out.insert(QStringLiteral("battery"),
               m_objects.value(QDBusObjectPath(path)).value(kBattery).value(QStringLiteral("Percentage"), -1).toInt());
    return out;
}

QVariantList Bluetooth::paired() const
{
    QVariantList out;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it)
        if (const QVariantMap d = it->value(kDevice); d.value(QStringLiteral("Paired")).toBool() && !kindOf(d).isEmpty())
            out << row(it.key().path());
    return out;
}

QVariantList Bluetooth::found() const
{
    QVariantList out;
    if (!m_looking && m_pairing.isEmpty())
        return out;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        const QVariantMap d = it->value(kDevice);
        if (kindOf(d).isEmpty())
            continue;
        const QString path = it.key().path();
        // One that's paired is only found when it's in pairing mode: it has
        // been on something else since.
        const bool again = d.contains(QStringLiteral("RSSI")) && !d.value(QStringLiteral("Connected")).toBool();
        if (path == m_pairing || !d.value(QStringLiteral("Paired")).toBool() || again)
            out << row(path);
    }
    return out;
}

bool Bluetooth::canWake() const { return m_wake && state() == QLatin1String("on") && !paired().isEmpty(); }

// ---------------------------------------------------------------- on and off
void Bluetooth::power(bool on)
{
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (!it->contains(kAdapter) || it->value(kAdapter).value(QStringLiteral("Powered")).toBool() == on)
            continue;
        set(it.key().path(), kAdapter, QStringLiteral("Powered"), on, [this, on](const QString &error, const QString &) {
            if (error.isEmpty() || !on)
                return;
            if (m_unblock && !m_askedUnblock) {
                m_askedUnblock = true;
                m_unblock();
                return;
            }
            m_stuck = true;
            emit changed();
        });
    }
}

void Bluetooth::unblocked()
{
    // BlueZ needs a moment to notice.
    QTimer::singleShot(1000, this, [this] { power(m_wanted); });
}

void Bluetooth::setOn(bool on)
{
    m_wanted = on;
    m_stuck = m_askedUnblock = false;
    QSettings().setValue(QStringLiteral("bluetooth/on"), on);
    if (!on)
        stopLooking();
    power(on);
    emit changed();
}

void Bluetooth::setWake(bool wake)
{
    m_wake = wake;
    QSettings().setValue(QStringLiteral("bluetooth/wake"), wake);
    emit changed();
}

// ---------------------------------------------------------------- pairing
void Bluetooth::discover(bool on)
{
    const QString a = adapter();
    if (a.isEmpty())
        return;
    call(a, kAdapter, on ? QStringLiteral("StartDiscovery") : QStringLiteral("StopDiscovery"), {},
         [this, on](const QString &error, const QString &) {
             if (on && !error.isEmpty() && !error.endsWith(QLatin1String("InProgress"))) {
                 m_looking = false;
                 emit changed();
             }
         });
}

// Looking for both kinds at once takes turns by the second, with pauses, and
// then easily misses a controller. So: mostly classic (controllers, most
// keyboards), and in between low energy (most remotes).
void Bluetooth::nextPhase()
{
    const QString a = adapter();
    if (!m_looking || a.isEmpty())
        return;
    m_classic = !m_classic;
    const QVariantMap filter{{"Transport", m_classic ? QStringLiteral("bredr") : QStringLiteral("le")}};
    call(a, kAdapter, QStringLiteral("SetDiscoveryFilter"), {filter});
    m_phase.start(m_classic ? m_classicMs : m_lowMs);
}

// Something answered while looking. A controller in pairing mode is there for
// one reason, and not for long: it's paired right away.
void Bluetooth::hear(const QString &path)
{
    const QVariantMap d = device(path);
    if (!m_looking || !d.contains(QStringLiteral("RSSI")))
        return;
    if (const QString address = d.value(QStringLiteral("Address")).toString(); !m_heard.contains(address)) {
        m_heard.insert(address);
        qInfo("reely: bluetooth: heard \"%s\" (%s, class %06x)", qPrintable(d.value(QStringLiteral("Name")).toString()),
              qPrintable(d.value(QStringLiteral("Icon"), QStringLiteral("unknown")).toString()), d.value(QStringLiteral("Class")).toUInt());
    }
    if (kindOf(d) != QLatin1String("controller") || !m_pairing.isEmpty() || d.value(QStringLiteral("Connected")).toBool() || m_tried.value(path) >= 2)
        return;
    ++m_tried[path];
    QTimer::singleShot(0, this, [this, path] { pair(path); });
}

void Bluetooth::look()
{
    if (m_looking || state() != QLatin1String("on"))
        return;
    m_looking = true;
    m_classic = false;
    nextPhase();                                 // the filter first, and then the looking
    discover(true);
    emit changed();
}

void Bluetooth::stopLooking()
{
    if (!m_pairing.isEmpty() && !isPaired(m_pairing))
        call(m_pairing, kDevice, QStringLiteral("CancelPairing"), {});
    m_again.clear();
    m_againTimer.stop();
    m_pairing.clear();
    m_code.clear();
    m_heard.clear();
    m_tried.clear();
    if (m_looking) {
        m_looking = false;
        discover(false);
    }
    emit changed();
}

void Bluetooth::pair(const QString &path)
{
    if (!m_pairing.isEmpty() || device(path).isEmpty())
        return;
    m_pairing = path;
    m_code.clear();
    if (isPaired(path)) {
        m_again = device(path).value(QStringLiteral("Address")).toString();
        m_againTimer.start();
        const QString a = device(path).value(QStringLiteral("Adapter")).value<QDBusObjectPath>().path();
        call(a, kAdapter, QStringLiteral("RemoveDevice"), {QVariant::fromValue(QDBusObjectPath(path))},
             [this](const QString &error, const QString &) {
                 if (!error.isEmpty())
                     giveUp(error);
             });
        emit changed();
        return;
    }
    emit changed();
    // Looking and connecting at the same time gets in each other's way: it has
    // to have stopped first.
    if (!m_looking) {
        startPairing(path);
        return;
    }
    m_looking = false;
    call(adapter(), kAdapter, QStringLiteral("StopDiscovery"), {}, [this, path](const QString &, const QString &) {
        if (m_pairing == path)
            startPairing(path);
    });
}

void Bluetooth::startPairing(const QString &path)
{
    qInfo("reely: bluetooth: pairing with %s", qPrintable(row(path).value(QStringLiteral("name")).toString()));
    call(path, kDevice, QStringLiteral("Pair"), {}, [this, path](const QString &error, const QString &) {
        if (m_pairing != path)
            return;                       // stopped meanwhile
        if (!error.isEmpty() && !error.endsWith(QLatin1String("AlreadyExists"))) {
            giveUp(error);
            return;
        }
        m_code.clear();
        trust(path);
        finish(path, 2);
    }, kPairMs);
}

// It may connect by itself from now on, and wake the box (a mouse may not).
void Bluetooth::trust(const QString &path)
{
    set(path, kDevice, QStringLiteral("Trusted"), true);
    if (device(path).contains(QStringLiteral("WakeAllowed")))
        set(path, kDevice, QStringLiteral("WakeAllowed"), kindOf(device(path)) != QLatin1String("mouse"));
}

void Bluetooth::finish(const QString &path, int tries)
{
    call(path, kDevice, QStringLiteral("Connect"), {}, [this, path, tries](const QString &error, const QString &) {
        if (m_pairing != path)
            return;
        const bool connected = error.isEmpty() || error.endsWith(QLatin1String("AlreadyConnected"));
        if (!connected && tries > 1) {
            QTimer::singleShot(1500, this, [this, path, tries] {
                if (m_pairing == path)
                    finish(path, tries - 1);
            });
            return;
        }
        const QString name = row(path).value(QStringLiteral("name")).toString();
        m_pairing.clear();
        emit changed();
        emit done(name, connected);
    });
}

void Bluetooth::giveUp(const QString &error)
{
    m_again.clear();
    m_againTimer.stop();
    m_pairing.clear();
    m_code.clear();
    look();
    emit changed();
    if (!error.endsWith(QLatin1String("AuthenticationCanceled")))
        emit failed(tr("Pairing didn't work. Put the device in pairing mode again, and then try once more."));
}

void Bluetooth::connectTo(const QString &path)
{
    call(path, kDevice, QStringLiteral("Connect"), {}, [this](const QString &error, const QString &) {
        if (!error.isEmpty() && !error.endsWith(QLatin1String("AlreadyConnected")))
            emit failed(tr("It doesn't answer. Switch it on, and it connects by itself."));
    });
}

// ---------------------------------------------------------------- what's going on
void Bluetooth::report()
{
    const QVariantMap a = m_objects.value(QDBusObjectPath(adapter())).value(kAdapter);
    const auto yes = [](const QVariant &v) { return v.toBool() ? QStringLiteral("yes") : QStringLiteral("no"); };
    QStringList out{QStringLiteral("BlueZ: %1 · adapter: %2 · on: %3 · looking: %4").arg(m_here ? QStringLiteral("runs") : QStringLiteral("doesn't run"),
        a.isEmpty() ? QStringLiteral("none") : adapter().section(QLatin1Char('/'), -1), yes(a.value(QStringLiteral("Powered"))), yes(a.value(QStringLiteral("Discovering"))))};
    QStringList heard;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it)
        if (const QVariantMap d = it->value(kDevice); !d.isEmpty())
            heard << d.value(QStringLiteral("Icon"), QStringLiteral("unknown kind")).toString()
                       + (d.value(QStringLiteral("Paired")).toBool() ? QStringLiteral(" (paired)") : QString());
    out << QStringLiteral("Devices: %1%2").arg(heard.size()).arg(heard.isEmpty() ? QString() : QStringLiteral(": ") + heard.mid(0, 12).join(QStringLiteral(", ")));
    if (!m_lastError.isEmpty())
        out << QStringLiteral("Last refusal: ") + m_lastError.left(160);
    if (!m_kernel) {
        emit reported(out.join(QLatin1Char('\n')));
        return;
    }
    m_kernel([this, out](const QString &kernel) { emit reported((out + QStringList{kernel}).join(QLatin1Char('\n')).trimmed()); });
}

void Bluetooth::disconnectFrom(const QString &path) { call(path, kDevice, QStringLiteral("Disconnect"), {}); }

void Bluetooth::forget(const QString &path)
{
    const QString a = device(path).value(QStringLiteral("Adapter")).value<QDBusObjectPath>().path();
    if (!a.isEmpty())
        call(a, kAdapter, QStringLiteral("RemoveDevice"), {QVariant::fromValue(QDBusObjectPath(path))});
}

// ---------------------------------------------------------------- BlueZ's questions
bool BluetoothAgent::chosen(const QDBusObjectPath &device)
{
    if (!m_owner->m_pairing.isEmpty() && device.path() == m_owner->m_pairing)
        return true;
    sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("Not chosen on the TV"));
    return false;
}

void BluetoothAgent::Cancel()
{
    m_owner->m_code.clear();
    emit m_owner->changed();
}

QString BluetoothAgent::RequestPinCode(const QDBusObjectPath &device)
{
    return chosen(device) ? QStringLiteral("0000") : QString();
}

uint BluetoothAgent::RequestPasskey(const QDBusObjectPath &device)
{
    chosen(device);
    return 0;
}

void BluetoothAgent::DisplayPinCode(const QDBusObjectPath &device, const QString &code)
{
    if (!chosen(device))
        return;
    m_owner->m_code = code;
    emit m_owner->changed();
}

void BluetoothAgent::DisplayPasskey(const QDBusObjectPath &device, uint code, ushort)
{
    if (!chosen(device))
        return;
    m_owner->m_code = QStringLiteral("%1").arg(code, 6, 10, QLatin1Char('0'));
    emit m_owner->changed();
}

void BluetoothAgent::RequestConfirmation(const QDBusObjectPath &device, uint) { chosen(device); }
void BluetoothAgent::RequestAuthorization(const QDBusObjectPath &device) { chosen(device); }

void BluetoothAgent::AuthorizeService(const QDBusObjectPath &device, const QString &)
{
    if (!m_owner->isPaired(device.path()))
        chosen(device);
}
