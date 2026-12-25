#pragma once

class Finder;
class GameLibrary;
class HighlightsProvider;
class LibraryClient;
class MusicPlayer;
class VideoHub;

// Everything that can be searched, in the order of the tiles.
void addFinderSources(Finder *finder, LibraryClient *library, HighlightsProvider *highlights, GameLibrary *games,
                      VideoHub *videos, MusicPlayer *music);
