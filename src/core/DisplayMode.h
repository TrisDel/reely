#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "RefreshRate.h"

// "Match frame rate": while a video plays, the TV runs at a refresh rate
// that fits the video (23.976 Hz for most films instead of 60 Hz, so slow
// pans don't judder), and goes back to its normal mode afterwards.
//
// Asks the compositor (cage) through `wlr-randr`. Only on Wayland; turned
// off with display/matchFrameRate=false in reely.conf. If a switch ever
// takes the display down (reely restarts in the middle of one), reely turns
// the feature off by itself and says so in the log.
class DisplayMode : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Display)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT)
    // The TV shows reely's own mode: false at start while reely waits for
    // the TV or for it to settle after switching (the intro waits for it).
    Q_PROPERTY(bool screenReady READ screenReady NOTIFY screenReadyChanged)

public:
    explicit DisplayMode(QObject *parent = nullptr);
    ~DisplayMode() override;

    bool available() const { return m_available; }
    bool screenReady() const { return m_screenReady; }

    // Switches to the best mode for `fps`. Returns how long to wait (ms)
    // for the TV to settle before playing, 0 when nothing changed.
    Q_INVOKABLE int matchFrameRate(double fps);
    // Back to the mode from before matchFrameRate (no-op if unchanged).
    Q_INVOKABLE void restore();

    // The screen mode for reely itself (RefreshRate::uiMode, with
    // display/mode from reely.conf). Works without frame rate matching too.
    // Called at start; if the TV isn't there yet (cage may start before the
    // HDMI link is up) it tries again every second for a while. Afterwards it
    // runs again whenever the screen changes (the TV turned off and on picks
    // its own preferred mode again, often 4K at 30 Hz).
    void setUpScreen();

signals:
    void screenReadyChanged();

private:
    bool setUpScreenNow();   // false: no display yet
    void setScreenReady(bool ready);
    void readyAfterSettling();   // ready now, or once a switch has settled
    void watchScreen(class QScreen *screen);
    bool apply(const QString &output, const RefreshRate::Mode &mode, bool quitting = false);
    QString runRandr(const QStringList &args, bool *ok) const;

    bool m_available = false;
    int m_settleMs = 2000;
    QString m_program;
    QString m_output;                            // the output we changed
    std::optional<RefreshRate::Mode> m_original; // its mode before
    QTimer m_recheck;        // a screen change: look again once it settles
    int m_waitTries = 0;     // waiting at start for the TV to show up
    bool m_watching = false;
    QString m_lastLogged;    // the mode last written to the log
    bool m_screenReady = false;
    bool m_switched = false; // setUpScreenNow changed the mode
};
