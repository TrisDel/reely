#include "RefreshRate.h"

#include <QRegularExpression>
#include <cmath>

namespace RefreshRate {

QString Mode::toString() const
{
    return QStringLiteral("%1x%2@%3Hz").arg(width).arg(height).arg(mHz / 1000.0, 0, 'f', 3);
}

std::optional<Mode> Output::current() const
{
    for (const Mode &m : modes)
        if (m.current)
            return m;
    return std::nullopt;
}

QList<Output> parseWlrRandr(const QString &text)
{
    // HDMI-A-1 "LG Electronics LG TV SSCR2 0x01010101 (HDMI-A-1)"
    //   Enabled: yes
    //   Modes:
    //     3840x2160 px, 60.000000 Hz (preferred, current)
    static const QRegularExpression head(QStringLiteral(R"(^(\S+)(?:\s+".*")?\s*$)"));
    static const QRegularExpression mode(
        QStringLiteral(R"(^\s+(\d+)x(\d+) px(?:, ([\d.]+) Hz)?(?: \((.*)\))?\s*$)"));
    QList<Output> outputs;
    bool inModes = false;
    for (const QString &line : text.split('\n')) {
        if (line.trimmed().isEmpty())
            continue;
        if (!line.startsWith(' ')) {
            const auto m = head.match(line);
            if (m.hasMatch())
                outputs.append(Output{m.captured(1), false, {}});
            inModes = false;
            continue;
        }
        if (outputs.isEmpty())
            continue;
        Output &out = outputs.last();
        const QString t = line.trimmed();
        if (t.startsWith(QLatin1String("Enabled:"))) {
            out.enabled = t.endsWith(QLatin1String("yes"));
            inModes = false;
        } else if (t == QLatin1String("Modes:")) {
            inModes = true;
        } else if (inModes) {
            const auto m = mode.match(line);
            if (!m.hasMatch()) {
                inModes = false; // the next property ("Position: ...")
                continue;
            }
            const QString flags = m.captured(4);
            out.modes.append(Mode{m.captured(1).toInt(), m.captured(2).toInt(),
                                  int(std::lround(m.captured(3).toDouble() * 1000)),
                                  flags.contains(QLatin1String("current")),
                                  flags.contains(QLatin1String("preferred"))});
        }
    }
    return outputs;
}

namespace {

// How well a refresh shows a frame rate: the multiple (1, 2, 3...) when
// every frame is shown equally long, within `tolerance` (relative).
int multipleOf(int mHz, double fps, double tolerance)
{
    if (mHz <= 0)
        return 0;
    const double hz = mHz / 1000.0;
    const long n = std::lround(hz / fps);
    if (n < 1)
        return 0;
    return std::abs(hz - n * fps) / hz <= tolerance ? int(n) : 0;
}

constexpr double kExact = 0.0005; // 0.05%: 23.976 vs 23.976023..., 59.94 vs 59.9401
constexpr double kNear = 0.0015;  // 0.15%: 24.000 for 23.976
constexpr int kMaxMHz = 60500;    // don't go to 100/120 Hz modes

} // namespace

std::optional<Mode> choose(const QList<Mode> &modes, const Mode &current, double fps)
{
    if (!(fps >= 10 && fps <= 120) || current.mHz <= 0)
        return std::nullopt;
    if (multipleOf(current.mHz, fps, kExact))
        return std::nullopt; // already right

    for (double tolerance : {kExact, kNear}) {
        std::optional<Mode> best;
        for (const Mode &m : modes) {
            if (m.width != current.width || m.height != current.height || m.mHz > kMaxMHz)
                continue;
            if (!multipleOf(m.mHz, fps, tolerance))
                continue;
            if (!best || m.mHz > best->mHz)
                best = m;
        }
        if (best) {
            // Near isn't worth a switch if the current mode is near too.
            if (tolerance == kNear && multipleOf(current.mHz, fps, kNear))
                return std::nullopt;
            return best;
        }
    }
    return std::nullopt;
}

std::optional<Mode> uiMode(const QList<Mode> &modes, const Mode &current, const QString &setting)
{
    const QString want = setting.trimmed().toLower();
    if (want == QLatin1String("keep") || modes.isEmpty())
        return std::nullopt;
    const Mode *best = nullptr;
    // Closer to 60 Hz is better; 60 beats 59.94 (and 120 loses to 60).
    auto better = [](const Mode &a, const Mode &b, int target) {
        return std::abs(a.mHz - target) < std::abs(b.mHz - target);
    };
    static const QRegularExpression size(QStringLiteral("^(\\d+)x(\\d+)(?:@([\\d.]+)(?:hz)?)?$"));
    if (const auto m = size.match(want); m.hasMatch()) {
        const int w = m.captured(1).toInt(), h = m.captured(2).toInt();
        const int target = m.captured(3).isEmpty() ? 60000 : int(m.captured(3).toDouble() * 1000 + 0.5);
        for (const Mode &mode : modes)
            if (mode.width == w && mode.height == h && (!best || better(mode, *best, target)))
                best = &mode;
    } else {
        // "auto" (or anything not understood).
        if (current.mHz >= 49000)
            return std::nullopt;
        for (const Mode &mode : modes) {
            if (mode.mHz < 49000 || mode.mHz > 61000)
                continue;
            const qint64 area = qint64(mode.width) * mode.height;
            const qint64 bestArea = best ? qint64(best->width) * best->height : -1;
            if (!best || area > bestArea || (area == bestArea && better(mode, *best, 60000)))
                best = &mode;
        }
    }
    if (!best || *best == current)
        return std::nullopt;
    return *best;
}

} // namespace RefreshRate
