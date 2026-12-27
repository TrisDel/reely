#include "VoiceWords.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <vector>

namespace {

const QStringList kOnes{"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen",
                        "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
const QStringList kTens{"", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};

QString below100(int n)
{
    if (n < 20)
        return kOnes.at(n);
    return n % 10 ? kTens.at(n / 10) + QLatin1Char(' ') + kOnes.at(n % 10) : kTens.at(n / 10);
}

QString inWords(int n)
{
    if (n < 100)
        return below100(n);
    if (n >= 1000 && n < 10000) {
        if (n % 1000 == 0)
            return below100(n / 1000) + QStringLiteral(" thousand");
        if (n >= 2000 && n < 2010)
            return QStringLiteral("two thousand ") + below100(n % 100);
        if (n % 100 == 0)
            return below100(n / 100) + QStringLiteral(" hundred");
        return below100(n / 100) + (n % 100 < 10 ? QStringLiteral(" oh ") : QStringLiteral(" ")) + below100(n % 100);
    }
    if (n < 1000)
        return below100(n / 100) + QStringLiteral(" hundred") + (n % 100 ? QLatin1Char(' ') + below100(n % 100) : QString());
    return {};
}

// What people say, word for word, and what it means.
struct Said { const char *what, *arg; int number; const char *words; };
constexpr Said kSaid[] = {
    {"pause", "", 0, "pause|pause it|hold on|pause the film|pause the movie"},
    {"resume", "", 0, "play|resume|continue|go on|keep playing|play it"},
    {"stop", "", 0, "stop|stop it|stop playing|stop the film|stop the movie|stop the music"},
    {"next", "", 0, "next|next one|next song|skip"},
    {"next", "episode", 0, "next episode|the next episode|play the next episode|play next episode|watch the next episode|skip to the next episode"},
    {"restart", "", 0, "start over|start again|from the beginning|start from the beginning|go to the beginning|play from the beginning|play it again"},
    {"subtitles", "", 1, "subtitles|subtitles on|turn on subtitles|turn on the subtitles|turn the subtitles on|show subtitles|show the subtitles"},
    {"subtitles", "", 0, "subtitles off|no subtitles|turn off subtitles|turn off the subtitles|turn the subtitles off|hide the subtitles"},
    {"time", "", 0, "what time is it|what's the time"},
    {"playing", "", 0, "what's playing|what is playing|what is this|what am i watching|how long is left|how much is left"},
    {"previous", "", 0, "previous|previous one|previous song"},
    {"key", "home", 0, "home|go home|home screen"},
    {"key", "back", 0, "back|go back"},
    {"key", "ok", 0, "okay|select|select it|choose it"},
    {"key", "up", 0, "up|go up"},
    {"key", "down", 0, "down|go down"},
    {"key", "left", 0, "left|go left"},
    {"key", "right", 0, "right|go right"},
    {"key", "menu", 0, "menu|open the menu"},
    {"volume", "", 10, "volume up|louder|turn it up|make it louder"},
    {"volume", "", -10, "volume down|quieter|softer|turn it down|make it quieter"},
    {"mute", "", 0, "mute|be quiet|sound off"},
    {"unmute", "", 0, "unmute|sound on"},
    {"seek", "", -10, "rewind|go back a bit"},
    {"seek", "", 30, "forward|fast forward|skip ahead|go forward"},
    {"open", "settings", 0, "settings|open settings|open the settings|go to settings"},
    {"open", "weather", 0, "weather|the weather|what's the weather|what is the weather|how's the weather|what's the weather like|show the weather"},
    {"standby", "", 0, "standby|stand by|go to standby|go to stand by|go to sleep|sleep|good night"},
    {"shutdown", "", 0, "shut down|turn off|switch off|shut down the box|turn off the box|turn it off"},
    {"sleep", "", 0, "sleep timer off|no sleep timer|stop the sleep timer"},
};
constexpr const char *kMore = "ask|tell|open|open the|go to|start|launch|show|show me|play|watch|put on|search|search for|find|look for|search on|for|on|sleep timer|"
    "set a sleep timer for|sleep in|volume|back|go back|forward|skip|second|seconds|minute|minutes|hour|hours|half an hour|an hour|a minute|"
    "an hour and a half|one and a half hours|hundred|oh|"
    "the next episode of|next episode of|the latest episode of|the newest episode of|the last episode of|the first episode of|the latest|the newest|the first|the last|"
    "season|episode|of|from the beginning|from the start|continue|continue watching|keep watching|resume|"
    "please|can you|could you|i want to|i want to watch|i want to see|let's watch|some|some music|play some music|the volume to|set the volume to|the app";

QStringList words(const QString &text) { return text.split(QLatin1Char(' '), Qt::SkipEmptyParts); }

int distance(const QString &a, const QString &b)
{
    std::vector<int> row(size_t(b.size()) + 1);
    for (size_t j = 0; j < row.size(); ++j)
        row[j] = int(j);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = int(i);
        for (qsizetype j = 1; j <= b.size(); ++j) {
            const int above = row[size_t(j)];
            row[size_t(j)] = std::min({above + 1, row[size_t(j - 1)] + 1, diagonal + (a.at(i - 1) == b.at(j - 1) ? 0 : 1)});
            diagonal = above;
        }
    }
    return row[size_t(b.size())];
}

// Only the letters, and no "the": what makes two titles sound different.
QString core(const QString &spokenText)
{
    QStringList w = words(spokenText);
    w.removeAll(QStringLiteral("the"));
    w.removeAll(QStringLiteral("a"));
    QString out = w.join(QString());
    out.remove(QLatin1Char('\''));
    return out.isEmpty() ? QString(spokenText).remove(QLatin1Char(' ')) : out;
}

QString appSpoken(const QString &name)
{
    const QString s = VoiceWords::spoken(name);
    return s == QLatin1String("youtube") ? QStringLiteral("you tube") : s;
}

// "Can you play it, please": only what it's about.
QString withoutManners(QString said)
{
    for (bool more = true; more;) {
        more = false;
        for (const char *start : {"please ", "can you ", "could you ", "would you ", "will you ", "hey "})
            if (said.startsWith(QLatin1String(start))) {
                said = said.mid(qsizetype(qstrlen(start)));
                more = true;
            }
    }
    for (const auto &[start, instead] : {std::pair{"i want to watch ", "watch "}, std::pair{"i want to see ", "watch "}, std::pair{"let's watch ", "watch "}, std::pair{"i want to ", ""}, std::pair{"playing ", "play "}})
        if (said.startsWith(QLatin1String(start)))
            said = QLatin1String(instead) + said.mid(qsizetype(qstrlen(start)));
    // "Can you" is easily heard as something else ("game you play...").
    static const QRegularExpression asked(QStringLiteral("^(?:\\S+ ){0,2}(?:you|to) (?=(?:play|watch|open|search|continue|put on|pause|stop|turn on|turn off) )"));
    said.remove(asked);
    if (said.endsWith(QLatin1String(" please")))
        said.chop(7);
    return said;
}

// "the next episode of breaking bad", "breaking bad season two episode five":
// which one, and what's left is the series.
bool episodeIn(QString &what, int &which)
{
    // They sound the same: "season to", "episode for".
    static const QRegularExpression two(QStringLiteral("\\b(season|episode) (?:to|too)\\b")), four(QStringLiteral("\\b(season|episode) for\\b"));
    what.replace(two, QStringLiteral("\\1 two")).replace(four, QStringLiteral("\\1 four"));
    static const QRegularExpression named(QStringLiteral("^(?:the )?(next|latest|newest|last|first) (?:episode (?:of |from )(.+)|(.+) episode)$"));
    if (const auto m = named.match(what); m.hasMatch()) {
        const QString w = m.captured(1);
        which = w == QLatin1String("next") ? 0 : w == QLatin1String("first") ? 1001 : -1;
        what = m.captured(2) + m.captured(3);
        return true;
    }
    static const QString n = QStringLiteral("((?:(?:zero|one|two|three|four|five|six|seven|eight|nine|ten|eleven|twelve|thirteen|fourteen|fifteen|sixteen|seventeen|eighteen|nineteen|"
                                            "twenty|thirty|forty|fifty|sixty|seventy|eighty|ninety|hundred) ?)+)");
    static const QRegularExpression after(QStringLiteral("^(.+?) (?:season %1)?(?:episode %1)?$").arg(n)), before(QStringLiteral("^(?:season %1)?(?:episode %1)?(?:of|from) (.+)$").arg(n));
    QString title, season, episode;
    if (const auto b = before.match(what); b.hasMatch()) {
        season = b.captured(1);
        episode = b.captured(2);
        title = b.captured(3);
    } else if (const auto a = after.match(what); a.hasMatch()) {
        title = a.captured(1);
        season = a.captured(2);
        episode = a.captured(3);
    }
    if (season.isEmpty() && episode.isEmpty())
        return false;
    which = std::max(0, VoiceWords::number(season)) * 1000 + std::clamp(VoiceWords::number(episode), 0, 999);
    what = title;
    return true;
}

// The app these words name, and how many words that took (from the start).
const VoiceWords::App *appIn(const QString &said, const QList<VoiceWords::App> &apps, bool whole)
{
    const VoiceWords::App *best = nullptr;
    qsizetype longest = 0;
    for (const VoiceWords::App &a : apps)
        for (const QString &name : {VoiceWords::spoken(a.name), appSpoken(a.name), VoiceWords::spoken(a.name).split(QString(), Qt::SkipEmptyParts).join(QLatin1Char(' '))})
            if ((said == name || (!whole && said.startsWith(name + QLatin1Char(' ')))) && name.size() > longest) {
                best = &a;
                longest = name.size();
            }
    return best;
}

} // namespace

QString VoiceWords::spoken(const QString &text)
{
    QString t = text.normalized(QString::NormalizationForm_KD).toLower();
    QString plain;
    for (const QChar c : std::as_const(t)) {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        if (c == QChar(0x2019) || c == QLatin1Char('\''))
            plain += QLatin1Char('\'');
        else if (c == QLatin1Char('&') || c == QLatin1Char('+'))
            plain += QLatin1String(" and ");
        else
            plain += c.isLetterOrNumber() ? c : QLatin1Char(' ');
    }
    static const QHash<QString, QString> roman{{"ii", "two"}, {"iii", "three"}, {"iv", "four"}, {"vi", "six"}, {"vii", "seven"}, {"viii", "eight"}, {"ix", "nine"}};
    static const QRegularExpression split(QStringLiteral("([0-9]+)"));
    QStringList out;
    for (const QString &w : words(plain)) {
        if (const auto r = roman.constFind(w); r != roman.cend()) {
            out << *r;
            continue;
        }
        QString spaced = w;
        for (const QString &part : words(spaced.replace(split, QStringLiteral(" \\1 ")))) {
            bool isNumber = false;
            const int n = part.toInt(&isNumber);
            const QString said = isNumber ? inWords(n) : part;
            if (!said.isEmpty() && said != QLatin1String("'"))
                out << said;
        }
    }
    return out.join(QLatin1Char(' '));
}

QStringList VoiceWords::phrases(const QList<App> &apps, const QList<Title> &titles)
{
    QStringList out;
    for (const Said &s : kSaid)
        out += QString::fromLatin1(s.words).split(QLatin1Char('|'));
    out += QString::fromLatin1(kMore).split(QLatin1Char('|'));
    for (int n = 0; n < 20; ++n)
        out << kOnes.at(n);
    out += kTens.mid(2);
    for (const App &a : apps) {
        const QString name = spoken(a.name);
        out << name << appSpoken(a.name);
        if (name.size() <= 4 && !name.contains(QLatin1Char(' ')))
            out << name.split(QString(), Qt::SkipEmptyParts).join(QLatin1Char(' '));      // "n b a"
    }
    for (const Title &t : titles) {
        const QString whole = spoken(t.name);
        out << whole;
        // Nobody says all of "Dune: Part Two" every time.
        const qsizetype colon = t.name.indexOf(QLatin1Char(':'));
        if (colon > 3)
            out << spoken(t.name.left(colon));
    }
    out.removeAll(QString());
    QSet<QString> seen;
    out.removeIf([&](const QString &p) { return seen.contains(p) || (seen.insert(p), false); });
    return out;
}

int VoiceWords::number(const QString &text)
{
    int total = 0, part = 0;
    bool any = false;
    for (const QString &w : words(text)) {
        if (const auto n = kOnes.indexOf(w); n >= 0)
            part += int(n);
        else if (const auto t = kTens.indexOf(w); t >= 2)
            part += int(t) * 10;
        else if (w == QLatin1String("hundred") && any)
            part *= 100;
        else if (w == QLatin1String("a") || w == QLatin1String("an"))
            part += any ? 0 : 1;
        else
            continue;
        any = true;
    }
    total += part;
    return any ? total : -1;
}

int VoiceWords::minutes(const QString &text)
{
    const bool half = text.contains(QLatin1String("half"));
    if (text.contains(QLatin1String("hour"))) {
        if (text.startsWith(QLatin1String("half")))
            return 30;
        const int n = number(QString(text).remove(QStringLiteral("and a half")).remove(QStringLiteral("half")));
        return (n < 0 ? 1 : n) * 60 + (half ? 30 : 0);
    }
    return number(text);
}

VoiceWords::Wish VoiceWords::understand(const QString &heard, const QString &free, const QList<App> &apps)
{
    static const QHash<QString, const Said *> exact = [] {
        QHash<QString, const Said *> all;
        for (const Said &s : kSaid)
            for (const QString &w : QString::fromLatin1(s.words).split(QLatin1Char('|')))
                all.insert(w, &s);
        return all;
    }();
    const bool unsure = heard.contains(QLatin1String("[unk]"));
    QStringList w = words(heard);
    w.removeAll(QStringLiteral("[unk]"));
    const QString said = withoutManners(w.join(QLatin1Char(' '))), all = free.isEmpty() ? said : withoutManners(free);
    // Something unknown before a command is noise; after it, it belongs to it:
    // "play" and then a word it doesn't know isn't "play".
    if (const Said *s = !heard.endsWith(QLatin1String("[unk]")) ? exact.value(said) : nullptr)
        return {QString::fromLatin1(s->what), QString::fromLatin1(s->arg), {}, s->number};

    const auto after = [](const QString &text, std::initializer_list<const char *> starts) -> QString {
        for (const char *start : starts)
            if (const QString begin = QLatin1String(start) + QLatin1Char(' '); text.startsWith(begin))
                return text.mid(begin.size());
        return {};
    };
    if (const QString time = after(said, {"set a sleep timer for", "sleep timer", "sleep in"}); !time.isEmpty())
        if (const int m = minutes(time); m > 0)
            return {QStringLiteral("sleep"), {}, {}, std::min(m, 600)};
    const auto seconds = [](const QString &t) { const int n = number(t); return n < 0 ? -1 : t.contains(QLatin1String("minute")) ? n * 60 : t.contains(QLatin1String("hour")) ? n * 3600 : n; };
    if (const QString by = after(said, {"go back", "back", "rewind"}); !by.isEmpty() && !unsure)
        if (const int n = seconds(by); n > 0)
            return {QStringLiteral("seek"), {}, {}, -n};
    if (const QString by = after(said, {"skip ahead", "go forward", "fast forward", "forward", "skip"}); !by.isEmpty() && !unsure)
        if (const int n = seconds(by); n > 0)
            return {QStringLiteral("seek"), {}, {}, n};
    if (const QString to = after(said, {"set the volume to", "volume to", "volume"}); !to.isEmpty() && !unsure)
        if (const int n = number(to); n >= 0 && n <= 100)
            return {QStringLiteral("volumeTo"), {}, {}, n};

    // Speaking to an app ("reely": 12): "ask Radio to play jazz", "tell
    // Launches to show the next one". The rest is the app's to understand.
    // Before manners are taken off, which would leave "search for …" of
    // "ask radio to search for …".
    if (const QString what = after(w.join(QLatin1Char(' ')), {"ask", "tell"}); !what.isEmpty()) {
        if (const App *app = appIn(what, apps, false)) {
            // What comes after the app's name: from all the words when they
            // have its name too, otherwise from what was listened for.
            const auto without = [app](const QString &words) -> QString {
                for (const QString &name : {spoken(app->name), appSpoken(app->name)})
                    if (words == name || words.startsWith(name + QLatin1Char(' ')))
                        return words.mid(name.size()).trimmed();
                return QString();
            };
            // Before "manners" are taken off: "ask radio to play jazz" isn't "play jazz".
            const QString raw = free.isEmpty() ? w.join(QLatin1Char(' ')) : words(free.toLower()).join(QLatin1Char(' '));
            QString rest = without(after(raw, {"ask", "tell"}));
            if (rest.isEmpty())
                rest = without(what);
            for (const char *lead : {"to ", "for ", "about "})
                if (rest.startsWith(QLatin1String(lead)))
                    rest = rest.mid(qsizetype(qstrlen(lead)));
            return {QStringLiteral("ask"), rest.trimmed(), app->key, 0};
        }
    }
    // Searching: the app from what it listened for, the words from all there are.
    if (const QString what = after(said + QLatin1Char(' '), {"search for", "search on", "search", "find", "look for"}); !what.isNull()) {
        const App *app = appIn(what.trimmed(), apps, false);
        QString words = after(all, {"search for", "search on", "search", "find", "look for"});
        if (app) {
            // "search youtube for night trains", also when the name was misheard.
            const qsizetype f = words.indexOf(QLatin1String("for "));
            words = f >= 0 ? words.mid(f + 4) : QString();
            if (words.isEmpty() && what.trimmed().contains(QLatin1String(" for ")))
                words = what.trimmed().section(QStringLiteral(" for "), 1);
        }
        if (words.trimmed().isEmpty() && !app)
            words = what;
        return {QStringLiteral("search"), words.trimmed(), app ? app->key : QString(), 0};
    }
    for (const auto &[verb, starts] : {std::pair{"show", QStringList{"open the", "open", "go to", "start", "launch", "show me", "show"}},
                                       std::pair{"play", QStringList{"play", "watch", "put on", "continue watching", "continue", "keep watching", "resume"}}})
        for (const QString &start : starts) {
            const QString begin = start + QLatin1Char(' ');
            if (!(said + QLatin1Char(' ')).startsWith(begin))
                continue;
            QString what = said.mid(begin.size());
            if (what.isEmpty())
                what = all.startsWith(begin) ? all.mid(begin.size()) : QString();
            if (what.isEmpty())
                break;
            if (what.startsWith(QLatin1String("some ")))
                what = what.mid(5);
            if (const App *app = appIn(what, apps, true); app && !unsure)
                return {QStringLiteral("open"), app->key, {}, 0};
            Wish wish{QString::fromLatin1(verb), what, {}, 0, what};
            if (wish.what == QLatin1String("play")) {
                for (const char *end : {" from the beginning", " from the start"})
                    if (wish.arg.endsWith(QLatin1String(end))) {
                        wish.arg.chop(qsizetype(qstrlen(end)));
                        wish.number = Wish::kFromStart;
                    }
                int which = 0;
                if (episodeIn(wish.arg, which)) {
                    wish.episode = true;
                    wish.number = which;
                }
            }
            return wish;
        }
    // Just an app's name.
    if (const App *app = appIn(said, apps, true); app && !unsure)
        return {QStringLiteral("open"), app->key, {}, 0};
    // Just an episode, or just a title.
    if (QString what = said; !unsure) {
        int which = 0;
        if (episodeIn(what, which)) {
            Wish wish{QStringLiteral("play"), what, {}, which, said};
            wish.episode = true;
            return wish;
        }
    }
    if (!said.isEmpty() && !unsure)
        return {QStringLiteral("show"), said, {}, 0};
    return {};
}

int VoiceWords::find(const QString &said, const QList<Title> &titles, const QString &type)
{
    const QString want = core(said);
    if (want.size() < 2)
        return -1;
    int best = -1;
    double score = 0;
    for (qsizetype i = 0; i < titles.size(); ++i) {
        const Title &t = titles.at(i);
        if (!type.isEmpty() && t.type != type)
            continue;
        const QString name = core(spoken(t.name));
        if (name.isEmpty())
            continue;
        double s = 1.0 - double(distance(want, name)) / double(std::max(want.size(), name.size()));
        // The start of a longer title: "the lord of the rings". The shortest wins.
        if (want.size() >= 6 && name.size() > want.size() && name.startsWith(want))
            s = std::max(s, 0.95 - 0.001 * double(std::min<qsizetype>(name.size() - want.size(), 100)));
        if (s > score) {
            score = s;
            best = int(i);
        }
    }
    return score >= (want.size() < 5 ? 0.99 : 0.75) ? best : -1;
}
