cmake_minimum_required(VERSION 3.21)
project(reely VERSION 0.60.1 LANGUAGES CXX) # also in CHANGELOG.md; each release is tagged vX.Y.Z

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(REEL_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)
option(REEL_WERROR "Treat warnings in reely's own sources as errors" ON)
option(REEL_BUILD_TESTS "Build the test programs in tests/" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Quick Network OpenGL DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
pkg_check_modules(VA REQUIRED IMPORTED_TARGET libva libva-drm)

qt_standard_project_setup(REQUIRES 6.5)

# The web management UI needs Qt's HTTP server module (Debian:
# qt6-httpserver-dev). Optional: reely builds and runs fine without it.
option(REEL_WEB "Build the web management interface" ON)
# Find the module directly: a second umbrella find_package(Qt6) with extra
# components doesn't reliably pick them up on every distro's packaging.
find_package(Qt6HttpServer QUIET)
find_package(Qt6WebSockets QUIET)
if(REEL_WEB AND TARGET Qt6::HttpServer AND TARGET Qt6::WebSockets)
    set(REEL_HAVE_WEB TRUE)
elseif(REEL_WEB)
    message(STATUS "Qt6 HttpServer not found - building without the web management interface")
endif()

# reely's own C++ sources. Warnings are strict for these only, not for the
# code Qt generates (type registrations, QML cache), which we don't control.
set(REEL_SOURCES
    src/library/LibraryClient.h    src/library/LibraryClient.cpp
    src/library/Backend.h          src/library/Backend.cpp
    src/library/JellyfinBackend.h  src/library/JellyfinBackend.cpp
    src/library/PlexBackend.h      src/library/PlexBackend.cpp
    src/library/Episodes.h         src/library/Episodes.cpp
    src/library/PlexLink.h         src/library/PlexLink.cpp
    src/library/MediaItem.h        src/library/MediaItem.cpp
    src/library/ItemListModel.h    src/library/ItemListModel.cpp
    src/library/HomeModel.h        src/library/HomeModel.cpp
    src/library/ItemDetails.h      src/library/ItemDetails.cpp
    src/library/DeviceProfile.h    src/library/DeviceProfile.cpp
    src/core/HardwareCaps.h         src/core/HardwareCaps.cpp
    src/core/RefreshRate.h          src/core/RefreshRate.cpp
    src/core/DisplayMode.h          src/core/DisplayMode.cpp
    src/input/RemoteInput.h         src/input/RemoteInput.cpp
    src/input/RemoteControl.h       src/input/RemoteControl.cpp
    src/input/Gamepads.h            src/input/Gamepads.cpp
    src/input/Bluetooth.h           src/input/Bluetooth.cpp
    src/core/Prefs.h                src/core/Prefs.cpp
    src/voice/Voice.h               src/voice/Voice.cpp
    src/voice/VoiceWords.h          src/voice/VoiceWords.cpp
    src/core/AudioLevel.h           src/core/AudioLevel.cpp
    src/core/SleepBlocker.h         src/core/SleepBlocker.cpp
    src/core/NowPlaying.h
    src/player/MpvItem.h            src/player/MpvItem.cpp
    src/player/Tracks.h             src/player/Tracks.cpp
    src/player/TrackMemory.h        src/player/TrackMemory.cpp
    src/highlights/HighlightCore.h        src/highlights/HighlightCore.cpp
    src/highlights/HighlightsProvider.h   src/highlights/HighlightsProvider.cpp
    src/videos/VideoSource.h        src/videos/YouTubeSource.h
    src/videos/YouTubeSource.cpp    src/videos/VideoHub.h
    src/videos/PeerTubeSource.h     src/videos/PeerTubeSource.cpp
    src/videos/Listening.h          src/videos/Listening.cpp
    src/videos/VideoHub.cpp
    src/apps/AppRunner.h            src/apps/AppRunner.cpp
    src/apps/OutsideApp.h           src/apps/OutsideApp.cpp
    src/apps/AppStore.h             src/apps/AppStore.cpp
    src/games/GameLibrary.h         src/games/GameLibrary.cpp
    src/games/BoxArt.h              src/games/BoxArt.cpp
    src/games/GameDetails.h         src/games/GameDetails.cpp
    src/ui/QrCode.h                 src/ui/QrCode.cpp
    src/ui/BoxInfo.h                src/ui/BoxInfo.cpp
    src/ui/AppShelf.h               src/ui/AppShelf.cpp
    src/search/Finder.h             src/search/Finder.cpp
    src/search/FinderSources.h      src/search/FinderSources.cpp
    src/core/Installer.h            src/core/Installer.cpp
    src/core/Updater.h              src/core/Updater.cpp
    src/core/Power.h                src/core/Power.cpp
    src/core/Standby.h              src/core/Standby.cpp
    src/core/ScreensaverClips.h     src/core/ScreensaverClips.cpp
    src/core/SoundCheck.h           src/core/SoundCheck.cpp
    src/player/TestTone.h           src/player/TestTone.cpp
    src/player/AudioOptions.h       src/player/AudioOptions.cpp
    src/music/MusicPlayer.h         src/music/MusicPlayer.cpp
    src/music/CoverArt.h            src/music/CoverArt.cpp
    src/music/Spectrum.h            src/music/Spectrum.cpp
    src/weather/Weather.h           src/weather/Weather.cpp
    src/moments/Moments.h           src/moments/Moments.cpp
    src/moments/MomentsImages.h     src/moments/MomentsImages.cpp
    src/moments/MomentsFolder.h     src/moments/MomentsFolder.cpp
    src/moments/MomentsPlaces.h     src/moments/MomentsPlaces.cpp
)

if(REEL_HAVE_WEB)
    list(APPEND REEL_SOURCES src/web/WebServer.h src/web/WebServer.cpp src/web/PadHub.h src/web/PadHub.cpp
         src/web/LibraryApi.h src/web/WebWatch.h src/web/WebWatch.cpp src/library/PhoneLibrary.h src/library/PhoneLibrary.cpp)
endif()

qt_add_executable(reely
    src/main.cpp
    src/core/DiskCacheNamFactory.h
    # Nayuki's QR Code generator (MIT), as published: not held to reely's warnings.
    src/third_party/qrcodegen/qrcodegen.hpp src/third_party/qrcodegen/qrcodegen.cpp
)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(reely
    URI Reely
    VERSION 1.0
    SOURCES ${REEL_SOURCES}
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/LoginView.qml
        qml/AddServerView.qml
        qml/PlexSignInView.qml
        qml/HomeView.qml
        qml/AppsHome.qml
        qml/AppsView.qml
        qml/AppIcon.qml
        qml/MediaRow.qml
        qml/PosterCard.qml
        qml/Backdrop.qml
        qml/GridPage.qml
        qml/GamesView.qml
        qml/SearchView.qml
        qml/FindView.qml
        qml/FoundCard.qml
        qml/RomCard.qml
        qml/GamesGridView.qml
        qml/GamesSearchView.qml
        qml/SearchButton.qml
        qml/SearchGlass.qml
        qml/LetterKeys.qml
        qml/VideosView.qml
        qml/OutsideView.qml
        qml/OutsidePageView.qml
        qml/OutsideRows.qml
        qml/AddAppSheet.qml
        qml/VideoSearchView.qml
        qml/VideoCard.qml
        qml/MusicView.qml
        qml/MusicNowView.qml
        qml/MusicList.qml
        qml/MusicCover.qml
        qml/MusicIcon.qml
        qml/Equalizer.qml
        qml/WeatherView.qml
        qml/WeatherPlaceView.qml
        qml/WeatherIcon.qml
        qml/GamesSetupView.qml
        qml/InstallView.qml
        qml/AdminLoginForm.qml
        qml/ConnectView.qml
        qml/UpdateView.qml
        qml/DetailView.qml
        qml/DetailButton.qml
        qml/ActionMenu.qml
        qml/ServerPicker.qml
        qml/SettingsView.qml
        qml/PairSheet.qml
        qml/VoicePill.qml
        qml/ReadView.qml
    qml/AppSettingsView.qml
    qml/ScreenView.qml
    qml/NoteBanner.qml
    qml/MomentsView.qml
    qml/MomentsList.qml
    qml/MomentsViewer.qml
    qml/MomentsSettings.qml
    qml/TvForm.qml
    qml/VolumeBadge.qml
    qml/WeatherSky.qml
        qml/PeopleRow.qml
        qml/TrackPanel.qml
        qml/Screensaver.qml
        qml/PlayerView.qml
        qml/Intro.qml
        qml/segments.js
    RESOURCES
        data/controllers.txt
        icons/wide/tv.png
        icons/tile-shadow.png
        icons/wide/games.png
        icons/wide/music.png
        icons/wide/weather.png
        icons/wide/moments.png
        icons/weather/cloud.png
        icons/weather/glow.png
        icons/wide/apps.png
        icons/wide/settings.png
        icons/wide/install.png
        icons/wide/update.png
        icons/install.png
        icons/update.png
        intro/end.png
        intro/bloom.png
        intro/tile.png
        intro/ring-hot.png
        intro/ring-rest.png
        intro/play.png
        intro/spark.png
)

# The generated QML type registrations include headers by bare name.
target_include_directories(reely PRIVATE src src/library src/player src/input src/core src/highlights src/videos src/apps src/music src/weather src/moments src/web src/games src/ui src/search src/voice)
target_compile_definitions(reely PRIVATE REEL_VERSION="${PROJECT_VERSION}")
target_link_libraries(reely PRIVATE Qt6::Gui Qt6::Quick Qt6::Network Qt6::OpenGL Qt6::DBus PkgConfig::MPV PkgConfig::VA)
qt_add_resources(reely "apps" PREFIX "/" FILES
    apps/reely.ts apps/old-films/app.json apps/old-films/main.ts apps/old-films/icon.png
    data/store-key.pub data/places.qz)

if(REEL_HAVE_WEB)
    qt_add_resources(reely "webui" PREFIX "/" FILES web/index.html web/watch.html web/hls.js)
    target_link_libraries(reely PRIVATE Qt6::HttpServer Qt6::WebSockets)
    target_compile_definitions(reely PRIVATE REEL_WEB)
endif()

# --- Guardrails -------------------------------------------------------------
set(REEL_WARNINGS -Wall -Wextra -Wshadow=local -Wnon-virtual-dtor -Woverloaded-virtual)
if(REEL_WERROR)
    list(APPEND REEL_WARNINGS -Werror)
endif()
foreach(src IN LISTS REEL_SOURCES ITEMS src/main.cpp)
    if(src MATCHES "\\.cpp$")
        set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "${REEL_WARNINGS}")
    endif()
endforeach()

if(REEL_SANITIZE)
    # Run with ASAN_OPTIONS=detect_leaks=0: GPU drivers leak by design at exit.
    set(REEL_SAN_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
    target_compile_options(reely PRIVATE ${REEL_SAN_FLAGS})
    target_link_options(reely PRIVATE ${REEL_SAN_FLAGS})
endif()

if(REEL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

install(TARGETS reely RUNTIME DESTINATION bin)
install(PROGRAMS deploy/reely-voice DESTINATION libexec/reely)
