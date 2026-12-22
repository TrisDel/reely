// Automatic audio/subtitle choice and track labels.
#include <QTest>

#include <QSettings>
#include <QStandardPaths>

#include "player/TrackMemory.h"
#include "player/Tracks.h"

namespace {

MediaTrack audio(int id, const QString &lang, const QString &codec, int ch, bool def = false,
                 const QString &title = {})
{
    MediaTrack t;
    t.id = id; t.type = "audio"; t.lang = lang; t.codec = codec; t.channels = ch;
    t.isDefault = def; t.selected = def; t.title = title;
    return t;
}

MediaTrack sub(int id, const QString &lang, bool forced = false, bool def = false,
               bool sdh = false, const QString &codec = "subrip")
{
    MediaTrack t;
    t.id = id; t.type = "sub"; t.lang = lang; t.codec = codec;
    t.forced = forced; t.isDefault = def; t.hearingImpaired = sdh;
    return t;
}

TrackPreferences prefs(const QString &audioLang, const QString &subLang,
                       TrackPreferences::SubtitleMode mode, bool playDefault = false)
{
    TrackPreferences p;
    p.audioLanguage = audioLang; p.subtitleLanguage = subLang;
    p.subtitleMode = mode; p.playDefaultAudioTrack = playDefault;
    return p;
}

using Mode = TrackPreferences::SubtitleMode;

// An English film with a Dutch dub: English default, Dutch subtitles
// (full + forced), English SDH and English forced.
const QList<MediaTrack> film = {
    audio(1, "eng", "truehd", 8, true, "Dolby Atmos"),
    audio(2, "dut", "ac3", 6),
    audio(3, "eng", "aac", 2, false, "Director's Commentary"),
    sub(1, "eng", false, false, true),
    sub(2, "eng", true),
    sub(3, "nld"),
    sub(4, "nl", true),
};

} // namespace

class TestTracks : public QObject
{
    Q_OBJECT
private slots:
    void languageCodes()
    {
        QVERIFY(Tracks::sameLanguage("eng", "en"));
        QVERIFY(Tracks::sameLanguage("dut", "nld"));
        QVERIFY(Tracks::sameLanguage("nl", "dut"));
        QVERIFY(Tracks::sameLanguage("pt-BR", "por"));
        QVERIFY(!Tracks::sameLanguage("eng", "nld"));
        QVERIFY(!Tracks::sameLanguage("und", "und"));
        QVERIFY(!Tracks::sameLanguage("", ""));
    }

    void labels()
    {
        QCOMPARE(film[0].languageName(), QStringLiteral("English"));
        QCOMPARE(film[0].detail(), QStringLiteral("Dolby Atmos · 7.1"));
        QCOMPARE(film[1].languageName(), QStringLiteral("Dutch"));
        QCOMPARE(film[1].detail(), QStringLiteral("Dolby Digital · 5.1"));
        QCOMPARE(film[2].detail(), QStringLiteral("Director's Commentary · AAC · Stereo"));
        QCOMPARE(film[3].detail(), QStringLiteral("SDH · SRT"));
        QCOMPARE(film[4].detail(), QStringLiteral("Forced · SRT"));
        MediaTrack pgs = sub(9, "", false, false, false, "hdmv_pgs_subtitle");
        pgs.external = true;
        QCOMPARE(pgs.languageName(), QStringLiteral("Unknown"));
        QCOMPARE(pgs.detail(), QStringLiteral("PGS · External"));
        // mpv titles untitled external files with their file name: dropped.
        MediaTrack fromServer = sub(10, "fra");
        fromServer.external = true;
        fromServer.title = "Stream.srt";
        QCOMPARE(fromServer.detail(), QStringLiteral("SRT · External"));
        // A title that just repeats the language is dropped.
        MediaTrack named = audio(5, "eng", "eac3", 6, false, "English");
        QCOMPARE(named.detail(), QStringLiteral("Dolby Digital+ · 5.1"));
    }

    void audioPreference()
    {
        // Prefers Dutch audio.
        QCOMPARE(Tracks::choose(film, prefs("nld", "", Mode::None)).audio, 2);
        // "Play default audio track" wins over the preference.
        QCOMPARE(Tracks::choose(film, prefs("nld", "", Mode::None, true)).audio, TrackChoice::Keep);
        // English: the default track, never the commentary.
        QCOMPARE(Tracks::choose(film, prefs("en", "", Mode::None)).audio, 1);
        // Language not present: keep the file's default.
        QCOMPARE(Tracks::choose(film, prefs("fra", "", Mode::None)).audio, TrackChoice::Keep);
    }

    void subtitleModes()
    {
        // None: always off.
        QCOMPARE(Tracks::choose(film, prefs("", "nld", Mode::None)).subtitle, TrackChoice::Off);
        // Always: full Dutch subtitles.
        QCOMPARE(Tracks::choose(film, prefs("", "nld", Mode::Always)).subtitle, 3);
        // Always in English: the plain one is preferred over SDH... there is
        // none, so SDH it is (forced-only tracks are never "full" subtitles).
        QCOMPARE(Tracks::choose(film, prefs("", "eng", Mode::Always)).subtitle, 1);
        // OnlyForced: forced Dutch.
        QCOMPARE(Tracks::choose(film, prefs("", "nld", Mode::OnlyForced)).subtitle, 4);
        // OnlyForced, no Dutch forced, falls back to the audio's (English).
        QList<MediaTrack> noDutchForced = film;
        noDutchForced.removeLast();
        QCOMPARE(Tracks::choose(noDutchForced, prefs("", "nld", Mode::OnlyForced)).subtitle, 2);
    }

    void smartMode()
    {
        // English audio, I read Dutch: the audio is foreign -> full Dutch subs.
        QCOMPARE(Tracks::choose(film, prefs("eng", "nld", Mode::Smart)).subtitle, 3);
        // Dutch audio, Dutch subs preferred: same language -> forced only.
        QCOMPARE(Tracks::choose(film, prefs("nld", "nld", Mode::Smart)).subtitle, 4);
        // English audio, English subs: forced English only.
        QCOMPARE(Tracks::choose(film, prefs("eng", "eng", Mode::Smart)).subtitle, 2);
        // Nothing suitable: off.
        const QList<MediaTrack> plain = {audio(1, "eng", "aac", 2, true), sub(1, "eng")};
        QCOMPARE(Tracks::choose(plain, prefs("eng", "eng", Mode::Smart)).subtitle, TrackChoice::Off);
    }

    void defaultMode()
    {
        // No French: the forced track in the audio's language (English).
        QCOMPARE(Tracks::choose(film, prefs("", "fra", Mode::Default)).subtitle, 2);
        const QList<MediaTrack> flagged = {audio(1, "jpn", "aac", 2, true), sub(1, "eng", false, true), sub(2, "nld")};
        QCOMPARE(Tracks::choose(flagged, prefs("", "", Mode::Default)).subtitle, 1);
        const QList<MediaTrack> none = {audio(1, "eng", "aac", 2, true), sub(1, "eng")};
        QCOMPARE(Tracks::choose(none, prefs("", "", Mode::Default)).subtitle, TrackChoice::Off);
    }

    void prefsFromJellyfin()
    {
        const TrackPreferences p = TrackPreferences::fromVariantMap({
            {"audioLanguage", "eng"}, {"subtitleLanguage", "nld"},
            {"subtitleMode", "Smart"}, {"playDefaultAudioTrack", false}});
        QCOMPARE(p.subtitleMode, Mode::Smart);
        QCOMPARE(p.toVariantMap().value("subtitleMode").toString(), QStringLiteral("Smart"));
        QCOMPARE(TrackPreferences::fromVariantMap({}).subtitleMode, Mode::Default);
        QVERIFY(TrackPreferences::fromVariantMap({}).playDefaultAudioTrack);
    }

    // ---- Remembered picks ------------------------------------------------

    void rememberedSubtitlesFollowTheSeries()
    {
        // Episode 1: English audio; the viewer turns on full Dutch subtitles.
        const QList<MediaTrack> ep1 = {
            audio(1, "eng", "eac3", 6, true),
            sub(1, "nld", true), sub(2, "nld"), sub(3, "eng", false, false, true),
        };
        RememberedTracks r;
        r.subtitle = TrackPick::of(ep1[2]);
        // Episode 2 has the tracks in another order, and an extra English one.
        const QList<MediaTrack> ep2 = {
            audio(1, "eng", "eac3", 6, true),
            sub(1, "eng"), sub(2, "dut"), sub(3, "nld", true), sub(4, "eng", false, false, true),
        };
        const auto prefsOff = prefs("eng", "", Mode::None);
        QCOMPARE(Tracks::choose(ep2, prefsOff).subtitle, int(TrackChoice::Off));   // profile alone: off
        QCOMPARE(Tracks::choose(ep2, prefsOff, r).subtitle, 2);                    // remembered: full Dutch
    }

    void rememberedSdhAndForcedStayApart()
    {
        const QList<MediaTrack> tracks = {sub(1, "eng", true), sub(2, "eng"), sub(3, "eng", false, false, true)};
        QCOMPARE(Tracks::find(tracks, "sub", TrackPick::of(tracks[2])), 3); // SDH
        QCOMPARE(Tracks::find(tracks, "sub", TrackPick::of(tracks[0])), 1); // forced
        QCOMPARE(Tracks::find(tracks, "sub", TrackPick::of(tracks[1])), 2); // plain
        // Only a forced English track in this file: still English.
        QCOMPARE(Tracks::find({sub(7, "en", true)}, "sub", TrackPick::of(tracks[1])), 7);
    }

    void rememberedOffWins()
    {
        RememberedTracks r;
        r.subtitle = TrackPick::none();
        QCOMPARE(Tracks::choose(film, prefs("eng", "nld", Mode::Always), r).subtitle, int(TrackChoice::Off));
    }

    void rememberedAudio()
    {
        RememberedTracks r;
        r.audio = TrackPick::of(audio(9, "nld", "ac3", 6)); // Dutch, tagged "nld" in another file
        const TrackChoice c = Tracks::choose(film, prefs("eng", "", Mode::None), r);
        QCOMPARE(c.audio, 2); // the Dutch dub, tagged "dut" here
    }

    void rememberedLanguageMissingFallsBack()
    {
        // Picked German subtitles before; this file has none: the profile decides.
        RememberedTracks r;
        r.subtitle = TrackPick::of(sub(1, "ger"));
        const auto p = prefs("eng", "nld", Mode::Always);
        QCOMPARE(Tracks::choose(film, p, r).subtitle, Tracks::choose(film, p).subtitle);
    }

    void memoryStore()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().remove("tracks");
        RememberedTracks r;
        r.subtitle = TrackPick::of(sub(2, "nld", false, false, true, "ass"));
        r.audio = TrackPick::of(audio(1, "eng", "truehd", 8, true, "Atmos"));
        TrackMemory::save("series:abc", r);
        const RememberedTracks back = TrackMemory::load("series:abc");
        QVERIFY(back.subtitle && back.audio);
        QCOMPARE(back.subtitle->lang, QStringLiteral("nld"));
        QVERIFY(back.subtitle->hearingImpaired);
        QCOMPARE(back.audio->title, QStringLiteral("Atmos"));
        QVERIFY(TrackMemory::load("series:other").isEmpty());
        QVERIFY(TrackMemory::load("").isEmpty());

        RememberedTracks off;
        off.subtitle = TrackPick::none();
        TrackMemory::save("item:m1", off);
        QVERIFY(TrackMemory::load("item:m1").subtitle->off);

        // Only the most recently used few hundred are kept.
        for (int i = 0; i < TrackMemory::kMaxEntries + 5; ++i)
            TrackMemory::save(QStringLiteral("item:%1").arg(i), off);
        QSettings s;
        s.beginGroup("tracks");
        QCOMPARE(s.childKeys().size(), TrackMemory::kMaxEntries);
        QVERIFY(TrackMemory::load(QStringLiteral("item:%1").arg(TrackMemory::kMaxEntries + 4)).subtitle);
        QVERIFY(TrackMemory::load("series:abc").isEmpty()); // oldest, forgotten
        s.endGroup();
        QSettings().remove("tracks");
    }
};

QTEST_GUILESS_MAIN(TestTracks)
#include "test_tracks.moc"
