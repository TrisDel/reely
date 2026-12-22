#include "DisplayMode.h"

#include <QGuiApplication>
#include <QScreen>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace {
constexpr auto kEnabled = "display/matchFrameRate";
constexpr auto kSettle = "display/switchDelayMs";
constexpr auto kInProgress = "display/switchInProgress"; // crash guard
} // namespace

DisplayMode::DisplayMode(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    if (s.value(kInProgress).toBool()) {
        // reely didn't survive the last switch (the compositor probably
        // crashed): don't risk it again.
        s.setValue(kEnabled, false);
        s.remove(kInProgress);
        qWarning("reely: the last display mode switch didn't finish; frame rate matching is now off"
                 " (display/matchFrameRate in reely.conf)");
    }
    m_settleMs = s.value(kSettle, 2000).toInt();
    m_program = qEnvironmentVariable("REEL_WLR_RANDR");  // tests use a stand-in
    if (m_program.isEmpty())
        m_program = QStandardPaths::findExecutable(QStringLiteral("wlr-randr"));

    const char *why = nullptr;
    if (!s.value(kEnabled, true).toBool())
        why = "off in reely.conf";
    else if (QGuiApplication::platformName() != QLatin1String("wayland") && !qEnvironmentVariableIsSet("REEL_WLR_RANDR"))
        why = "needs Wayland (cage)";
    else if (m_program.isEmpty())
        why = "wlr-randr isn't installed";
    m_available = !why;
    qInfo("reely: frame rate matching: %s", why ? why : "on");
}

DisplayMode::~DisplayMode()
{
    // Quitting during playback: leave the TV as it was.
    if (m_original)
        apply(m_output, *m_original, /*quitting=*/true);
}

QString DisplayMode::runRandr(const QStringList &args, bool *ok) const
{
    QProcess p;
    p.start(m_program, args);
    *ok = p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    if (!*ok)
        qWarning("reely: wlr-randr %s failed: %s", qPrintable(args.join(' ')),
                 qPrintable(QString::fromUtf8(p.readAllStandardError()).trimmed()));
    return QString::fromUtf8(p.readAllStandardOutput());
}

bool DisplayMode::apply(const QString &output, const RefreshRate::Mode &mode, bool quitting)
{
    QSettings s;
    s.setValue(kInProgress, true);
    s.sync();
    bool ok = false;
    runRandr({QStringLiteral("--output"), output, QStringLiteral("--mode"), mode.toString()}, &ok);
    // Still here a moment later: the switch didn't take anything down.
    if (quitting)
        s.remove(kInProgress);
    else
        QTimer::singleShot(1500, this, [] { QSettings().remove(kInProgress); });
    return ok;
}

int DisplayMode::matchFrameRate(double fps)
{
    if (!m_available)
        return 0;
    bool ok = false;
    const QList<RefreshRate::Output> outputs = RefreshRate::parseWlrRandr(runRandr({}, &ok));
    if (!ok)
        return 0;
    for (const RefreshRate::Output &out : outputs) {
        if (!out.enabled || !out.current())
            continue;
        const RefreshRate::Mode current = *out.current();
        // Match from reely's own screen mode, not one the TV picked by itself:
        // a 4K TV at 30 Hz would otherwise get 4K at 23.976 Hz, more than a
        // small box can draw smoothly. 1080p at 23.976 Hz it is.
        const QString setting = QSettings().value(QStringLiteral("display/mode"), QStringLiteral("auto")).toString();
        const RefreshRate::Mode base = RefreshRate::uiMode(out.modes, current, setting).value_or(current);
        std::optional<RefreshRate::Mode> best = RefreshRate::choose(out.modes, base, fps);
        if (!best && !(base == current))
            best = base;   // the base itself plays it fine
        if (!best) {
            qInfo("reely: %.3f fps plays fine at %s", fps, qPrintable(current.toString()));
            return 0;
        }
        qInfo("reely: %.3f fps: %s -> %s", fps, qPrintable(current.toString()), qPrintable(best->toString()));
        if (!apply(out.name, *best))
            return 0;
        if (!m_original || m_output != out.name) { // keep the very first mode across episodes
            m_output = out.name;
            m_original = base;   // afterwards: reely's own mode
        }
        return m_settleMs;
    }
    return 0;
}

void DisplayMode::setUpScreen()
{
    const bool wayland = QGuiApplication::platformName() == QLatin1String("wayland")
                      || qEnvironmentVariableIsSet("REEL_WLR_RANDR");
    if (!wayland || m_program.isEmpty()) {
        setScreenReady(true);   // nothing to switch here
        return;
    }

    if (!m_watching) {
        m_watching = true;
        m_recheck.setSingleShot(true);
        m_recheck.setInterval(qEnvironmentVariableIntValue("REEL_SCREEN_RECHECK_MS") > 0
                                  ? qEnvironmentVariableIntValue("REEL_SCREEN_RECHECK_MS") : 1500);
        connect(&m_recheck, &QTimer::timeout, this, [this] {
            // During a film the mode is the film's; restore() puts reely's back.
            if (m_original)
                return;
            const bool waiting = m_waitTries > 0;
            if (setUpScreenNow()) {
                m_waitTries = 0;
                if (waiting)
                    readyAfterSettling();
            } else if (m_waitTries > 0 && --m_waitTries > 0) {
                m_recheck.start();   // still waiting for the TV at start
            } else if (m_waitTries == 0) {
                qInfo("reely: screen: still no display; leaving the mode to the TV");
                setScreenReady(true);
            }
        });
        if (auto *app = qGuiApp) {
            connect(app, &QGuiApplication::screenAdded, this, [this](QScreen *s) {
                watchScreen(s);
                m_recheck.start();
            });
            for (QScreen *s : QGuiApplication::screens())
                watchScreen(s);
        }
    }

    m_switched = false;
    if (setUpScreenNow()) {
        readyAfterSettling();
    } else {
        qInfo("reely: screen: no display yet; trying again");
        m_waitTries = 60;   // about a minute and a half
        m_recheck.start();
    }
}

void DisplayMode::watchScreen(QScreen *screen)
{
    // The TV re-connecting shows up as a new mode on the screen.
    connect(screen, &QScreen::geometryChanged, &m_recheck, qOverload<>(&QTimer::start));
    connect(screen, &QScreen::refreshRateChanged, &m_recheck, qOverload<>(&QTimer::start));
}

bool DisplayMode::setUpScreenNow()
{
    const QString setting = QSettings().value(QStringLiteral("display/mode"), QStringLiteral("auto")).toString();
    bool ok = false;
    const QList<RefreshRate::Output> outputs = RefreshRate::parseWlrRandr(runRandr({}, &ok));
    if (!ok)
        return false;
    for (const RefreshRate::Output &out : outputs) {
        if (!out.enabled || !out.current() || out.modes.isEmpty())
            continue;
        const auto mode = RefreshRate::uiMode(out.modes, *out.current(), setting);
        if (!mode) {
            if (m_lastLogged != out.current()->toString()) {
                m_lastLogged = out.current()->toString();
                qInfo("reely: screen: %s", qPrintable(m_lastLogged));
            }
            return true;
        }
        qInfo("reely: screen: %s -> %s (%s)", qPrintable(out.current()->toString()), qPrintable(mode->toString()),
              setting == QLatin1String("auto") ? "below 50 Hz is too slow for the menus and films"
                                               : "display/mode in reely.conf");
        m_lastLogged = mode->toString();
        m_switched = apply(out.name, *mode) || m_switched;
        return true;
    }
    return false;
}

void DisplayMode::setScreenReady(bool ready)
{
    if (m_screenReady == ready)
        return;
    m_screenReady = ready;
    emit screenReadyChanged();
}

void DisplayMode::readyAfterSettling()
{
    if (!m_switched) {
        setScreenReady(true);
        return;
    }
    // The TV re-syncs after a switch: dark for a moment.
    QTimer::singleShot(m_settleMs, this, [this] { setScreenReady(true); });
}

void DisplayMode::restore()
{
    if (!m_original)
        return;
    const RefreshRate::Mode mode = *m_original;
    m_original.reset();
    qInfo("reely: display back to %s", qPrintable(mode.toString()));
    apply(m_output, mode);
}
