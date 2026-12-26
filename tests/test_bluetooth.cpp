#include "fake_bluez.h"
#include "core/Prefs.h"
#include "input/Bluetooth.h"
#include <QDir>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

class TestBluetooth : public QObject
{
    Q_OBJECT
    QTemporaryDir m_sys;
    static QStringList names(const QVariantList &rows)
    {
        QStringList out;
        for (const QVariant &r : rows) out << r.toMap().value("name").toString();
        return out;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("reelytest-bt");
        QCoreApplication::setApplicationName("reelytest-bt");
        qputenv("REEL_BLUEZ_BUS", "session");
        qputenv("REEL_SYS", m_sys.path().toUtf8());
        if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus (dbus-run-session)");
    }
    void init() { QSettings().clear(); QDir(m_sys.path() + "/class").removeRecursively(); }

    void pairing()
    {
        FakeBluez bluez;
        QDir().mkpath(m_sys.path() + "/class/bluetooth/hci0");
        Bluetooth b;
        QTRY_COMPARE(b.state(), QStringLiteral("on"));            // switched on by itself
        QVERIFY(!b.canWake());                                    // nothing to wake it with yet
        QSignalSpy done(&b, &Bluetooth::done), failed(&b, &Bluetooth::failed);
        b.look();
        QTRY_COMPARE(names(b.found()), (QStringList{"DualSense Wireless Controller", "Living room keyboard"}));   // no headphones
        // Somebody else's device that asks for a yes doesn't get one.
        bluez.calls.clear();
        QDBusMessage ask = QDBusMessage::createMethodCall(bluez.m_agent, bluez.m_agentPath, "org.bluez.Agent1", "RequestAuthorization");
        ask << QVariant::fromValue(QDBusObjectPath(bluez.keys));
        QDBusPendingCall stranger = bluez.m_bus.asyncCall(ask);
        QDBusPendingCallWatcher w(stranger);
        QTRY_VERIFY(w.isFinished());
        QVERIFY(w.isError());

        b.pair(bluez.pad);
        QCOMPARE(b.pairing(), bluez.pad);
        QTRY_COMPARE(done.count(), 1);
        QCOMPARE(done.at(0), (QVariantList{"DualSense Wireless Controller", true}));
        QVERIFY(bluez.value(bluez.pad, "Trusted").toBool() && bluez.value(bluez.pad, "WakeAllowed").toBool());
        QTRY_COMPARE(b.paired().size(), 1);
        QTRY_COMPARE(b.paired().first().toMap().value("battery").toInt(), 80);
        QCOMPARE(b.paired().first().toMap().value("kind").toString(), QStringLiteral("controller"));
        QVERIFY(b.canWake());
        b.setWake(false);
        QVERIFY(!b.canWake());

        // A keyboard: the code to type is shown while it pairs.
        b.look();
        QTRY_COMPARE(names(b.found()), QStringList{"Living room keyboard"});
        b.pair(bluez.keys);
        QTRY_COMPARE(b.code(), QStringLiteral("004711"));
        QTRY_COMPARE(done.count(), 2);
        QVERIFY(b.code().isEmpty());
        QCOMPARE(failed.count(), 0);

        b.forget(bluez.keys);
        QTRY_COMPARE(b.paired().size(), 1);
    }

    // It was on a console since: in pairing mode again, and choosing it lets
    // go of the old pairing first.
    void again()
    {
        FakeBluez bluez;
        bluez.show(bluez.pad);
        bluez.change(bluez.pad, "org.bluez.Device1", {{"Paired", true}}, {"RSSI"});
        QDir().mkpath(m_sys.path() + "/class/bluetooth/hci0");
        Bluetooth b;
        QTRY_COMPARE(b.state(), QStringLiteral("on"));
        QCOMPARE(b.paired().size(), 1);
        QSignalSpy done(&b, &Bluetooth::done);
        b.look();
        QTRY_VERIFY(names(b.found()).contains("DualSense Wireless Controller"));
        b.pair(bluez.pad);
        QTRY_COMPARE(done.count(), 1);
        QVERIFY(bluez.calls.indexOf("RemoveDevice") < bluez.calls.indexOf("Pair"));
        QCOMPARE(b.paired().size(), 1);
    }

    void refused()
    {
        FakeBluez bluez;
        bluez.refuse = true;
        QDir().mkpath(m_sys.path() + "/class/bluetooth/hci0");
        Bluetooth b;
        QTRY_COMPARE(b.state(), QStringLiteral("on"));
        QSignalSpy failed(&b, &Bluetooth::failed);
        b.look();
        QTRY_VERIFY(!b.found().isEmpty());
        b.pair(bluez.pad);
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(b.pairing().isEmpty() && b.looking());            // on to the next try
    }

    void dongle()
    {
        Bluetooth b;                                              // no BlueZ, no Bluetooth
        QCOMPARE(b.state(), QStringLiteral("none"));
        QDir().mkpath(m_sys.path() + "/class/bluetooth/hci0");
        QCOMPARE(b.state(), QStringLiteral("stuck"));
        FakeBluez bluez(false);                                   // started for the dongle, which comes after it
        QTRY_VERIFY(bluez.calls.contains("GetManagedObjects"));
        QTest::qWait(100);
        bluez.plugIn();
        QTRY_COMPARE(b.state(), QStringLiteral("on"));
        b.setOn(false);
        QTRY_COMPARE(b.state(), QStringLiteral("off"));
        QDir(m_sys.path() + "/class").removeRecursively();
        bluez.pullOut();
        QTRY_COMPARE(b.state(), QStringLiteral("none"));
        bluez.plugIn();                                           // off stays off
        QTRY_COMPARE(b.state(), QStringLiteral("off"));
        QTest::qWait(100);
        QCOMPARE(b.state(), QStringLiteral("off"));
    }

    void blocked()
    {
        FakeBluez bluez;
        bluez.blocked = true;
        QDir().mkpath(m_sys.path() + "/class/bluetooth/hci0");
        Bluetooth b;
        int asked = 0;
        b.setUnblock([&] { ++asked; bluez.blocked = false; b.unblocked(); });
        QTRY_COMPARE(b.state(), QStringLiteral("on"));
        QCOMPARE(asked, 1);
        // One that can't be lifted is said, and isn't tried forever.
        bluez.blocked = true;
        b.setUnblock([&] { ++asked; b.unblocked(); });
        b.setOn(false);
        QTRY_COMPARE(b.state(), QStringLiteral("off"));
        b.setOn(true);
        QTRY_COMPARE(b.state(), QStringLiteral("stuck"));
        QCOMPARE(asked, 2);
    }

    void prefs()
    {
        Prefs p;
        QSignalSpy changed(&p, &Prefs::changed);
        QCOMPARE(p.value("screensaver/minutes").toInt(), 5);
        QVERIFY(p.value("display/intro").toBool());
        QVERIFY(p.set("audio/delayMs", 120.0));                   // numbers come from QML like this
        QCOMPARE(QSettings().value("audio/delayMs").toInt(), 120);
        QVERIFY(!p.set("audio/delayMs", 9000) && !p.set("web/password", "x") && !p.value("web/password").isValid());
        QCOMPARE(changed.count(), 1);
        QSettings().setValue("audio/passthrough", QStringList{"ac3", "eac3"});     // unquoted in reely.conf
        QCOMPARE(p.value("audio/passthrough").toString(), QStringLiteral("ac3,eac3"));
    }
};

QTEST_GUILESS_MAIN(TestBluetooth)
#include "test_bluetooth.moc"
