#pragma once

#include <QString>
#include <functional>

class Finder;
class GameLibrary;
class HighlightsProvider;
class LibraryClient;
class MusicPlayer;
class VideoHub;

// Everything that can be searched. isOn: is this app on the home screen.
void addFinderSources(Finder *finder, LibraryClient *library, HighlightsProvider *highlights, GameLibrary *games,
                      VideoHub *videos, MusicPlayer *music, std::function<bool(const QString &)> isOn);
