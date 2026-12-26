#include "SoundCheck.h"

#include "AudioLevel.h"
#include "Updater.h"

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>

namespace {

QString readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QString envOr(const char *name, const QString &fallback)
{
    const QString v = qEnvironmentVariable(name);
    return v.isEmpty() ? fallback : v;
}

} // namespace

SoundCheck::SoundCheck(Updater *updater, QObject *parent)
    : QObject(parent)
    , m_asound(envOr("REEL_ASOUND", QStringLiteral("/proc/asound")))
    , m_asoundConf(envOr("REEL_ASOUND_CONF", QStringLiteral("/etc/asound.conf")))
{
    if (updater)
        setUpdater(updater);
}

void SoundCheck::setUpdater(Updater *updater)
{
    m_updater = updater;
    connect(m_updater, &Updater::answered, this, [this](const QString &id, bool ok, const QString &message) {
            if (id != m_useId)
                return;
            m_useId.clear();
            m_use.insert(QStringLiteral("state"), ok ? QStringLiteral("done") : QStringLiteral("failed"));
            m_use.insert(QStringLiteral("message"), message);
            if (ok) {
                // An [audio] device in reely.conf would still win over the new
                // asound.conf: the choice made here replaces it.
                QSettings().remove(QStringLiteral("audio/device"));
                qInfo("reely: sound: %s; restarting so the players use it", qPrintable(message));
                QTimer::singleShot(1500, this, &SoundCheck::restartRequested);
            }
            emit changed();
        });
}

QList<SoundCheck::Output> SoundCheck::outputs() const
{
    QHash<int, QPair<QString, QString>> cards; // index -> (id, name)
    static const QRegularExpression cardLine(QStringLiteral("^\\s*(\\d+) \\[(\\S+)\\s*\\]: (.*)$"));
    for (const QString &line : readAll(m_asound + QStringLiteral("/cards")).split(QLatin1Char('\n'))) {
        const auto m = cardLine.match(line);
        if (m.hasMatch()) {
            QString name = m.captured(3).trimmed();
            const int dash = name.indexOf(QStringLiteral(" - "));
            cards.insert(m.captured(1).toInt(), {m.captured(2), dash >= 0 ? name.mid(dash + 3) : name});
        }
    }
    QList<Output> out;
    static const QRegularExpression pcmLine(QStringLiteral("^(\\d+)-(\\d+): ([^:]*):"));
    static const QRegularExpression hdmi(QStringLiteral("(^|[^a-z])(hdmi|dp|displayport)([^a-z]|$)"),
                                         QRegularExpression::CaseInsensitiveOption);
    for (const QString &line : readAll(m_asound + QStringLiteral("/pcm")).split(QLatin1Char('\n'))) {
        const auto m = pcmLine.match(line);
        const int index = m.captured(1).toInt();
        if (!m.hasMatch() || !line.contains(QLatin1String("playback")) || !cards.contains(index))
            continue;
        const QString name = m.captured(3).trimmed();
        out.append({index, cards.value(index).first, cards.value(index).second, m.captured(2).toInt(), name,
                    hdmi.match(name).hasMatch()});
    }
    return out;
}

const SoundCheck::Output *SoundCheck::find(const QList<Output> &list, const QString &card, int dev) const
{
    for (const Output &o : list)
        if (o.card == card && o.dev == dev)
            return &o;
    return nullptr;
}

// Where the sound goes now: {how: config|asound|default, card, dev, device}.
QVariantMap SoundCheck::current() const
{
    const QVariant v = QSettings().value(QStringLiteral("audio/device"));
    const QString device = (v.typeId() == QMetaType::QStringList ? v.toStringList().join(QLatin1Char(','))
                                                                 : v.toString()).trimmed();
    static const QRegularExpression hw(QStringLiteral("hw:CARD=([A-Za-z0-9_]+),DEV=(\\d+)"));
    if (!device.isEmpty()) {
        const auto m = hw.match(device);
        return {{"how", QStringLiteral("config")}, {"device", device},
                {"card", m.hasMatch() ? m.captured(1) : QString()}, {"dev", m.hasMatch() ? m.captured(2).toInt() : -1}};
    }
    const QString conf = readAll(m_asoundConf);
    const auto m = hw.match(conf);
    if (m.hasMatch())
        return {{"how", QStringLiteral("asound")}, {"card", m.captured(1)}, {"dev", m.captured(2).toInt()}};
    // No file (or not one of ours): ALSA's default, the first card's first output.
    const QList<Output> list = outputs();
    for (const Output &o : list)
        if (o.index == 0)
            return {{"how", QStringLiteral("default")}, {"card", o.card}, {"dev", o.dev}};
    return {{"how", QStringLiteral("default")}, {"card", QString()}, {"dev", -1}};
}

QVariantMap SoundCheck::status() const
{
    const QList<Output> list = outputs();
    const QVariantMap now = current();

    // Which cards have a TV on them (and its name), from their HDMI ELDs.
    QHash<int, QString> tvs;
    for (const Output &o : list) {
        if (tvs.contains(o.index))
            continue;
        const QDir dir(m_asound + QStringLiteral("/card%1").arg(o.index));
        for (const QString &eld : dir.entryList({QStringLiteral("eld*")}, QDir::Files | QDir::System)) {
            const QString text = readAll(dir.filePath(eld));
            if (!QRegularExpression(QStringLiteral("monitor_present\\s+1")).match(text).hasMatch())
                continue;
            const auto name = QRegularExpression(QStringLiteral("monitor_name\\s+(.*)")).match(text);
            tvs.insert(o.index, name.hasMatch() ? name.captured(1).trimmed() : QStringLiteral("a TV"));
            break;
        }
    }

    QVariantList outs;
    for (const Output &o : list) {
        outs.append(QVariantMap{
            {"card", o.card}, {"cardName", o.cardName}, {"dev", o.dev}, {"name", o.name}, {"hdmi", o.hdmi},
            {"tv", o.hdmi && tvs.contains(o.index) ? tvs.value(o.index) : QString()},
            {"current", now.value("card").toString() == o.card && now.value("dev").toInt() == o.dev},
        });
    }
    QVariantList tvList;
    for (auto it = tvs.cbegin(); it != tvs.cend(); ++it) {
        QString card;
        for (const Output &o : list)
            if (o.index == it.key())
                card = o.cardName;
        tvList.append(QVariantMap{{"name", it.value()}, {"cardName", card}});
    }
    const AudioLevel *level = AudioLevel::instance();
    QVariantMap out{
        {"volume", level->volume()},
        {"muted", level->muted()},
        {"now", now},
        {"outputs", outs},
        {"tvs", tvList},
        {"canUse", m_updater && m_updater->supported()},
    };
    if (!m_test.isEmpty())
        out.insert(QStringLiteral("test"), m_test);
    if (!m_use.isEmpty())
        out.insert(QStringLiteral("use"), m_use);
    return out;
}

QString SoundCheck::test(const QString &card, int dev)
{
    const QList<Output> list = outputs();
    if (!find(list, card, dev))
        return QStringLiteral("there's no such sound output");
    if (m_test.value(QStringLiteral("state")) == QLatin1String("playing"))
        return QStringLiteral("a test sound is playing");
    if (!m_tone)
        return QStringLiteral("test sounds aren't available here");
    // The output in use goes through the mixer like films do (its hardware
    // may be held by it); any other one straight to its hardware.
    const QVariantMap now = current();
    const bool inUse = now.value("how") != QLatin1String("config") && now.value("card").toString() == card
        && now.value("dev").toInt() == dev;
    const QString device = inUse ? QStringLiteral("alsa/default")
                                 : QStringLiteral("alsa/plughw:CARD=%1,DEV=%2").arg(card).arg(dev);
    m_test = {{"card", card}, {"dev", dev}, {"state", QStringLiteral("playing")}};
    qInfo("reely: sound: test tone on %s", qPrintable(device));
    QPointer<SoundCheck> self(this);
    m_tone(device, [self, card, dev](const QString &error) {
        if (!self || self->m_test.value("card") != card || self->m_test.value("dev").toInt() != dev)
            return;
        self->m_test.insert(QStringLiteral("state"), error.isEmpty() ? QStringLiteral("done") : QStringLiteral("failed"));
        if (!error.isEmpty()) {
            self->m_test.insert(QStringLiteral("error"), error);
            qWarning("reely: sound: test tone failed: %s", qPrintable(error));
        }
        emit self->changed();
    });
    emit changed();
    return {};
}

QString SoundCheck::use(const QString &card, int dev)
{
    const QList<Output> list = outputs();
    if (!find(list, card, dev))
        return QStringLiteral("there's no such sound output");
    if (!m_updater || !m_updater->supported())
        return QStringLiteral("this box can't change it from here (no updater helper)");
    if (!m_useId.isEmpty())
        return QStringLiteral("still changing it");
    const QString id = m_updater->ask(QStringLiteral("sound"), QJsonObject{{"card", card}, {"dev", dev}});
    if (id.isEmpty())
        return QStringLiteral("the box is busy with updates; try again in a moment");
    m_useId = id;
    m_use = {{"card", card}, {"dev", dev}, {"state", QStringLiteral("working")}};
    emit changed();
    return {};
}

void SoundCheck::unmute()
{
    AudioLevel *level = AudioLevel::instance();
    if (level->volume() < 30)
        level->setVolume(70); // also unmutes
    else
        level->setMuted(false);
}
