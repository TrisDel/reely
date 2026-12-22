#include "Tracks.h"

#include <QLocale>
#include <QRegularExpression>

namespace {

QLocale::Language toLanguage(const QString &code)
{
    const QString c = code.trimmed().toLower();
    if (c.isEmpty() || c == QLatin1String("und") || c == QLatin1String("unk")
        || c == QLatin1String("mis") || c == QLatin1String("zxx"))
        return QLocale::AnyLanguage;
    // ISO 639-1 ("nl"), 639-2/T ("nld"), 639-2/B ("dut") and 639-3 all work.
    // Tags like "en-US" or "pt-BR" use the part before the dash.
    const QLocale::Language lang = QLocale::codeToLanguage(QStringView(c).left(c.indexOf('-') < 0 ? c.size() : c.indexOf('-')));
    return lang == QLocale::C ? QLocale::AnyLanguage : lang;
}

QString codecName(const QString &codec, const QString &title)
{
    const QString c = codec.toLower();
    if (title.contains(QLatin1String("Atmos"), Qt::CaseInsensitive))
        return QStringLiteral("Dolby Atmos");
    if (c == QLatin1String("truehd")) return QStringLiteral("Dolby TrueHD");
    if (c == QLatin1String("eac3")) return QStringLiteral("Dolby Digital+");
    if (c == QLatin1String("ac3")) return QStringLiteral("Dolby Digital");
    if (c.startsWith(QLatin1String("dts"))) return QStringLiteral("DTS");
    if (c == QLatin1String("aac")) return QStringLiteral("AAC");
    if (c == QLatin1String("flac")) return QStringLiteral("FLAC");
    if (c == QLatin1String("opus")) return QStringLiteral("Opus");
    if (c == QLatin1String("mp3")) return QStringLiteral("MP3");
    if (c.startsWith(QLatin1String("pcm"))) return QStringLiteral("PCM");
    if (c == QLatin1String("subrip") || c == QLatin1String("srt")) return QStringLiteral("SRT");
    if (c == QLatin1String("ass") || c == QLatin1String("ssa")) return QStringLiteral("ASS");
    if (c == QLatin1String("hdmv_pgs_subtitle") || c == QLatin1String("pgssub")) return QStringLiteral("PGS");
    if (c == QLatin1String("dvd_subtitle") || c == QLatin1String("dvdsub")) return QStringLiteral("VobSub");
    if (c == QLatin1String("webvtt")) return QStringLiteral("WebVTT");
    if (c == QLatin1String("mov_text")) return QStringLiteral("Text");
    return codec.toUpper();
}

QString channelName(int ch)
{
    switch (ch) {
    case 0: return {};
    case 1: return QStringLiteral("Mono");
    case 2: return QStringLiteral("Stereo");
    case 6: return QStringLiteral("5.1");
    case 8: return QStringLiteral("7.1");
    default: return QStringLiteral("%1 ch").arg(ch);
    }
}

bool isCommentary(const MediaTrack &t)
{
    return t.title.contains(QLatin1String("comment"), Qt::CaseInsensitive);
}

} // namespace

// ---------------------------------------------------------------------------

QString MediaTrack::languageName() const
{
    const QLocale::Language l = toLanguage(lang);
    return l == QLocale::AnyLanguage ? QStringLiteral("Unknown") : QLocale::languageToString(l);
}

QString MediaTrack::detail() const
{
    QStringList parts;
    // A title that only repeats the language ("English") adds nothing, and
    // for an external file without a title mpv uses the file name
    // ("Stream.srt" on Jellyfin), which is noise too.
    static const QRegularExpression fileName(QStringLiteral("\\.(srt|ass|ssa|vtt|sub|sup|idx|smi)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (!title.isEmpty() && !sameLanguageTitle(title) && !(external && fileName.match(title).hasMatch()))
        parts << title;
    if (type == QLatin1String("audio")) {
        const QString c = codecName(codec, title);
        if (!title.contains(c, Qt::CaseInsensitive))
            parts << c;
        const QString ch = channelName(channels);
        if (!ch.isEmpty() && !title.contains(ch))
            parts << ch;
    } else {
        if (forced && !title.contains(QLatin1String("forced"), Qt::CaseInsensitive))
            parts << QStringLiteral("Forced");
        if (hearingImpaired && !title.contains(QLatin1String("SDH"), Qt::CaseInsensitive))
            parts << QStringLiteral("SDH");
        parts << codecName(codec, QString());
    }
    if (external)
        parts << QStringLiteral("External");
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

bool MediaTrack::sameLanguageTitle(const QString &t) const
{
    return t.compare(languageName(), Qt::CaseInsensitive) == 0;
}

QVariantMap MediaTrack::toVariantMap() const
{
    return {
        {"id", id}, {"type", type}, {"label", languageName()}, {"detail", detail()},
        {"lang", lang}, {"title", title}, {"forced", forced}, {"selected", selected},
    };
}

// ---------------------------------------------------------------------------

TrackPreferences TrackPreferences::fromVariantMap(const QVariantMap &m)
{
    TrackPreferences p;
    p.audioLanguage = m.value("audioLanguage").toString();
    p.subtitleLanguage = m.value("subtitleLanguage").toString();
    p.playDefaultAudioTrack = m.value("playDefaultAudioTrack", true).toBool();
    const QString mode = m.value("subtitleMode").toString();
    if (mode == QLatin1String("Always")) p.subtitleMode = SubtitleMode::Always;
    else if (mode == QLatin1String("OnlyForced")) p.subtitleMode = SubtitleMode::OnlyForced;
    else if (mode == QLatin1String("None")) p.subtitleMode = SubtitleMode::None;
    else if (mode == QLatin1String("Smart")) p.subtitleMode = SubtitleMode::Smart;
    else p.subtitleMode = SubtitleMode::Default;
    return p;
}

QVariantMap TrackPreferences::toVariantMap() const
{
    static const char *const modes[] = {"Default", "Always", "OnlyForced", "None", "Smart"};
    return {
        {"audioLanguage", audioLanguage},
        {"subtitleLanguage", subtitleLanguage},
        {"subtitleMode", QString::fromLatin1(modes[int(subtitleMode)])},
        {"playDefaultAudioTrack", playDefaultAudioTrack},
    };
}

// ---------------------------------------------------------------------------

bool Tracks::sameLanguage(const QString &a, const QString &b)
{
    const QLocale::Language la = toLanguage(a), lb = toLanguage(b);
    return la != QLocale::AnyLanguage && la == lb;
}

TrackChoice Tracks::choose(const QList<MediaTrack> &tracks, const TrackPreferences &prefs,
                           const RememberedTracks &remembered)
{
    using Mode = TrackPreferences::SubtitleMode;
    TrackChoice choice;

    QList<MediaTrack> audio, subs;
    for (const MediaTrack &t : tracks) {
        if (t.type == QLatin1String("audio")) audio << t;
        else if (t.type == QLatin1String("sub")) subs << t;
    }

    // ---- Audio --------------------------------------------------------
    const MediaTrack *chosenAudio = nullptr;
    for (const MediaTrack &t : audio)
        if (t.selected) chosenAudio = &t;

    if (!prefs.playDefaultAudioTrack && !prefs.audioLanguage.isEmpty()) {
        // Preferred language: the file's default among those, else the first
        // that isn't commentary.
        const MediaTrack *best = nullptr;
        for (const MediaTrack &t : audio) {
            if (!sameLanguage(t.lang, prefs.audioLanguage) || isCommentary(t))
                continue;
            if (!best || (t.isDefault && !best->isDefault))
                best = &t;
        }
        if (best) {
            choice.audio = best->id;
            chosenAudio = best;
        }
    }
    const QString audioLang = chosenAudio ? chosenAudio->lang : QString();

    // ---- Subtitles ----------------------------------------------------
    const QString subLang = prefs.subtitleLanguage;
    auto find = [&](auto pred) -> int {
        for (const MediaTrack &t : subs)
            if (pred(t)) return t.id;
        return TrackChoice::Off;
    };
    auto inLang = [](const MediaTrack &t, const QString &lang) {
        return !lang.isEmpty() && sameLanguage(t.lang, lang);
    };
    // A full (not forced-only) track in a language, preferring plain over SDH.
    auto fullIn = [&](const QString &lang) {
        int id = find([&](const MediaTrack &t) { return inLang(t, lang) && !t.forced && !t.hearingImpaired; });
        if (id == TrackChoice::Off)
            id = find([&](const MediaTrack &t) { return inLang(t, lang) && !t.forced; });
        return id;
    };
    auto forcedIn = [&](const QString &lang) {
        return find([&](const MediaTrack &t) { return t.forced && inLang(t, lang); });
    };

    switch (prefs.subtitleMode) {
    case Mode::None:
        choice.subtitle = TrackChoice::Off;
        break;

    case Mode::Always:
        if (!subLang.isEmpty())
            choice.subtitle = fullIn(subLang);
        if (choice.subtitle <= 0)
            choice.subtitle = find([](const MediaTrack &t) { return !t.forced; });
        break;

    case Mode::OnlyForced:
        choice.subtitle = forcedIn(subLang);
        if (choice.subtitle == TrackChoice::Off)
            choice.subtitle = forcedIn(audioLang);
        if (choice.subtitle == TrackChoice::Off && subLang.isEmpty())
            choice.subtitle = find([](const MediaTrack &t) { return t.forced && t.lang.isEmpty(); });
        break;

    case Mode::Smart:
        // Foreign audio: full subtitles in my language. Otherwise forced only.
        if (!subLang.isEmpty() && !audioLang.isEmpty() && !sameLanguage(audioLang, subLang))
            choice.subtitle = fullIn(subLang);
        if (choice.subtitle <= 0)
            choice.subtitle = forcedIn(!subLang.isEmpty() ? subLang : audioLang);
        if (choice.subtitle == TrackChoice::Off)
            choice.subtitle = forcedIn(audioLang);
        break;

    case Mode::Default: {
        // What the file asks for (default/forced flags), in my language if possible.
        auto flagged = [](const MediaTrack &t) { return t.isDefault || t.forced; };
        choice.subtitle = find([&](const MediaTrack &t) { return flagged(t) && inLang(t, subLang); });
        if (choice.subtitle == TrackChoice::Off)
            choice.subtitle = find([&](const MediaTrack &t) { return flagged(t) && inLang(t, audioLang); });
        if (choice.subtitle == TrackChoice::Off)
            choice.subtitle = find([&](const MediaTrack &t) { return t.isDefault; });
        break;
    }
    }

    // What the viewer picked last time (this film, or this series) wins.
    if (remembered.audio) {
        const int id = Tracks::find(tracks, QStringLiteral("audio"), *remembered.audio);
        if (id > 0)
            choice.audio = id;
    }
    if (remembered.subtitle) {
        const int id = Tracks::find(tracks, QStringLiteral("sub"), *remembered.subtitle);
        if (id != TrackChoice::Keep)
            choice.subtitle = id;
    }
    return choice;
}

// ---------------------------------------------------------------------------
// Remembered picks

TrackPick TrackPick::of(const MediaTrack &t)
{
    TrackPick p;
    p.lang = t.lang;
    p.title = t.title;
    p.codec = t.codec;
    p.forced = t.forced;
    p.hearingImpaired = t.hearingImpaired;
    p.external = t.external;
    return p;
}

TrackPick TrackPick::none()
{
    TrackPick p;
    p.off = true;
    return p;
}

QVariantMap TrackPick::toVariantMap() const
{
    if (off)
        return {{"off", true}};
    return {{"lang", lang}, {"title", title}, {"codec", codec}, {"forced", forced},
            {"hearingImpaired", hearingImpaired}, {"external", external}};
}

std::optional<TrackPick> TrackPick::fromVariantMap(const QVariantMap &m)
{
    if (m.isEmpty())
        return std::nullopt;
    if (m.value("off").toBool())
        return none();
    TrackPick p;
    p.lang = m.value("lang").toString();
    p.title = m.value("title").toString();
    p.codec = m.value("codec").toString();
    p.forced = m.value("forced").toBool();
    p.hearingImpaired = m.value("hearingImpaired").toBool();
    p.external = m.value("external").toBool();
    return p;
}

QVariantMap RememberedTracks::toVariantMap() const
{
    QVariantMap m;
    if (audio) m.insert("audio", audio->toVariantMap());
    if (subtitle) m.insert("subtitle", subtitle->toVariantMap());
    return m;
}

RememberedTracks RememberedTracks::fromVariantMap(const QVariantMap &m)
{
    RememberedTracks r;
    r.audio = TrackPick::fromVariantMap(m.value("audio").toMap());
    r.subtitle = TrackPick::fromVariantMap(m.value("subtitle").toMap());
    return r;
}

int Tracks::find(const QList<MediaTrack> &tracks, const QString &type, const TrackPick &pick)
{
    if (pick.off)
        return type == QLatin1String("sub") ? TrackChoice::Off : TrackChoice::Keep;
    int best = TrackChoice::Keep;
    int bestScore = -1;
    for (const MediaTrack &t : tracks) {
        if (t.type != type)
            continue;
        // The language must be the same; untagged tracks only match by title.
        if (!pick.lang.isEmpty() ? !sameLanguage(t.lang, pick.lang)
                                 : (!t.lang.isEmpty() || t.title.compare(pick.title, Qt::CaseInsensitive) != 0))
            continue;
        int score = 0;
        if (t.forced == pick.forced) score += 8;
        if (t.hearingImpaired == pick.hearingImpaired) score += 4;
        if (!pick.title.isEmpty() && t.title.compare(pick.title, Qt::CaseInsensitive) == 0) score += 2;
        if (t.external == pick.external) score += 1;
        if (t.codec == pick.codec) score += 1;
        if (score > bestScore) { // first (lowest id) wins ties
            bestScore = score;
            best = t.id;
        }
    }
    return best;
}
