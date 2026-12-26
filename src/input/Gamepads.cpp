#include "Gamepads.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileSystemWatcher>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QSocketNotifier>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

constexpr int kNintendo = 0x057e, kSony = 0x054c, kMicrosoft = 0x045e;

bool bit(const unsigned char *bits, int n) { return bits[n / 8] & (1 << (n % 8)); }

// A stick counts as a direction from half way on.
int side(int value, const Gamepads::Info &info)
{
    const double middle = (double(info.min) + info.max) / 2, half = (double(info.max) - info.min) / 2;
    const double at = half > 0 ? (value - middle) / half : 0;
    return at > 0.55 ? 1 : at < -0.55 ? -1 : 0;
}

} // namespace

Gamepads::Gamepads(QObject *parent)
    : QObject(parent)
{
    // A controller's file is there a moment before reely may open it.
    m_rescan.setSingleShot(true);
    m_rescan.setInterval(300);
    connect(&m_rescan, &QTimer::timeout, this, &Gamepads::scan);
    connect(&m_repeat, &QTimer::timeout, this, [this] {
        m_repeat.setInterval(kRepeatMs);
        if (m_arrow)
            send(m_arrow, true, true);
    });
    m_leave.setSingleShot(true);
    m_leave.setInterval(kLeaveMs);
    connect(&m_leave, &QTimer::timeout, this, [this] {
        if (m_inGame)
            emit leaveGame();
    });
}

Gamepads::~Gamepads()
{
    for (Pad *pad : std::as_const(m_pads)) {
        delete pad->notifier;
        ::close(pad->fd);
        delete pad;
    }
}

void Gamepads::setWindow(QQuickWindow *window)
{
    m_window = window;
    if (m_watcher || !QDir(QStringLiteral("/dev/input")).exists())
        return;
    m_watcher = new QFileSystemWatcher({QStringLiteral("/dev/input")}, this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        m_tries = 0;
        m_told = false;
        m_rescan.start();
    });
    m_starting = true;
    scan();
    m_starting = false;
}

void Gamepads::setInGame(bool inGame)
{
    m_inGame = inGame;
    m_leave.stop();
    letGo();
}

QStringList Gamepads::names() const
{
    QStringList out;
    for (const Pad *pad : m_pads)
        out << niceName(pad->info);
    out.sort();
    return out;
}

QStringList Gamepads::cabled() const
{
    QStringList out;
    for (const Pad *pad : m_pads)
        if (!pad->info.bluetooth)
            out << niceName(pad->info);
    out.sort();
    return out;
}

QString Gamepads::niceName(const Info &info)
{
    const QString &n = info.name;
    if (info.vendor == kSony && n.contains(QLatin1String("DualSense")))
        return tr("PS5 controller");
    if (info.vendor == kSony && n.contains(QLatin1String("PLAYSTATION(R)3")))
        return tr("PS3 controller");
    if (info.vendor == kSony)
        return tr("PS4 controller");
    if (info.vendor == kNintendo && n.contains(QLatin1String("Pro Controller")))
        return tr("Switch Pro Controller");
    if (info.vendor == kMicrosoft)
        return tr("Xbox controller");
    return n.simplified().left(40);
}

QString Gamepads::leaveHint() const
{
    if (m_pads.isEmpty())
        return {};
    const int vendor = (*m_pads.cbegin())->info.vendor;
    return tr("Hold the %1 button to leave the game").arg(vendor == kSony ? QStringLiteral("PS")
        : vendor == kMicrosoft ? QStringLiteral("Xbox") : tr("Home"));
}

void Gamepads::scan()
{
    bool refused = false;
    const QStringList files = QDir(QStringLiteral("/dev/input")).entryList({QStringLiteral("event*")}, QDir::System);
    for (const QString &file : files) {
        const QString path = QStringLiteral("/dev/input/") + file;
        if (m_pads.contains(path))
            continue;
        const int fd = ::open(path.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            refused = refused || errno == EACCES;
            continue;
        }
        // A controller has the lower of the four buttons, and directions;
        // a PlayStation's touchpad and motion sensors are other files.
        unsigned char keys[KEY_MAX / 8 + 1] = {}, axes[ABS_MAX / 8 + 1] = {};
        char name[128] = {};
        input_id id = {};
        input_absinfo stick = {};
        const bool pad = ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 && bit(keys, BTN_SOUTH)
            && ::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof axes), axes) >= 0;
        ::ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        ::ioctl(fd, EVIOCGID, &id);
        if (!pad || !(bit(axes, ABS_X) || bit(axes, ABS_HAT0X) || bit(keys, BTN_DPAD_UP))
            || std::strcmp(name, "reely phone pad") == 0) {
            ::close(fd);
            continue;
        }
        Info info{QString::fromUtf8(name), id.vendor};
        info.bluetooth = id.bustype == BUS_BLUETOOTH;
        if (::ioctl(fd, EVIOCGABS(ABS_X), &stick) >= 0 && stick.maximum > stick.minimum) {
            info.min = stick.minimum;
            info.max = stick.maximum;
        }
        add(path, fd, info);
    }
    // Its rights come a moment after the file: look a few times more.
    if (refused && ++m_tries < 5)
        m_rescan.start(1000);
    else if (refused && m_pads.isEmpty() && !m_told) {
        m_told = true;
        qWarning("reely: no right to read (all of) /dev/input: is this user in the group input?");
        emit unreadable();
    }
}

void Gamepads::add(const QString &path, int fd, const Info &info)
{
    auto *pad = new Pad;
    pad->path = path;
    pad->fd = fd;
    pad->info = info;
    pad->notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(pad->notifier, &QSocketNotifier::activated, this, [this, pad] { read(pad); });
    m_pads.insert(path, pad);
    qInfo("reely: controller: %s (%04x)", qPrintable(info.name), info.vendor);
    emit changed();
    if (!m_starting)
        emit connected(niceName(info), info.vendor == kSony ? tr("Cross is OK, Circle is Back") : tr("A is OK, B is Back"));
}

void Gamepads::remove(Pad *pad)
{
    m_pads.remove(pad->path);
    pad->notifier->setEnabled(false);
    pad->notifier->deleteLater();       // maybe inside its own signal
    ::close(pad->fd);
    const QString name = niceName(pad->info);
    delete pad;
    letGo();
    emit changed();
    emit disconnected(name);
}

void Gamepads::read(Pad *pad)
{
    char buffer[64 * sizeof(input_event)];
    const ssize_t n = ::read(pad->fd, buffer, sizeof buffer);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {     // unplugged
        remove(pad);
        return;
    }
    if (n < 0)
        return;
    pad->rest.append(buffer, n);
    const qsizetype whole = pad->rest.size() / qsizetype(sizeof(input_event));
    const QByteArray events = pad->rest.left(whole * qsizetype(sizeof(input_event)));
    pad->rest.remove(0, events.size());
    for (qsizetype i = 0; i < whole; ++i) {
        input_event e;
        std::memcpy(&e, events.constData() + i * qsizetype(sizeof e), sizeof e);
        event(pad, e.type, e.code, e.value);
    }
}

void Gamepads::event(Pad *pad, int type, int code, int value)
{
    if (type == EV_SYN) {
        if (code == SYN_DROPPED) {          // some got lost: start clean
            pad->hatX = pad->hatY = pad->stickX = pad->stickY = 0;
            pad->lost = true;
            letGo();
        } else if (code == SYN_REPORT) {
            pad->lost = false;
        }
        return;
    }
    if (pad->lost)
        return;
    if (type == EV_KEY) {
        if (value != 2)
            button(pad, code, value != 0);
        return;
    }
    if (type != EV_ABS)
        return;
    switch (code) {
    case ABS_HAT0X: pad->hatX = qBound(-1, value, 1); break;
    case ABS_HAT0Y: pad->hatY = qBound(-1, value, 1); break;
    case ABS_X: pad->stickX = side(value, pad->info); break;
    case ABS_Y: pad->stickY = side(value, pad->info); break;
    default: return;
    }
    direction();
}

void Gamepads::direction()
{
    int x = 0, y = 0;
    for (const Pad *pad : std::as_const(m_pads)) {
        x = x ? x : pad->hatX ? pad->hatX : pad->stickX;
        y = y ? y : pad->hatY ? pad->hatY : pad->stickY;
    }
    const int now = m_inGame ? 0 : y < 0 ? Qt::Key_Up : y > 0 ? Qt::Key_Down : x < 0 ? Qt::Key_Left : x > 0 ? Qt::Key_Right : 0;
    // Diagonally: what it was already, while that still holds.
    const bool still = !m_inGame && ((m_arrow == Qt::Key_Up && y < 0) || (m_arrow == Qt::Key_Down && y > 0)
                                     || (m_arrow == Qt::Key_Left && x < 0) || (m_arrow == Qt::Key_Right && x > 0));
    if (still || now == m_arrow)
        return;
    if (m_arrow)
        send(std::exchange(m_arrow, 0), false);
    m_repeat.stop();
    if (now) {
        m_arrow = now;
        send(now, true);
        m_repeat.start(kRepeatDelayMs);
    }
}

void Gamepads::button(Pad *pad, int code, bool down)
{
    if (code == BTN_MODE && m_inGame) {
        if (down)
            m_leave.start();
        else
            m_leave.stop();
        return;
    }
    if (code >= BTN_DPAD_UP && code <= BTN_DPAD_RIGHT) {
        if (code == BTN_DPAD_UP || code == BTN_DPAD_DOWN)
            pad->hatY = !down ? 0 : code == BTN_DPAD_UP ? -1 : 1;
        else
            pad->hatX = !down ? 0 : code == BTN_DPAD_LEFT ? -1 : 1;
        direction();
        return;
    }
    if (m_inGame)
        return;
    if (!down) {
        if (const int key = m_down.take(code))
            send(key, false);
        return;
    }
    const bool nintendo = pad->info.vendor == kNintendo;
    switch (code) {
    // OK and Back stay down as long as the button: held they do more (RemoteInput).
    case BTN_SOUTH:
    case BTN_EAST: {
        const int key = (code == BTN_SOUTH) != nintendo ? Qt::Key_Return : Qt::Key_Escape;
        m_down.insert(code, key);
        send(key, true);
        break;
    }
    case BTN_NORTH:         // (which of the two is the upper one differs)
    case BTN_WEST: tap(Qt::Key_Menu); break;
    case BTN_START: tap(Qt::Key_MediaTogglePlayPause); break;
    case BTN_TL: tap(Qt::Key_MediaPrevious); break;
    case BTN_TR: tap(Qt::Key_MediaNext); break;
    case BTN_MODE: tap(Qt::Key_HomePage); break;
    default: break;
    }
}

// Whatever is held down isn't any more (a game starts or ends, unplugged).
void Gamepads::letGo()
{
    m_repeat.stop();
    if (m_arrow)
        send(std::exchange(m_arrow, 0), false);
    const QHash<int, int> down = std::exchange(m_down, {});
    for (const int key : down)
        send(key, false);
}

void Gamepads::send(int key, bool down, bool repeat)
{
    if (!m_window)
        return;
    QKeyEvent event(down ? QEvent::KeyPress : QEvent::KeyRelease, key, Qt::NoModifier, QString(), repeat);
    QCoreApplication::sendEvent(m_window, &event);
}
