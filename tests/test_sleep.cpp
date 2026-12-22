// SleepBlocker against a stand-in desktop portal on a private session bus
// (run under dbus-run-session; skipped where there's no session bus).
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include "core/SleepBlocker.h"

class FakeRequest : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Request")
public:
    int closed = 0;
public slots:
    void Close() { ++closed; }
};

class FakePortal : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Inhibit")
public:
    int calls = 0;
    uint lastFlags = 0;
    QString lastReason;
    FakeRequest request;
public slots:
    QDBusObjectPath Inhibit(const QString &window, uint flags, const QVariantMap &options)
    {
        Q_UNUSED(window)
        ++calls;
        lastFlags = flags;
        lastReason = options.value("reason").toString();
        return QDBusObjectPath("/org/freedesktop/portal/desktop/request/1/t" + QString::number(calls));
    }
};

class TestSleep : public QObject
{
    Q_OBJECT

    FakePortal m_portal;
    QDBusConnection m_bus{QString()};

private slots:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected())
            QSKIP("no session bus here (run under dbus-run-session)");
        // The fake lives on a connection of its own, like a real portal.
        m_bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "fake-portal");
        QVERIFY(m_bus.registerService("org.freedesktop.portal.Desktop"));
        QVERIFY(m_bus.registerObject("/org/freedesktop/portal/desktop", &m_portal, QDBusConnection::ExportAllSlots));
        for (int i = 1; i <= 9; ++i)
            m_bus.registerObject("/org/freedesktop/portal/desktop/request/1/t" + QString::number(i),
                                 &m_portal.request, QDBusConnection::ExportAllSlots);
    }

    void awakeWhilePlayingOnly()
    {
        SleepBlocker *b = SleepBlocker::instance();
        QObject film, highlight;
        b->hold(&film, true);
        QTRY_COMPARE(b->method(), QStringLiteral("portal"));
        QCOMPARE(m_portal.calls, 1);
        QCOMPARE(m_portal.lastFlags, 4u | 8u);           // suspend and idle
        QCOMPARE(m_portal.lastReason, QStringLiteral("Playing a video"));

        // A second player doesn't ask again; the last one to stop lets go.
        b->hold(&highlight, true);
        b->hold(&film, false);
        QTest::qWait(100);
        QCOMPARE(m_portal.calls, 1);
        QCOMPARE(b->method(), QStringLiteral("portal"));
        b->hold(&highlight, false);
        QCOMPARE(b->method(), QString());
        QTRY_COMPARE(m_portal.request.closed, 1);
    }

    void pausedBeforeTheAnswerLetsGoToo()
    {
        SleepBlocker *b = SleepBlocker::instance();
        QObject film;
        const int closedBefore = m_portal.request.closed;
        b->hold(&film, true);
        b->hold(&film, false);              // paused at once, before the portal answered
        QTRY_COMPARE(m_portal.request.closed, closedBefore + 1);
        QCOMPARE(b->method(), QString());
    }

    void sameHolderTwiceIsOneHold()
    {
        SleepBlocker *b = SleepBlocker::instance();
        QObject film;
        const int callsBefore = m_portal.calls;
        b->hold(&film, true);
        b->hold(&film, true);
        QTRY_COMPARE(b->method(), QStringLiteral("portal"));
        QCOMPARE(m_portal.calls, callsBefore + 1);
        b->hold(&film, false);
        QCOMPARE(b->method(), QString());
    }

    void withoutAPortalNothingBreaks()
    {
        m_bus.unregisterService("org.freedesktop.portal.Desktop");
        SleepBlocker *b = SleepBlocker::instance();
        QObject film;
        b->hold(&film, true);
        // Falls back to logind on the system bus; in a test there usually
        // is none, so nothing is held, and nothing crashes or hangs.
        QTest::qWait(500);
        QVERIFY(b->method() != QStringLiteral("portal"));
        b->hold(&film, false);
        QCOMPARE(b->method(), QString());
    }
};

QTEST_GUILESS_MAIN(TestSleep)
#include "test_sleep.moc"
