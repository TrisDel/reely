#include "Installer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSysInfo>

#ifdef REEL_WEB
#include "WebServer.h"
#endif

namespace {

QDir installDir()
{
    const QByteArray dir = qgetenv("REEL_INSTALL_DIR");
    return QDir(dir.isEmpty() ? QStringLiteral("/var/lib/reely-install") : QString::fromUtf8(dir));
}

QString liveMedium()
{
    const QByteArray dir = qgetenv("REEL_LIVE_MEDIUM");
    return dir.isEmpty() ? QStringLiteral("/run/live/medium") : QString::fromUtf8(dir);
}

// How long the installer may take to pick a request up (tests shorten it),
// and to say nothing at all while it works.
qint64 pickupMs()
{
    const int ms = qEnvironmentVariableIntValue("REEL_INSTALL_PICKUP_MS");
    return ms > 0 ? ms : 20 * 1000;
}
constexpr qint64 kSilentSecs = 10 * 60;

} // namespace

Installer::Installer(QObject *parent)
    : QObject(parent)
{
    m_live = QFileInfo(liveMedium()).isDir() && QFileInfo(installDir().filePath(QStringLiteral("inbox"))).isWritable();
#ifdef REEL_WEB
    WebServer::setInstaller(this);
#endif
    m_poll.setInterval(400);
    connect(&m_poll, &QTimer::timeout, this, &Installer::poll);
    if (!m_live)
        return;
    // reely restarted while installing: follow it again.
    const QVariantMap status = readStatus();
    const qint64 age = QDateTime::currentSecsSinceEpoch() - status.value(QStringLiteral("updated")).toLongLong();
    if (status.value(QStringLiteral("action")).toString() == QLatin1String("install")
        && status.value(QStringLiteral("state")).toString() == QLatin1String("working") && age < kSilentSecs) {
        m_pendingId = status.value(QStringLiteral("id")).toString();
        m_pendingAction = QStringLiteral("install");
        m_clock.start();
        setInstall(QStringLiteral("working"), status.value(QStringLiteral("step")).toString(),
                   status.value(QStringLiteral("percent")).toInt(), QString());
        m_poll.start();
    }
}

Installer::~Installer()
{
#ifdef REEL_WEB
    if (WebServer::installer() == this)
        WebServer::setInstaller(nullptr);
#endif
}

QVariantMap Installer::status() const
{
    return {{QStringLiteral("live"), m_live},
            {QStringLiteral("disks"), m_disks},
            {QStringLiteral("disksLoading"), disksLoading()},
            {QStringLiteral("disksError"), m_disksError},
            {QStringLiteral("state"), m_state},
            {QStringLiteral("step"), m_step},
            {QStringLiteral("percent"), m_percent},
            {QStringLiteral("message"), m_message},
            {QStringLiteral("disk"), m_disk},
            {QStringLiteral("host"), hostName()},
            {QStringLiteral("admin"), QVariantMap{{QStringLiteral("name"), m_adminName},
                                                  {QStringLiteral("key"), !m_adminKey.isEmpty()}}}};
}

QString Installer::webUser() const
{
    return QSettings().value(QStringLiteral("web/user"), QStringLiteral("reely")).toString();
}

QString Installer::webPassword() const
{
    if (!m_live)        // only shown on the stick's own screen
        return {};
    return QSettings().value(QStringLiteral("web/password"), QStringLiteral("reely")).toString();
}

QString Installer::hostName() const
{
    return QSysInfo::machineHostName();
}

QVariantMap Installer::readStatus() const
{
    QFile file(installDir().filePath(QStringLiteral("status.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
        return {};
    return QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
}

bool Installer::send(const QString &action, const QJsonObject &extra)
{
    if (!m_live || !m_pendingAction.isEmpty())
        return false;
    const QString id = QString::number(QRandomGenerator::global()->generate64(), 16);
    QJsonObject request = extra;
    request.insert(QStringLiteral("id"), id);
    request.insert(QStringLiteral("action"), action);
    QSaveFile file(installDir().filePath(QStringLiteral("inbox/request")));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(request).toJson(QJsonDocument::Compact)) < 0 || !file.commit()) {
        qWarning("reely: couldn't ask the installer: %s", qPrintable(file.errorString()));
        return false;
    }
    m_pendingId = id;
    m_pendingAction = action;
    m_clock.start();
    m_poll.start();
    return true;
}

void Installer::refreshDisks()
{
    if (!send(QStringLiteral("disks"), {}))
        return;
    m_disksError.clear();
    emit disksChanged();
}

QString Installer::checkAdmin(const QString &name, const QString &password, const QString &key)
{
    static const QRegularExpression nameOk(QStringLiteral("^[a-z][a-z0-9_-]{0,31}$"));
    static const QRegularExpression keyOk(QStringLiteral(
        "^(ssh-(ed25519|rsa|dss)|ecdsa-sha2-nistp(256|384|521)|sk-(ssh-ed25519|ecdsa-sha2-nistp256)@openssh\\.com)"
        " [A-Za-z0-9+/=]{16,}( [^\\r\\n]{0,200})?$"));
    static const QStringList reserved = {
        QStringLiteral("root"), QStringLiteral("reely"), QStringLiteral("daemon"), QStringLiteral("bin"),
        QStringLiteral("sys"), QStringLiteral("sync"), QStringLiteral("games"), QStringLiteral("man"),
        QStringLiteral("lp"), QStringLiteral("mail"), QStringLiteral("news"), QStringLiteral("uucp"),
        QStringLiteral("proxy"), QStringLiteral("www-data"), QStringLiteral("backup"), QStringLiteral("list"),
        QStringLiteral("irc"), QStringLiteral("nobody"), QStringLiteral("messagebus"), QStringLiteral("avahi"),
        QStringLiteral("sshd"), QStringLiteral("systemd-network"), QStringLiteral("systemd-resolve"),
        QStringLiteral("systemd-timesync"), QStringLiteral("admin"), QStringLiteral("sudo"), QStringLiteral("adm")};
    if (!nameOk.match(name).hasMatch())
        return tr("The login name: small letters, digits, - or _, starting with a letter.");
    if (reserved.contains(name))
        return tr("\"%1\" is taken by the system: choose another login name.").arg(name);
    if (password.isEmpty() && key.isEmpty())
        return tr("Give a password, an SSH key, or both.");
    if (!password.isEmpty() && (password.size() < 6 || password.size() > 200 || password.contains(QLatin1Char('\n'))
                                || password.contains(QLatin1Char('\r'))))
        return tr("The password needs at least 6 characters.");
    if (!key.isEmpty() && !keyOk.match(key).hasMatch())
        return tr("That isn't an SSH public key (one line, like: ssh-ed25519 AAAA… you@laptop).");
    return {};
}

QString Installer::setAdmin(const QString &name, const QString &password, const QString &key)
{
    const QString trimmedKey = key.trimmed();
    const QString error = checkAdmin(name.trimmed(), password, trimmedKey);
    if (!error.isEmpty())
        return error;
    m_adminName = name.trimmed();
    m_adminPassword = password;
    m_adminKey = trimmedKey;
    emit adminChanged();
    return {};
}

QString Installer::setAdminLogin(const QString &name, const QString &password)
{
    const bool same = !m_adminName.isEmpty() && name.trimmed() == m_adminName;
    return setAdmin(name, password.isEmpty() && same ? m_adminPassword : password, m_adminKey);
}

void Installer::clearAdmin()
{
    m_adminName.clear();
    m_adminPassword.clear();
    m_adminKey.clear();
    emit adminChanged();
}

bool Installer::install(const QString &diskPath)
{
    if (m_state == QLatin1String("working"))
        return false;
    bool known = false;
    QVariantMap chosen;
    for (const QVariant &d : std::as_const(m_disks))
        if (d.toMap().value(QStringLiteral("path")).toString() == diskPath) {
            known = true;
            chosen = d.toMap();
        }
    if (!known)
        return false;
    QJsonObject extra{{"disk", diskPath}};
    if (!m_adminName.isEmpty())
        extra.insert(QStringLiteral("admin"), QJsonObject{{"name", m_adminName},
                                                          {"password", m_adminPassword},
                                                          {"key", m_adminKey}});
    if (!send(QStringLiteral("install"), extra))
        return false;
    qInfo("reely: installing on %s (%s %s)%s", qPrintable(diskPath),
          qPrintable(chosen.value(QStringLiteral("kind")).toString()),
          qPrintable(chosen.value(QStringLiteral("sizeText")).toString()),
          m_adminName.isEmpty() ? ", no admin login" : qPrintable(QStringLiteral(", admin login ") + m_adminName));
    m_disk = diskPath;
    setInstall(QStringLiteral("working"), QStringLiteral("waiting"), 0, QString());
    return true;
}

bool Installer::restart()
{
    if (m_state == QLatin1String("working"))
        return false;
    // The installer may still be busy with a disk list: that's harmless.
    m_pendingAction.clear();
    return send(QStringLiteral("reboot"), {});
}

void Installer::clear()
{
    if (m_state == QLatin1String("working"))
        return;
    setInstall(QString(), QString(), 0, QString());
}

void Installer::setInstall(const QString &state, const QString &step, int percent, const QString &message)
{
    if (state == m_state && step == m_step && percent == m_percent && message == m_message)
        return;
    m_state = state;
    m_step = step;
    m_percent = qBound(0, percent, 100);
    m_message = message;
    emit changed();
}

void Installer::poll()
{
    const QVariantMap status = readStatus();
    const QString action = m_pendingAction;
    auto finish = [this] {
        m_poll.stop();
        m_pendingId.clear();
        m_pendingAction.clear();
    };
    auto fail = [&](const QString &why) {
        qWarning("reely: installer (%s): %s", qPrintable(action), qPrintable(why));
        finish();
        if (action == QLatin1String("disks")) {
            m_disksError = why;
            emit disksChanged();
        } else if (action == QLatin1String("install")) {
            setInstall(QStringLiteral("failed"), m_step, m_percent, why);
        }
    };

    if (status.value(QStringLiteral("id")).toString() != m_pendingId) {
        if (m_clock.elapsed() < pickupMs())
            return;
        const QString request = installDir().filePath(QStringLiteral("inbox/request"));
        if (QFile::exists(request)) {
            QFile::remove(request);
            fail(tr("The installer on the stick didn't start."));
        } else if (m_clock.elapsed() > 3 * pickupMs()) {
            fail(tr("The installer stopped unexpectedly. You can find its log here: /var/lib/reely-install/last.log"));
        }
        return;
    }

    const QString state = status.value(QStringLiteral("state")).toString();
    const qint64 age = QDateTime::currentSecsSinceEpoch() - status.value(QStringLiteral("updated")).toLongLong();
    if (state == QLatin1String("working")) {
        if (age > kSilentSecs)
            fail(tr("The installer has stopped responding. You can find its log here: /var/lib/reely-install/last.log"));
        else if (action == QLatin1String("install"))
            setInstall(state, status.value(QStringLiteral("step")).toString(),
                       status.value(QStringLiteral("percent")).toInt(), QString());
        return;
    }

    const QString message = status.value(QStringLiteral("message")).toString();
    if (action == QLatin1String("disks")) {
        finish();
        if (state == QLatin1String("done")) {
            m_disks = status.value(QStringLiteral("disks")).toList();
            m_disksError.clear();
        } else {
            m_disksError = message.isEmpty() ? tr("Couldn't list the disks") : message;
        }
        emit disksChanged();
    } else if (action == QLatin1String("install")) {
        if (state == QLatin1String("done")) {
            finish();
            qInfo("reely: installed on %s", qPrintable(m_disk));
            m_adminPassword.clear();   // not needed any more
            setInstall(QStringLiteral("done"), QStringLiteral("installed"), 100, QString());
        } else {
            fail(message.isEmpty() ? tr("Installing failed") : message);
        }
    } else {
        finish();
    }
}
