#include "Updater.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSysInfo>

#ifdef REEL_WEB
#include "WebServer.h"
#endif

namespace {

QDir updateDir()
{
    const QByteArray dir = qgetenv("REEL_UPDATE_DIR");
    return QDir(dir.isEmpty() ? QStringLiteral("/var/lib/reely-update") : QString::fromUtf8(dir));
}

qint64 pickupMs()
{
    const int ms = qEnvironmentVariableIntValue("REEL_UPDATE_PICKUP_MS");
    return ms > 0 ? ms : 20 * 1000;
}

// The updater says something at least this often while it works.
constexpr qint64 kSilentSecs = 15 * 60;

} // namespace

Updater::Updater(QObject *parent)
    : QObject(parent)
{
    m_supported = QFileInfo(updateDir().filePath(QStringLiteral("inbox"))).isWritable();
#ifdef REEL_WEB
    WebServer::setUpdater(this);
#endif
    // Idle: the daily check may write a new status; working: follow closely.
    m_poll.setInterval(30 * 1000);
    connect(&m_poll, &QTimer::timeout, this, &Updater::read);
    if (!m_supported)
        return;
    read();
    // Started again after installing (the reely package restarts reely):
    // say so once on the home screen.
    const qint64 at = m_status.value(QStringLiteral("installedAt")).toLongLong();
    if (m_status.value(QStringLiteral("step")).toString() == QLatin1String("installed")
        && QDateTime::currentSecsSinceEpoch() - at < 15 * 60)
        m_justUpdated = current();
    m_poll.start();
}

Updater::~Updater()
{
#ifdef REEL_WEB
    if (WebServer::updater() == this)
        WebServer::setUpdater(nullptr);
#endif
}

QString Updater::current() const
{
    const QString fromStatus = m_status.value(QStringLiteral("current")).toString();
    return fromStatus.isEmpty() ? QCoreApplication::applicationVersion() : fromStatus;
}

QString Updater::state() const
{
    if (!m_error.isEmpty())
        return QStringLiteral("failed");
    if (!m_pendingId.isEmpty() && m_status.value(QStringLiteral("id")).toString() != m_pendingId)
        return m_pendingAction == QLatin1String("check") ? QStringLiteral("checking") : QStringLiteral("working");
    const QString s = m_status.value(QStringLiteral("state")).toString();
    if (s == QLatin1String("working"))
        return m_status.value(QStringLiteral("action")).toString() == QLatin1String("install")
                   ? QStringLiteral("working") : QStringLiteral("checking");
    if (m_status.value(QStringLiteral("action")).toString() == QLatin1String("check") && s == QLatin1String("done"))
        return {};
    return s;
}

QString Updater::message() const
{
    return m_error.isEmpty() ? m_status.value(QStringLiteral("message")).toString() : m_error;
}

QVariantMap Updater::status() const
{
    return {{QStringLiteral("supported"), m_supported},
            {QStringLiteral("current"), current()},
            {QStringLiteral("available"), available()},
            {QStringLiteral("notes"), notes()},
            {QStringLiteral("others"), others()},
            {QStringLiteral("packages"), m_status.value(QStringLiteral("packages")).toList()},
            {QStringLiteral("any"), any()},
            {QStringLiteral("reboot"), reboot()},
            {QStringLiteral("checked"), checked()},
            {QStringLiteral("state"), state()},
            {QStringLiteral("step"), step()},
            {QStringLiteral("percent"), percent()},
            {QStringLiteral("message"), message()}};
}

void Updater::read()
{
    QFile file(updateDir().filePath(QStringLiteral("status.json")));
    QVariantMap status;
    if (file.open(QIODevice::ReadOnly) && file.size() < 256 * 1024)
        status = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();

    if (!m_pendingId.isEmpty()) {
        const bool answered = status.value(QStringLiteral("id")).toString() == m_pendingId;
        const QString s = status.value(QStringLiteral("state")).toString();
        const qint64 age = QDateTime::currentSecsSinceEpoch() - status.value(QStringLiteral("updated")).toLongLong();
        if (answered && s != QLatin1String("working")) {
            m_pendingId.clear();
            m_pendingAction.clear();
            m_poll.setInterval(30 * 1000);
        } else if (!answered && m_clock.elapsed() > pickupMs()) {
            QFile::remove(updateDir().filePath(QStringLiteral("inbox/request")));
            m_error = tr("The updater didn't start.");
            m_pendingId.clear();
            m_pendingAction.clear();
            m_poll.setInterval(30 * 1000);
        } else if (answered && age > kSilentSecs) {
            m_error = tr("The updater has stopped responding. You can find its log here: /var/lib/reely-update/last.log");
            m_pendingId.clear();
            m_pendingAction.clear();
            m_poll.setInterval(30 * 1000);
        }
    }
    if (status != m_status) {
        m_status = status;
        emit changed();
    }
}

bool Updater::send(const QString &action, bool overCheck)
{
    // overCheck: may replace a check that is waiting (the helper takes them
    // one after the other), never an install.
    const bool waiting = !m_pendingId.isEmpty() && !(overCheck && m_pendingAction == QLatin1String("check"));
    if (!m_supported || waiting || (state() == QLatin1String("working") && m_pendingAction != QLatin1String("check")))
        return false;
    const QString id = QString::number(QRandomGenerator::global()->generate64(), 16);
    QSaveFile file(updateDir().filePath(QStringLiteral("inbox/request")));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(QJsonObject{{"id", id}, {"action", action}}).toJson(QJsonDocument::Compact)) < 0
        || !file.commit()) {
        qWarning("reely: couldn't ask the updater: %s", qPrintable(file.errorString()));
        return false;
    }
    m_pendingId = id;
    m_pendingAction = action;
    m_error.clear();
    m_clock.start();
    m_poll.setInterval(500);
    m_poll.start();
    emit changed();
    return true;
}

bool Updater::check() { return send(QStringLiteral("check")); }

QString Updater::ask(const QString &action, const QJsonObject &fields)
{
    const bool updating = !m_pendingId.isEmpty() || state() == QLatin1String("working");
    if (!m_supported || updating || !m_askId.isEmpty())
        return {};
    const QString id = QString::number(QRandomGenerator::global()->generate64(), 16);
    QJsonObject request = fields;
    request.insert(QStringLiteral("id"), id);
    request.insert(QStringLiteral("action"), action);
    QSaveFile file(updateDir().filePath(QStringLiteral("inbox/request")));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("reely: couldn't ask the helper: %s", qPrintable(file.errorString()));
        return {};
    }
    // It may hold a password: only reely (and root) can read it, and the
    // helper takes it away at once.
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (file.write(QJsonDocument(request).toJson(QJsonDocument::Compact)) < 0 || !file.commit()) {
        qWarning("reely: couldn't ask the helper: %s", qPrintable(file.errorString()));
        return {};
    }
    m_askId = id;
    m_askClock.start();
    if (!m_askPoll.property("wired").toBool()) {
        m_askPoll.setProperty("wired", true);
        m_askPoll.setInterval(400);
        connect(&m_askPoll, &QTimer::timeout, this, [this] {
            QFile f(updateDir().filePath(QStringLiteral("answer.json")));
            const QJsonObject a = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
            const QString asked = m_askId;
            if (a.value(QStringLiteral("id")).toString() == asked) {
                m_askId.clear();
                m_askPoll.stop();
                m_answer = a;
                emit answered(asked, a.value(QStringLiteral("ok")).toBool(), a.value(QStringLiteral("message")).toString());
            } else if (m_askClock.elapsed() > 60000) {
                m_askId.clear();
                m_askPoll.stop();
                emit answered(asked, false, QStringLiteral("The box's helper didn't answer."));
            }
        });
    }
    m_askPoll.start();
    return id;
}

bool Updater::install()
{
    if (!send(QStringLiteral("install")))
        return false;
    qInfo("reely: installing updates (reely %s → %s, %d other)", qPrintable(current()),
          qPrintable(available().isEmpty() ? current() : available()), others());
    return true;
}

bool Updater::reboot() const
{
    if (!m_status.value(QStringLiteral("reboot")).toBool())
        return false;
    const QString into = m_status.value(QStringLiteral("bootInto")).toString();
    if (!into.isEmpty())
        return QSysInfo::kernelVersion() != into;
    const qint64 installed = m_status.value(QStringLiteral("installedAt")).toLongLong();
    QFile uptime(QStringLiteral("/proc/uptime"));
    if (installed <= 0 || !uptime.open(QIODevice::ReadOnly))
        return true;
    const qint64 started = QDateTime::currentSecsSinceEpoch() - qint64(uptime.readAll().split(' ').value(0).toDouble());
    return started < installed;               // started again since it was installed: done
}

bool Updater::restartBox() { return send(QStringLiteral("reboot")); }

bool Updater::shutDownBox()
{
    // Installing: asked for (and not yet answered), or at work on it.
    const bool installing = m_pendingAction == QLatin1String("install")
        || (m_pendingId.isEmpty() && m_status.value(QStringLiteral("state")).toString() == QLatin1String("working")
            && m_status.value(QStringLiteral("action")).toString() == QLatin1String("install"));
    if (!m_supported || installing || m_shuttingDown)
        return false;
    m_shuttingDown = true;
    qInfo("reely: shutting the box down");
    emit aboutToShutDown();
    QTimer::singleShot(2000, this, [this] {
        if (!send(QStringLiteral("poweroff"), true)) {
            m_shuttingDown = false;
            qWarning("reely: couldn't ask the updater to shut down");
            emit shutDownFailed();
        }
    });
    return true;
}

void Updater::dismissJustUpdated()
{
    if (m_justUpdated.isEmpty())
        return;
    m_justUpdated.clear();
    emit changed();
}
