#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Updates for the box: a newer reely from its signed repository, and
// Debian's own updates. One instance, the QML singleton `Updater`, also
// used by the web page and the phone app (/api/update).
//
// The work is the updater's (deploy/reely-update-helper, root, started by
// reely-update.path): reely drops a request into /var/lib/reely-update/inbox
// (REEL_UPDATE_DIR in tests) and follows status.json there, which the daily
// check (reely-update-check.timer) writes too. Installing updates the reely
// package as well, which restarts reely: the new one reads how it went.
class Updater : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The updater is set up on this box (else: nothing to show).
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QString current READ current NOTIFY changed)       // reely's version
    Q_PROPERTY(QString available READ available NOTIFY changed)   // a newer reely, or ""
    Q_PROPERTY(QString notes READ notes NOTIFY changed)           // what's new in it
    Q_PROPERTY(int others READ others NOTIFY changed)             // other (Debian) updates
    Q_PROPERTY(bool any READ any NOTIFY changed)                  // anything to install
    Q_PROPERTY(bool reboot READ reboot NOTIFY changed)            // restart the box to finish
    Q_PROPERTY(qint64 checked READ checked NOTIFY changed)        // when last looked (epoch s)
    // "" | checking | working | done | failed (this box's latest request)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // Just updated (reely started again after installing), for a note on
    // the home screen: the version it's now.
    Q_PROPERTY(QString justUpdated READ justUpdated NOTIFY changed)

public:
    explicit Updater(QObject *parent = nullptr);
    ~Updater() override;

    bool supported() const { return m_supported; }
    QString current() const;
    QString available() const { return m_status.value(QStringLiteral("available")).toString(); }
    QString notes() const { return m_status.value(QStringLiteral("notes")).toString(); }
    int others() const { return m_status.value(QStringLiteral("others")).toInt(); }
    bool any() const { return !available().isEmpty() || others() > 0; }
    // A restart is still needed: not once the box runs the new kernel (or,
    // for a note from before "bootInto", has started again since).
    bool reboot() const;
    qint64 checked() const { return m_status.value(QStringLiteral("checked")).toLongLong(); }
    QString state() const;
    QString step() const { return m_status.value(QStringLiteral("step")).toString(); }
    int percent() const { return m_status.value(QStringLiteral("percent")).toInt(); }
    QString message() const;
    QString justUpdated() const { return m_justUpdated; }

    QVariantMap status() const;

    Q_INVOKABLE bool check();
    Q_INVOKABLE bool install();
    Q_INVOKABLE bool restartBox();
    // Switch the box off (through the updater's helper, as root). Says so
    // first (aboutToShutDown: the player stops, so its place is saved),
    // then asks two seconds later. Refused while updates install.
    Q_INVOKABLE bool shutDownBox();
    Q_INVOKABLE void dismissJustUpdated();

    // The helper's other jobs ("sound", "admin": see reely-update-helper),
    // answered in answer.json, not in the update status. Returns the
    // request's id (answered() comes with it within a minute), or an
    // empty string when the helper isn't there or is busy with updates.
    QString ask(const QString &action, const QJsonObject &fields);
    QJsonObject lastAnswer() const { return m_answer; }   // all of it, during answered()

signals:
    void changed();
    void answered(const QString &id, bool ok, const QString &message);
    void aboutToShutDown();
    void shutDownFailed();

private:
    bool send(const QString &action, bool overCheck = false);
    void read();

    bool m_supported = false;
    bool m_shuttingDown = false;
    QVariantMap m_status;
    QString m_pendingId;
    QString m_pendingAction;
    QString m_error;               // a request that never got going
    QString m_justUpdated;
    QElapsedTimer m_clock;
    QTimer m_poll;
    QString m_askId;
    QJsonObject m_answer;
    QElapsedTimer m_askClock;
    QTimer m_askPoll;
};
