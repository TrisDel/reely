#include "Power.h"

#ifdef REEL_WEB
#include "WebServer.h"
#endif

#include <QDateTime>
#include <QSettings>
#include <QtGlobal>

Power::Power(QObject *parent)
    : QObject(parent)
{
    m_idleHours = qBound(0, QSettings().value(QStringLiteral("power/idleHours"), 0).toInt(), 24);
    m_idle.start();
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &Power::tick);
    m_tick.start();
#ifdef REEL_WEB
    WebServer::setPower(this);
#endif
}

Power::~Power()
{
#ifdef REEL_WEB
    if (WebServer::power() == this)
        WebServer::setPower(nullptr);
#endif
}

void Power::setTimings(int warningSeconds, qint64 hourMs)
{
    m_warningFrom = qMax(1, warningSeconds);
    m_hourMs = qMax<qint64>(1, hourMs);
}

int Power::sleepMinutesLeft() const
{
    if (m_sleepMode != QLatin1String("timer"))
        return 0;
    const qint64 left = m_sleepEndsAt - QDateTime::currentMSecsSinceEpoch();
    return left <= 0 ? 0 : int((left + 59999) / 60000);
}

void Power::setBusy(bool busy)
{
    if (busy == m_busy)
        return;
    m_busy = busy;
    m_idle.restart();   // watching doesn't count as nothing happening; it ends now
    emit changed();
}

bool Power::setSleepMinutes(int minutes)
{
    if (minutes < 0 || minutes > 600)
        return false;
    if (minutes == 0) {
        clearSleep();
        return true;
    }
    m_sleepMode = QStringLiteral("timer");
    m_sleepEndsAt = QDateTime::currentMSecsSinceEpoch() + qint64(minutes) * 60000;
    if (m_warningReason == QLatin1String("sleep"))
        m_warningLeft = 0;
    qInfo("reely: sleep timer: %d minutes", minutes);
    emit changed();
    return true;
}

void Power::setSleepAtEnd()
{
    m_sleepMode = QStringLiteral("end");
    m_sleepEndsAt = 0;
    qInfo("reely: sleep timer: at the end of what plays");
    emit changed();
}

void Power::clearSleep()
{
    const bool was = !m_sleepMode.isEmpty() || m_warningReason == QLatin1String("sleep");
    m_sleepMode.clear();
    m_sleepEndsAt = 0;
    if (m_warningReason == QLatin1String("sleep")) {
        m_warningLeft = 0;
        m_warningReason.clear();
    }
    if (was)
        emit changed();
}

bool Power::setIdleHours(int hours)
{
    if (hours < 0 || hours > 24)
        return false;
    m_idleHours = hours;
    QSettings().setValue(QStringLiteral("power/idleHours"), hours);
    m_idle.restart();
    emit changed();
    return true;
}

void Power::activity()
{
    m_idle.restart();
    if (m_warningLeft > 0) {
        // Someone is there: stay on. A sleep timer that ran out is done.
        qInfo("reely: staying on");
        if (m_warningReason == QLatin1String("sleep"))
            m_sleepMode.clear();
        m_warningLeft = 0;
        m_warningReason.clear();
        emit changed();
    }
}

void Power::playbackEnded()
{
    if (m_sleepMode == QLatin1String("end") && m_warningLeft == 0) {
        m_sleepMode = QStringLiteral("timer");   // runs out now: the countdown
        m_sleepEndsAt = QDateTime::currentMSecsSinceEpoch();
        tick();
    }
}

void Power::startWarning(const QString &reason)
{
    if (m_warningLeft > 0)
        return;
    qInfo("reely: shutting down in %d s (%s) unless someone presses a button", m_warningFrom, qPrintable(reason));
    m_warningReason = reason;
    m_warningLeft = m_warningFrom;
    emit changed();
}

void Power::tick()
{
    if (m_warningLeft > 0) {
        if (--m_warningLeft == 0) {
            qInfo("reely: nobody pressed a button: shutting down");
            m_sleepMode.clear();
            m_warningReason.clear();
            emit changed();
            emit shutDownNow();
            return;
        }
        emit changed();
        return;
    }
    if (m_busy)
        m_idle.restart();
    if (m_sleepMode == QLatin1String("timer") && QDateTime::currentMSecsSinceEpoch() >= m_sleepEndsAt) {
        startWarning(QStringLiteral("sleep"));
        return;
    }
    if (m_idleHours > 0 && !m_busy && m_idle.elapsed() >= m_idleHours * m_hourMs) {
        startWarning(QStringLiteral("idle"));
        return;
    }
    // The minutes left change now and then: let a shown "42 min" follow.
    const int minutes = sleepMinutesLeft();
    if (minutes != m_lastMinutes) {
        m_lastMinutes = minutes;
        emit changed();
    }
}

QVariantMap Power::status() const
{
    return {
        {QStringLiteral("sleep"), QVariantMap{{QStringLiteral("mode"), m_sleepMode},
                                              {QStringLiteral("minutesLeft"), sleepMinutesLeft()}}},
        {QStringLiteral("idleHours"), m_idleHours},
        {QStringLiteral("warning"), warning()},
        {QStringLiteral("warningSeconds"), m_warningLeft},
        {QStringLiteral("warningReason"), m_warningReason},
    };
}
