#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// What somebody said, and what they want: plain functions, without a
// microphone or a screen. English only.
namespace VoiceWords {

struct App { QString key, name; };
struct Title { QString id, name, type; };          // type: "Movie" or "Series"

struct Wish {
    // "" when it isn't a command. key (arg: home, back, ok, up...), resume,
    // pause, stop, next, previous, seek (number: seconds), volume (number:
    // more or less), volumeTo, mute, unmute, open (arg: an app's key, or
    // "settings"), play and show (arg: a title as it was said), search
    // (arg: what for, app), standby, shutdown, sleep (number: minutes)
    // restart, subtitles (number: 1 on, 0 off), time, playing; next with
    // arg "episode": the next episode, not the next song.
    // play: number as Episodes::pick has it when an episode was named, or
    // kFromStart; whole: all the words, for a film that's called like that.
    QString what, arg, app;
    int number = 0;
    QString whole = {};
    bool episode = false;
    static constexpr int kFromStart = 1000001;
};

// As somebody says it: "Blade Runner 2049" is "blade runner twenty forty nine".
QString spoken(const QString &text);
// Everything reely should listen for.
QStringList phrases(const QList<App> &apps, const QList<Title> &titles);
// heard: with only those phrases in mind ("[unk]": something else). free:
// with every word there is, or empty.
Wish understand(const QString &heard, const QString &free, const QList<App> &apps);
// The title that sounds most like it, or -1.
int find(const QString &said, const QList<Title> &titles, const QString &type = {});
// "thirty five", "an hour and a half": in the unit asked for; -1: no number.
int number(const QString &words);
int minutes(const QString &words);

} // namespace VoiceWords
