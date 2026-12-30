#include "Standby.h"
#include "Updater.h"

#ifdef REEL_WEB
#include "WebServer.h"
#endif

#include <QFile>
#include <QJsonObject>
#include <QSettings>
#include <QTimer>

namespace {
const QString kTrying = QStringLiteral("standby/trying");
}

Standby::Standby(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_works = s.value(QStringLiteral("standby/works"), false).toBool();
    m_on = s.value(QStringLiteral("standby/on"), false).toBool();
    m_wakers = s.value(QStringLiteral("standby/wakers")).toStringList();
    // Written before a try and gone after it: still there means that the box
    // was switched off by hand, or that reely didn't survive it.
    if (s.contains(kTrying)) {
        s.remove(kTrying);
        m_lost = true;
        m_works = m_on = false;
        s.setValue(QStringLiteral("standby/works"), false);
    }
#ifdef REEL_WEB
    WebServer::setStandby(this);
#endif
}

Standby::~Standby()
{
#ifdef REEL_WEB
    if (WebServer::standby() == this)
        WebServer::setStandby(nullptr);
#endif
}

void Standby::setUpdater(Updater *updater)
{
    m_updater = updater;
    connect(updater, &Updater::answered, this, &Standby::answered);
    emit changed();
}

bool Standby::possible() const
{
    const QByteArray sys = qgetenv("REEL_SYS");
    QFile f((sys.isEmpty() ? QStringLiteral("/sys") : QString::fromUtf8(sys)) + QStringLiteral("/power/state"));
    return m_updater && m_updater->supported() && f.open(QIODevice::ReadOnly) && f.readAll().simplified().split(' ').contains("mem");
}

QVariantMap Standby::status() const
{
    return {{QStringLiteral("possible"), possible()}, {QStringLiteral("works"), possible() && works()}, {QStringLiteral("on"), on()}};
}

bool Standby::sleep() { return start({}, 0); }
bool Standby::tryIt() { return start(QStringLiteral("try"), 20); }
bool Standby::tryButton() { return start(QStringLiteral("button"), 60); }

bool Standby::start(const QString &what, int wake)
{
    if (m_asleep || !possible() || m_updater->state() == QLatin1String("working"))
        return false;
    m_asleep = true;
    m_what = what;
    qInfo("reely: going to standby%s", what.isEmpty() ? "" : " to try it");
    emit changed();
    emit aboutToSleep();
    QTimer::singleShot(m_delayMs, this, [this, wake] {
        if (!m_what.isEmpty()) {
            QSettings s;
            s.setValue(kTrying, true);
            s.sync();
        }
        m_id = m_updater ? m_updater->ask(QStringLiteral("sleep"), {{"wake", wake}, {"bluetooth", m_bluetooth && m_bluetooth()}}) : QString();
        if (m_id.isEmpty())
            answered({}, false, tr("The box is busy with updates. Try again in a minute."));
    });
    return true;
}

void Standby::answered(const QString &id, bool ok, const QString &message)
{
    if (!m_asleep || id != m_id)
        return;
    const QString what = m_what;
    m_asleep = false;
    m_id.clear();
    m_what.clear();
    QSettings s;
    s.remove(kTrying);
    if (!ok) {
        qWarning("reely: standby: %s", qPrintable(message));
        emit changed();
        emit failed(message);
        return;
    }
    const QJsonObject a = m_updater->lastAnswer();
    const int seconds = int(a.value(QStringLiteral("slept")).toDouble());
    const QString by = a.value(QStringLiteral("by")).toString();
    qInfo("reely: back from standby after %d s (%s)", seconds,
          by.isEmpty() ? "not known what woke it"
          : by == QLatin1String("button") ? "its power button"
          : by == QLatin1String("network") ? "the network: the phone app"
          : qPrintable(by));
    if ((by == QLatin1String("usb") || by == QLatin1String("bluetooth") || by == QLatin1String("network")) && !m_wakers.contains(by)) {
        m_wakers << by;
        s.setValue(QStringLiteral("standby/wakers"), m_wakers);
    }
    emit changed();
    emit woke(what, seconds, by);
}

void Standby::setWorks(bool works)
{
    m_works = works;
    m_lost = false;
    QSettings().setValue(QStringLiteral("standby/works"), works);
    if (!works)
        setOn(false);
    emit changed();
}

void Standby::setOn(bool on)
{
    m_on = on && m_works;
    QSettings().setValue(QStringLiteral("standby/on"), m_on);
    emit changed();
}

void Standby::dismissLost()
{
    m_lost = false;
    emit changed();
}

void Standby::playSound()
{
    if (!m_tone)
        return;
    const QString set = QSettings().value(QStringLiteral("audio/device")).toString();
    m_tone(set.isEmpty() ? QStringLiteral("alsa/default") : set, [](const QString &error) {
        if (!error.isEmpty())
            qWarning("reely: standby: the sound didn't play: %s", qPrintable(error));
    });
}
