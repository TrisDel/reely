// Frame rate matching: choosing the TV mode, parsing wlr-randr, and the
// switch itself against a stand-in wlr-randr that logs what it's asked.
#include <QFile>
#include <QGuiApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "core/DisplayMode.h"
#include "core/RefreshRate.h"

using RefreshRate::Mode;

namespace {

// What wlr-randr prints for a typical 4K TV on HDMI (wlr-randr 0.3-0.5).
const char *kTv = R"WLR(HDMI-A-1 "LG Electronics LG TV SSCR2 0x01010101 (HDMI-A-1)"
  Make: LG Electronics
  Model: LG TV SSCR2
  Serial: 0x01010101
  Physical size: 1600x900 mm
  Enabled: yes
  Modes:
    3840x2160 px, 60.000000 Hz (preferred, current)
    3840x2160 px, 59.939999 Hz
    3840x2160 px, 50.000000 Hz
    3840x2160 px, 30.000000 Hz
    3840x2160 px, 29.969999 Hz
    3840x2160 px, 25.000000 Hz
    3840x2160 px, 24.000000 Hz
    3840x2160 px, 23.976000 Hz
    1920x1080 px, 120.000000 Hz
    1920x1080 px, 60.000000 Hz
    1920x1080 px, 59.939999 Hz
    1920x1080 px, 50.000000 Hz
    1920x1080 px, 24.000000 Hz
    1920x1080 px, 23.976000 Hz
  Position: 0,0
  Transform: normal
  Scale: 1.000000
  Adaptive Sync: disabled
DP-1 "Unknown"
  Enabled: no
  Modes:
    1920x1080 px, 60.000000 Hz (preferred)
)WLR";

QList<Mode> tvModes() { return RefreshRate::parseWlrRandr(kTv).first().modes; }
Mode at(int w, int h, int mHz) { return Mode{w, h, mHz, true, false}; }

} // namespace

class TestRefreshRate : public QObject
{
    Q_OBJECT

    QString pick(double fps, Mode current = at(3840, 2160, 60000), QList<Mode> modes = tvModes())
    {
        const auto m = RefreshRate::choose(modes, current, fps);
        return m ? m->toString() : QStringLiteral("stay");
    }

private slots:
    void screenModeForTheMenus()
    {
        // A 4K TV on a Braswell box (HDMI 1.4): 4K at 30 Hz at most.
        QList<Mode> modes{{3840, 2160, 30000, true, true}, {3840, 2160, 24000}, {3840, 2160, 23976},
                          {1920, 1080, 60000}, {1920, 1080, 59940}, {1920, 1080, 50000}, {1920, 1080, 24000},
                          {1280, 720, 60000}};
        const Mode slow4k = modes.first();
        auto m = RefreshRate::uiMode(modes, slow4k, "auto");
        QVERIFY(m);
        QCOMPARE(m->toString(), QStringLiteral("1920x1080@60.000Hz"));
        QVERIFY(!RefreshRate::uiMode(modes, slow4k, "keep"));
        QCOMPARE(RefreshRate::uiMode(modes, slow4k, "1280x720")->toString(), QStringLiteral("1280x720@60.000Hz"));
        QCOMPARE(RefreshRate::uiMode(modes, slow4k, "1920x1080@50")->toString(), QStringLiteral("1920x1080@50.000Hz"));
        QVERIFY(!RefreshRate::uiMode(modes, slow4k, "5120x2880"));         // not offered: stays
        // A box that drives 4K at 60 Hz keeps it.
        const auto tv = RefreshRate::parseWlrRandr(kTv).first();
        QVERIFY(!RefreshRate::uiMode(tv.modes, *tv.current(), "auto"));
        // Already at 1080p 60: nothing to do.
        QVERIFY(!RefreshRate::uiMode(modes, modes.at(3), "auto"));
    }

    void parse()
    {
        const auto outputs = RefreshRate::parseWlrRandr(kTv);
        QCOMPARE(outputs.size(), 2);
        QCOMPARE(outputs[0].name, QStringLiteral("HDMI-A-1"));
        QVERIFY(outputs[0].enabled);
        QCOMPARE(outputs[0].modes.size(), 14);
        QCOMPARE(outputs[0].current()->toString(), QStringLiteral("3840x2160@60.000Hz"));
        QCOMPARE(outputs[0].modes[1].mHz, 59940);   // printed as 59.939999
        QCOMPARE(outputs[0].modes[7].mHz, 23976);
        QVERIFY(!outputs[1].enabled);
        QVERIFY(!outputs[1].current());
    }

    void films()
    {
        QCOMPARE(pick(24000.0 / 1001), QStringLiteral("3840x2160@23.976Hz")); // most films
        QCOMPARE(pick(24), QStringLiteral("3840x2160@24.000Hz"));
        QCOMPARE(pick(25), QStringLiteral("3840x2160@50.000Hz"));             // European TV
        QCOMPARE(pick(30000.0 / 1001), QStringLiteral("3840x2160@59.940Hz")); // US TV
        QCOMPARE(pick(50), QStringLiteral("3840x2160@50.000Hz"));
    }

    void noSwitchWhenItFits()
    {
        QCOMPARE(pick(60), QStringLiteral("stay"));
        QCOMPARE(pick(30), QStringLiteral("stay"));                                       // 2 x 30 = 60
        QCOMPARE(pick(24000.0 / 1001, at(3840, 2160, 23976)), QStringLiteral("stay"));    // next episode
        QCOMPARE(pick(0), QStringLiteral("stay"));                                        // unknown
        QCOMPARE(pick(1000), QStringLiteral("stay"));                                     // nonsense
    }

    void sameResolutionOnly()
    {
        // A 1080p TV: 1080p modes, never 120 Hz.
        QCOMPARE(pick(24000.0 / 1001, at(1920, 1080, 60000)), QStringLiteral("1920x1080@23.976Hz"));
        QCOMPARE(pick(60, at(1920, 1080, 50000)), QStringLiteral("1920x1080@60.000Hz"));
    }

    void nearMatchWhenNothingExact()
    {
        // TV without 23.976: 24 Hz is far better than 60.
        QList<Mode> modes{at(1920, 1080, 60000), Mode{1920, 1080, 24000}, Mode{1920, 1080, 50000}};
        QCOMPARE(pick(24000.0 / 1001, modes[0], modes), QStringLiteral("1920x1080@24.000Hz"));
        // ...but not a switch from 24 to 24.
        QCOMPARE(pick(24000.0 / 1001, Mode{1920, 1080, 24000, true}, modes), QStringLiteral("stay"));
        // Nothing usable at all: stay.
        QCOMPARE(pick(24000.0 / 1001, modes[0], {modes[0], modes[2]}), QStringLiteral("stay"));
    }

    // ---- DisplayMode with a stand-in wlr-randr ---------------------------

    void switchesAndRestores()
    {
        QTemporaryDir dir;
        const QString log = dir.filePath("calls");
        const QString tool = dir.filePath("wlr-randr");
        QFile out(dir.filePath("modes.txt"));
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(kTv);
        out.close();
        QFile f(tool);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nif [ $# -eq 0 ]; then cat '%1'; else echo \"$*\" >> '%2'; fi\n")
                    .arg(out.fileName(), log).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_WLR_RANDR", tool.toUtf8());
        QSettings().clear();
        QSettings().setValue("display/switchDelayMs", 1234);

        auto calls = [&] { QFile l(log); return l.open(QIODevice::ReadOnly) ? QString::fromUtf8(l.readAll()) : QString(); };
        {
            DisplayMode display;
            QVERIFY(display.available());
            QCOMPARE(display.matchFrameRate(24000.0 / 1001), 1234);
            QCOMPARE(calls(), QStringLiteral("--output HDMI-A-1 --mode 3840x2160@23.976Hz\n"));
            QCOMPARE(display.matchFrameRate(60), 0); // the stand-in still says 60 Hz: fits
            display.restore();
            QCOMPARE(calls().split('\n').at(1), QStringLiteral("--output HDMI-A-1 --mode 3840x2160@60.000Hz"));
            display.restore(); // nothing more to restore
            QCOMPARE(calls().count('\n'), 2);

            // Quitting in the middle of a film puts the TV back too.
            QCOMPARE(display.matchFrameRate(25), 1234);
        }
        QCOMPARE(calls().split('\n').mid(2, 2),
                 (QStringList{"--output HDMI-A-1 --mode 3840x2160@50.000Hz",
                              "--output HDMI-A-1 --mode 3840x2160@60.000Hz"}));
        QVERIFY(!QSettings().contains("display/switchInProgress"));
    }

    void slowScreenSwitchedAtStart()
    {
        // The Protectli FW2B on a Sony 4K TV, as wlr-randr printed it.
        QTemporaryDir dir;
        const QString log = dir.filePath("calls");
        QFile out(dir.filePath("modes.txt"));
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write("HDMI-A-3 \"Sony SONY TV  *00 0x01010101 (HDMI-A-3)\"\n  Enabled: yes\n  Modes:\n"
                  "    3840x2160 px, 30.000000 Hz (preferred, current)\n    3840x2160 px, 24.000000 Hz\n"
                  "    1920x1080 px, 60.000000 Hz\n    1920x1080 px, 59.939999 Hz\n    1920x1080 px, 24.000000 Hz\n"
                  "  Position: 0,0\n");
        out.close();
        QFile f(dir.filePath("wlr-randr"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nif [ $# -eq 0 ]; then cat '%1'; else echo \"$*\" >> '%2'; fi\n")
                    .arg(out.fileName(), log).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_WLR_RANDR", f.fileName().toUtf8());
        QSettings().clear();
        auto calls = [&] { QFile l(log); return l.open(QIODevice::ReadOnly) ? QString::fromUtf8(l.readAll()) : QString(); };
        {
            DisplayMode display;
            display.setUpScreen();
            QCOMPARE(calls(), QStringLiteral("--output HDMI-A-3 --mode 1920x1080@60.000Hz\n"));
        }
        // "keep" in reely.conf: left alone.
        QFile::remove(log);
        QSettings().setValue("display/mode", "keep");
        {
            DisplayMode display;
            display.setUpScreen();
            QCOMPARE(calls(), QString());
        }
        QSettings().remove("display/mode");
        qunsetenv("REEL_WLR_RANDR");
    }

    void tvLateAtBootThenAFilm()
    {
        // The FW2B after a reboot: reely starts before the TV is there
        // (wlr-randr lists nothing), the TV then comes up at its preferred
        // 4K 30 Hz. reely must still get to 1080p 60, and a 23.976 fps film
        // must play at 1080p 24, not 4K 24.
        QTemporaryDir dir;
        const QString log = dir.filePath("calls");
        const QString modes = dir.filePath("modes.txt");
        auto writeModes = [&](const QByteArray &current) {
            QFile out(modes);
            QVERIFY(out.open(QIODevice::WriteOnly));
            QByteArray text = "HDMI-A-3 \"Sony SONY TV  *00 0x01010101 (HDMI-A-3)\"\n  Enabled: yes\n  Modes:\n"
                              "    3840x2160 px, 30.000000 Hz (preferred@)\n    3840x2160 px, 24.000000 Hz\n"
                              "    1920x1080 px, 60.000000 Hz@\n    1920x1080 px, 24.000000 Hz\n  Position: 0,0\n";
            text.replace("(preferred@)", current == "4k" ? "(preferred, current)" : "(preferred)");
            text.replace("60.000000 Hz@", current == "1080" ? "60.000000 Hz (current)" : "60.000000 Hz");
            out.write(text);
        };
        QFile f(dir.filePath("wlr-randr"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("#!/bin/sh\nif [ $# -eq 0 ]; then cat '%1' 2>/dev/null; else echo \"$*\" >> '%2'; fi\n")
                    .arg(modes, log).toUtf8());
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        qputenv("REEL_WLR_RANDR", f.fileName().toUtf8());
        qputenv("REEL_SCREEN_RECHECK_MS", "50");
        QSettings().clear();
        QSettings().setValue("display/switchDelayMs", 1000);
        auto calls = [&] { QFile l(log); return l.open(QIODevice::ReadOnly) ? QString::fromUtf8(l.readAll()) : QString(); };
        {
            DisplayMode display;
            display.setUpScreen();          // no TV yet
            QCOMPARE(calls(), QString());
            QTest::qWait(200);
            QCOMPARE(calls(), QString());
            writeModes("4k");               // the TV is up
            QTRY_COMPARE(calls(), QStringLiteral("--output HDMI-A-3 --mode 1920x1080@60.000Hz\n"));

            // Suppose that switch didn't stick (or the TV came back at 4K
            // later): a film still goes to 1080p, at 24 Hz...
            QFile::remove(log);
            QCOMPARE(display.matchFrameRate(24000.0 / 1001), 1000);
            QCOMPARE(calls(), QStringLiteral("--output HDMI-A-3 --mode 1920x1080@24.000Hz\n"));
            // ...and afterwards back to reely's 1080p 60, not the TV's 4K 30.
            display.restore();
            QCOMPARE(calls().split('\n').at(1), QStringLiteral("--output HDMI-A-3 --mode 1920x1080@60.000Hz"));

            // A 30 fps video at 4K 30: 1080p 60 shows it fine, no 4K.
            QFile::remove(log);
            QCOMPARE(display.matchFrameRate(30), 1000);
            QCOMPARE(calls(), QStringLiteral("--output HDMI-A-3 --mode 1920x1080@60.000Hz\n"));
            display.restore();

            // Already at 1080p 60: a 30 fps video needs nothing.
            writeModes("1080");
            QFile::remove(log);
            QCOMPARE(display.matchFrameRate(30), 0);
            QCOMPARE(calls(), QString());
        }
        qunsetenv("REEL_SCREEN_RECHECK_MS");
        qunsetenv("REEL_WLR_RANDR");
    }

    void turnsItselfOffAfterACrash()
    {
        // A switch was under way when reely last stopped.
        QSettings().setValue("display/switchInProgress", true);
        DisplayMode display;
        QVERIFY(!display.available());
        QCOMPARE(display.matchFrameRate(25), 0);
        QCOMPARE(QSettings().value("display/matchFrameRate").toBool(), false);
        QVERIFY(!QSettings().contains("display/switchInProgress"));
    }

    void offInSettings()
    {
        QSettings().setValue("display/matchFrameRate", false);
        DisplayMode display;
        QVERIFY(!display.available());
        QSettings().clear();
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication::setOrganizationName("reely-test");
    TestRefreshRate t;
    return QTest::qExec(&t, argc, argv);
}
#include "test_refreshrate.moc"
