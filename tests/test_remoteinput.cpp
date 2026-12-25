// Long-press handling: what QML receives for short and held buttons.
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include "core/AudioLevel.h"
#include "input/Gamepads.h"
#include "input/RemoteControl.h"
#include "input/RemoteInput.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QSettings>
#include <QStandardPaths>
#include <QSignalSpy>
#include <fcntl.h>
#include <linux/input.h>
#include <unistd.h>

namespace {

// A focusable item that records the keys delivered to it.
class KeySink : public QQuickItem
{
public:
    QList<int> keys;
    QString text;   // as reely's own search pages keep it
protected:
    void keyPressEvent(QKeyEvent *e) override
    {
        keys << e->key();
        if (e->key() == Qt::Key_Backspace) text.chop(1);
        else text += e->text();
        e->accept();
    }
    void keyReleaseEvent(QKeyEvent *e) override { e->accept(); }
};

} // namespace

class TestRemoteInput : public QObject
{
    Q_OBJECT

    QQuickWindow *m_window = nullptr;
    KeySink *m_sink = nullptr;

    void press(int key) { QTest::keyPress(m_window, Qt::Key(key)); }
    void release(int key) { QTest::keyRelease(m_window, Qt::Key(key)); }
    // What a held key looks like: the first press, then autorepeat pairs.
    void hold(int key, int ms)
    {
        press(key);
        for (int t = 0; t < ms; t += 40) {
            QTest::qWait(40);
            QKeyEvent r(QEvent::KeyRelease, key, Qt::NoModifier, QString(), true);
            QCoreApplication::sendEvent(m_window, &r);
            QKeyEvent p(QEvent::KeyPress, key, Qt::NoModifier, QString(), true);
            QCoreApplication::sendEvent(m_window, &p);
        }
        release(key);
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);   // AudioLevel saves to a temp reely.conf
        QSettings().clear();
    }

    void init()
    {
        m_window = new QQuickWindow;
        m_sink = new KeySink;
        m_sink->setParentItem(m_window->contentItem());
        m_sink->setFlag(QQuickItem::ItemIsFocusScope);
        m_sink->setFocus(true);
        new RemoteInput(m_window, m_window);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_sink->forceActiveFocus();
        QVERIFY(m_sink->hasActiveFocus());
    }

    void cleanup() { delete m_window; }

    void shortSelectIsEnter()
    {
        press(Qt::Key_Return);
        QVERIFY(m_sink->keys.isEmpty()); // nothing until release
        release(Qt::Key_Return);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_Return});
    }

    void longSelectIsMenu()
    {
        hold(Qt::Key_Return, RemoteInput::kLongPressMs + 200);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_Menu});
    }

    void longBackIsHome()
    {
        hold(Qt::Key_Escape, RemoteInput::kLongPressMs + 200);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_HomePage});
    }

    void longPlayPauseIsStop()
    {
        hold(Qt::Key_Space, RemoteInput::kLongPressMs + 200);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_MediaStop});
    }

    void shortBackStaysBack()
    {
        hold(Qt::Key_Backspace, 100);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_Backspace});
    }

    void arrowsAreImmediateAndRepeat()
    {
        press(Qt::Key_Right);
        QCOMPARE(m_sink->keys, QList<int>{Qt::Key_Right});
        QKeyEvent p(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier, QString(), true);
        QCoreApplication::sendEvent(m_window, &p);
        release(Qt::Key_Right);
        QCOMPARE(m_sink->keys, (QList<int>{Qt::Key_Right, Qt::Key_Right}));
    }

    void kodiKeys()
    {
        press(Qt::Key_C); release(Qt::Key_C);
        press(Qt::Key_X); release(Qt::Key_X);
        QCOMPARE(m_sink->keys, (QList<int>{Qt::Key_Menu, Qt::Key_MediaStop}));
    }

    // ------------------------------------------------------------ the phone remote

    void phoneOkIsEnterAndHoldsAreSeparateKeys()
    {
        RemoteControl remote(m_window);
        QVERIFY(remote.press("ok"));
        QVERIFY(remote.press("back"));
        QVERIFY(remote.press("menu"));
        QVERIFY(remote.press("home"));
        QVERIFY(!remote.press("nope"));
        QCOMPARE(m_sink->keys, (QList<int>{Qt::Key_Return, Qt::Key_Escape, Qt::Key_Menu, Qt::Key_HomePage}));
    }

    void phoneSwipeRepeatsSpacedOut()
    {
        RemoteControl remote(m_window);
        remote.press("down", 4);
        QCOMPARE(m_sink->keys.size(), 1);                 // the first one right away
        QTRY_COMPARE(m_sink->keys.size(), 4);
        QCOMPARE(m_sink->keys, (QList<int>(4, Qt::Key_Down)));
        // At most kMaxRepeat, and another direction drops the rest.
        m_sink->keys.clear();
        remote.press("up", 500);
        remote.press("left", 2);
        QTRY_COMPARE(m_sink->keys.size(), 3);
        QTest::qWait(RemoteControl::kRepeatMs * 4);
        QCOMPARE(m_sink->keys, (QList<int>{Qt::Key_Up, Qt::Key_Left, Qt::Key_Left}));
    }

    void phoneTypesIntoTextFields()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nTextInput { width: 200; height: 40 }", QUrl());
        QScopedPointer<QObject> obj(component.create());
        QVERIFY2(obj, qPrintable(component.errorString()));
        auto *field = qobject_cast<QQuickItem *>(obj.data());
        field->setParentItem(m_window->contentItem());
        field->forceActiveFocus();
        QVERIFY(field->hasActiveFocus());

        RemoteControl remote(m_window);
        remote.type(QStringLiteral("Me@x.nl é1"));
        QCOMPARE(field->property("text").toString(), QStringLiteral("Me@x.nl é1"));
        remote.press("backspace", 1);
        QCOMPARE(field->property("text").toString(), QStringLiteral("Me@x.nl é"));
    }

    // reely's own search pages aren't text fields. Every letter arrives:
    // C, X and the space were taken for a remote's menu, stop and play.
    void phoneTypesIntoSearchPages()
    {
        RemoteControl remote(m_window);
        const QString all = QStringLiteral("the quick brown fox jumps over the lazy dog 0123456789 PCX é-'");
        for (const QChar c : all)
            remote.type(QString(c));
        QCOMPARE(m_sink->text, all);
        QVERIFY(!m_sink->keys.contains(Qt::Key_Menu) && !m_sink->keys.contains(Qt::Key_MediaStop));
        remote.press("backspace", 200);
        QCOMPARE(m_sink->text, QString());
        // A phone keyboard correcting a word: letters off, new ones on.
        remote.type(QStringLiteral("cxocolate"));
        remote.press("backspace", 8);
        remote.type(QStringLiteral("hocolate box"));
        QTest::qWait(RemoteControl::kRepeatMs * 4);
        QCOMPARE(m_sink->text, QStringLiteral("chocolate box"));
    }

    // The same letters from a real keyboard, on a page that takes them;
    // elsewhere C stays the menu button of some remotes.
    void keyboardTypesIntoSearchPages()
    {
        m_sink->setProperty("takesText", true);
        for (const char c : {'x', ' ', 'c'})
            QTest::keyClick(m_window, c);
        QCOMPARE(m_sink->text, QStringLiteral("x c"));
        m_sink->setProperty("takesText", false);
        m_sink->keys.clear();
        QTest::keyClick(m_window, 'c');
        QCOMPARE(m_sink->keys, (QList<int>{Qt::Key_Menu}));
    }

    void volumeKeys()
    {
        AudioLevel *level = AudioLevel::instance();
        level->setVolume(50);
        press(Qt::Key_VolumeUp); release(Qt::Key_VolumeUp);
        QCOMPARE(level->volume(), 55);
        press(Qt::Key_VolumeDown); release(Qt::Key_VolumeDown);
        press(Qt::Key_VolumeDown); release(Qt::Key_VolumeDown);
        QCOMPARE(level->volume(), 45);
        press(Qt::Key_VolumeMute); release(Qt::Key_VolumeMute);
        QVERIFY(level->muted());
        press(Qt::Key_VolumeUp); release(Qt::Key_VolumeUp);
        QVERIFY(!level->muted());
        QVERIFY(m_sink->keys.isEmpty());   // the app never sees them
    }

    // A controller as the remote. The kernel's events come through a pipe.
    void gamepad()
    {
        int ps5[2], pro[2];
        QVERIFY(::pipe2(ps5, O_NONBLOCK) == 0 && ::pipe2(pro, O_NONBLOCK) == 0);
        const auto ev = [](int fd, int type, int code, int value) {
            input_event e = {};
            e.type = quint16(type);
            e.code = quint16(code);
            e.value = value;
            QCOMPARE(::write(fd, &e, sizeof e), ssize_t(sizeof e));
        };
        RemoteInput input(m_window);
        Gamepads pads;
        pads.setWindow(m_window);
        QSignalSpy connected(&pads, &Gamepads::connected), leave(&pads, &Gamepads::leaveGame), gone(&pads, &Gamepads::disconnected);
        QCOMPARE(pads.leaveHint(), QString());
        pads.add("ps5", ps5[0], {"Sony Interactive Entertainment DualSense Wireless Controller", 0x054c, 0, 255});
        QCOMPARE(connected.first().first().toString(), QStringLiteral("PS5 controller"));
        QVERIFY(pads.leaveHint().contains("PS"));
        m_sink->keys.clear();

        // Cross and Circle, and held; the cross; the stick at rest is quiet.
        ev(ps5[1], EV_KEY, BTN_SOUTH, 1); ev(ps5[1], EV_KEY, BTN_SOUTH, 0);
        ev(ps5[1], EV_KEY, BTN_EAST, 1); ev(ps5[1], EV_KEY, BTN_EAST, 0);
        ev(ps5[1], EV_ABS, ABS_X, 128); ev(ps5[1], EV_ABS, ABS_Y, 120);
        ev(ps5[1], EV_ABS, ABS_HAT0X, 1); ev(ps5[1], EV_ABS, ABS_HAT0X, 0);
        ev(ps5[1], EV_ABS, ABS_Y, 0); ev(ps5[1], EV_ABS, ABS_Y, 127);
        QTRY_COMPARE(m_sink->keys, (QList<int>{Qt::Key_Return, Qt::Key_Escape, Qt::Key_Right, Qt::Key_Up}));
        m_sink->keys.clear();
        ev(ps5[1], EV_KEY, BTN_SOUTH, 1);
        QTRY_COMPARE(m_sink->keys, QList<int>{Qt::Key_Menu});
        ev(ps5[1], EV_KEY, BTN_SOUTH, 0);
        ev(ps5[1], EV_ABS, ABS_HAT0Y, 1);
        QTRY_VERIFY(m_sink->keys.count(Qt::Key_Down) >= 3);        // held: goes on
        ev(ps5[1], EV_ABS, ABS_HAT0Y, 0);
        QTest::qWait(60);
        m_sink->keys.clear();
        QTest::qWait(300);
        QVERIFY(m_sink->keys.isEmpty());

        // Nintendo's: A (on the right) is OK.
        pads.add("pro", pro[0], {"Nintendo Switch Pro Controller", 0x057e});
        QCOMPARE(pads.names(), (QStringList{"PS5 controller", "Switch Pro Controller"}));
        ev(pro[1], EV_KEY, BTN_EAST, 1); ev(pro[1], EV_KEY, BTN_EAST, 0);
        QTRY_COMPARE(m_sink->keys, QList<int>{Qt::Key_Return});
        m_sink->keys.clear();

        // In a game reely keeps out of it, but for the PS button, held.
        pads.setInGame(true);
        ev(ps5[1], EV_KEY, BTN_SOUTH, 1); ev(ps5[1], EV_KEY, BTN_SOUTH, 0); ev(ps5[1], EV_ABS, ABS_HAT0X, 1);
        ev(ps5[1], EV_ABS, ABS_HAT0X, 0); ev(ps5[1], EV_KEY, BTN_MODE, 1); ev(ps5[1], EV_KEY, BTN_MODE, 0);
        QTest::qWait(Gamepads::kLeaveMs + 200);
        QCOMPARE(leave.count(), 0);
        ev(ps5[1], EV_KEY, BTN_MODE, 1);
        QTRY_COMPARE(leave.count(), 1);
        pads.setInGame(false);
        ev(ps5[1], EV_KEY, BTN_MODE, 0);
        QTest::qWait(50);
        QVERIFY(m_sink->keys.isEmpty());

        // Unplugged with a direction held: it stops.
        ev(ps5[1], EV_ABS, ABS_HAT0X, -1);
        QTRY_VERIFY(!m_sink->keys.isEmpty());
        ::close(ps5[1]);
        QTRY_COMPARE(gone.count(), 1);
        m_sink->keys.clear();
        QTest::qWait(600);
        QVERIFY(m_sink->keys.isEmpty());
        QCOMPARE(pads.names(), QStringList{"Switch Pro Controller"});
        ::close(pro[1]);
    }
};

QTEST_MAIN(TestRemoteInput)
#include "test_remoteinput.moc"
