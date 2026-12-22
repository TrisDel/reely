#include "SleepBlocker.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QVariantMap>

namespace {
constexpr auto kPortalService = "org.freedesktop.portal.Desktop";
constexpr auto kPortalPath = "/org/freedesktop/portal/desktop";
constexpr auto kPortalInhibit = "org.freedesktop.portal.Inhibit";
constexpr auto kPortalRequest = "org.freedesktop.portal.Request";
// The portal's flags: 4 = suspend, 8 = idle (screen blanking, lock).
constexpr uint kSuspendAndIdle = 4 | 8;
const QString kWhy = QStringLiteral("Playing a video");
} // namespace

SleepBlocker *SleepBlocker::instance()
{
    static SleepBlocker *blocker = new SleepBlocker(QCoreApplication::instance());
    return blocker;
}

SleepBlocker::SleepBlocker(QObject *parent)
    : QObject(parent)
{
}

void SleepBlocker::hold(const QObject *holder, bool on)
{
    const bool changed = on ? !m_holders.contains(holder) : m_holders.contains(holder);
    if (!changed)
        return;
    if (on)
        m_holders.insert(holder);
    else
        m_holders.remove(holder);
    apply();
}

void SleepBlocker::apply()
{
    const bool want = !m_holders.isEmpty();
    if (want && m_method.isEmpty() && !m_requesting)
        requestPortal();
    else if (!want && !m_method.isEmpty())
        release();
    // A request on its way finishes in its reply, which checks again.
}

void SleepBlocker::setMethod(const QString &method)
{
    if (method == m_method)
        return;
    m_method = method;
    if (!method.isEmpty() && !m_logged) {
        m_logged = true;
        qInfo("reely: keeping the computer awake while a video plays (%s)", qPrintable(method));
    }
    emit methodChanged();
}

void SleepBlocker::requestPortal()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        requestLogind();
        return;
    }
    m_requesting = true;
    QDBusMessage call = QDBusMessage::createMethodCall(QLatin1String(kPortalService), QLatin1String(kPortalPath),
                                                       QLatin1String(kPortalInhibit), QStringLiteral("Inhibit"));
    call << QString() << kSuspendAndIdle << QVariantMap{{QStringLiteral("reason"), kWhy}};
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *w;
        if (reply.isError()) {
            requestLogind();     // no desktop portal here
            return;
        }
        m_requesting = false;
        m_portalHandle = reply.value().path();
        setMethod(QStringLiteral("portal"));
        apply();                 // let go again if playback stopped meanwhile
    });
}

void SleepBlocker::requestLogind()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        m_requesting = false;
        return;
    }
    m_requesting = true;
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
    call << QStringLiteral("sleep:idle") << QStringLiteral("reely") << kWhy << QStringLiteral("block");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_requesting = false;
        const QDBusPendingReply<QDBusUnixFileDescriptor> reply = *w;
        if (reply.isError()) {
            if (!m_logged) {
                m_logged = true;
                qInfo("reely: couldn't ask the system to stay awake while playing: %s",
                      qPrintable(reply.error().message()));
            }
            return;
        }
        m_logindFd = reply.value();
        setMethod(QStringLiteral("logind"));
        apply();
    });
}

void SleepBlocker::release()
{
    if (!m_portalHandle.isEmpty()) {
        QDBusMessage close = QDBusMessage::createMethodCall(QLatin1String(kPortalService), m_portalHandle,
                                                            QLatin1String(kPortalRequest), QStringLiteral("Close"));
        QDBusConnection::sessionBus().asyncCall(close);
        m_portalHandle.clear();
    }
    m_logindFd = QDBusUnixFileDescriptor();   // closing it ends logind's inhibitor
    setMethod(QString());
}
