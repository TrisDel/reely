#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Installing reely from its live USB stick onto the box's own disk. One
// instance, exposed to QML as the singleton `Installer`, and to the web page
// (/api/install).
//
// Only when reely runs from the stick (live: /run/live/medium is there,
// REEL_LIVE_MEDIUM in tests). The work itself is the stick's installer
// (deploy/live/reely-install-helper, run as root by reely-install.path):
// reely drops a request into its inbox, /var/lib/reely-install/inbox
// (REEL_INSTALL_DIR in tests), and follows status.json there. Requests:
// list the disks, install on one, restart the box.
//
// The admin login for the installed box (SSH, sudo) is set from the phone
// or laptop page beforehand and kept in memory only, until installing.
class Installer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool live READ live CONSTANT)
    // [{path, name, size, sizeText, kind, model, contents}]: the box's disks
    // that reely can go on (never the stick).
    Q_PROPERTY(QVariantList disks READ disks NOTIFY disksChanged)
    Q_PROPERTY(bool disksLoading READ disksLoading NOTIFY disksChanged)
    Q_PROPERTY(QString disksError READ disksError NOTIFY disksChanged)
    // Installing: state "" | working | done | failed; step waiting,
    // preparing, copying, setting up, installed; percent; message on failure.
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString disk READ disk NOTIFY changed)
    // The admin login set from the phone ("" for none).
    Q_PROPERTY(QString adminName READ adminName NOTIFY adminChanged)
    Q_PROPERTY(bool adminHasKey READ adminHasKey NOTIFY adminChanged)

public:
    explicit Installer(QObject *parent = nullptr);
    ~Installer() override;

    bool live() const { return m_live; }
    QVariantList disks() const { return m_disks; }
    bool disksLoading() const { return m_pendingAction == QLatin1String("disks"); }
    QString disksError() const { return m_disksError; }
    QString state() const { return m_state; }
    QString step() const { return m_step; }
    int percent() const { return m_percent; }
    QString message() const { return m_message; }
    QString disk() const { return m_disk; }
    QString adminName() const { return m_adminName; }
    bool adminHasKey() const { return !m_adminKey.isEmpty(); }

    // For the web page: everything above as JSON-ready values.
    QVariantMap status() const;

    // The web page's sign-in, to show on the TV while on the stick: the
    // phone needs it before it can do anything.
    Q_INVOKABLE QString webUser() const;
    Q_INVOKABLE QString webPassword() const;
    // The box's name on the network (NAME.local), for the SSH hint.
    Q_INVOKABLE QString hostName() const;

    Q_INVOKABLE void refreshDisks();
    // "" when accepted, else why not (in words for the TV or the phone).
    Q_INVOKABLE QString setAdmin(const QString &name, const QString &password, const QString &key);
    // From the TV: a name and password; an SSH key set on the phone page is
    // kept, and so is the password when it's left empty for the same name.
    Q_INVOKABLE QString setAdminLogin(const QString &name, const QString &password);
    Q_INVOKABLE void clearAdmin();
    Q_INVOKABLE bool install(const QString &diskPath);
    Q_INVOKABLE bool restart();
    Q_INVOKABLE void clear();

    // The same checks as the installer's own, for the web page's answers.
    static QString checkAdmin(const QString &name, const QString &password, const QString &key);

signals:
    void disksChanged();
    void changed();
    void adminChanged();

private:
    bool send(const QString &action, const QJsonObject &extra);
    void poll();
    void setInstall(const QString &state, const QString &step, int percent, const QString &message);
    QVariantMap readStatus() const;

    bool m_live = false;
    QVariantList m_disks;
    QString m_disksError;
    QString m_state, m_step, m_message, m_disk;
    int m_percent = 0;
    QString m_adminName, m_adminPassword, m_adminKey;
    QString m_pendingId, m_pendingAction;
    QElapsedTimer m_clock;
    QTimer m_poll;
};
