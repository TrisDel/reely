# Tests. Enable with -DREEL_BUILD_TESTS=ON, then run: ctest --test-dir build
find_package(Qt6 REQUIRED COMPONENTS Test Qml DBus)

set(CLIENT_SOURCES
    ../src/library/LibraryClient.cpp ../src/library/LibraryClient.h
    ../src/library/Backend.cpp       ../src/library/Backend.h
    ../src/library/JellyfinBackend.cpp ../src/library/JellyfinBackend.h
    ../src/library/PlexBackend.cpp   ../src/library/PlexBackend.h
    ../src/library/Episodes.cpp      ../src/library/Episodes.h
    ../src/library/PlexLink.cpp      ../src/library/PlexLink.h
    ../src/library/MediaItem.cpp      ../src/library/MediaItem.h
    ../src/library/ItemListModel.cpp  ../src/library/ItemListModel.h
    ../src/library/HomeModel.cpp      ../src/library/HomeModel.h
    ../src/library/ItemDetails.cpp    ../src/library/ItemDetails.h
    ../src/library/DeviceProfile.cpp  ../src/library/DeviceProfile.h
    ../src/core/HardwareCaps.cpp       ../src/core/HardwareCaps.h
)

qt_add_executable(test_client test_client.cpp ${CLIENT_SOURCES})
target_include_directories(test_client PRIVATE ../src ../src/library ../src/core)
target_compile_definitions(test_client PRIVATE
    REEL_VERSION="${PROJECT_VERSION}" REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_client PRIVATE Qt6::Network Qt6::Qml Qt6::Test PkgConfig::VA)
add_test(NAME client COMMAND test_client)

qt_add_executable(test_plex test_plex.cpp ${CLIENT_SOURCES})
target_include_directories(test_plex PRIVATE ../src ../src/library ../src/core)
target_compile_definitions(test_plex PRIVATE
    REEL_VERSION="${PROJECT_VERSION}" REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_plex PRIVATE Qt6::Network Qt6::Qml Qt6::Test PkgConfig::VA)
add_test(NAME plex COMMAND test_plex)

qt_add_executable(test_remoteinput test_remoteinput.cpp
    ../src/input/RemoteInput.cpp ../src/input/RemoteInput.h
    ../src/input/RemoteControl.cpp ../src/input/RemoteControl.h
    ../src/input/Gamepads.cpp ../src/input/Gamepads.h
    ../src/core/AudioLevel.cpp ../src/core/AudioLevel.h)
target_include_directories(test_remoteinput PRIVATE ../src)
target_link_libraries(test_remoteinput PRIVATE Qt6::Quick Qt6::Test)
add_test(NAME remoteinput COMMAND test_remoteinput)
set_tests_properties(remoteinput PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

foreach(t test_client test_remoteinput)
    if(REEL_SANITIZE)
        target_compile_options(${t} PRIVATE ${REEL_SAN_FLAGS})
        target_link_options(${t} PRIVATE ${REEL_SAN_FLAGS})
    endif()
endforeach()

qt_add_executable(test_tracks test_tracks.cpp ../src/player/Tracks.cpp ../src/player/Tracks.h
    ../src/player/TrackMemory.cpp ../src/player/TrackMemory.h)
target_include_directories(test_tracks PRIVATE ../src)
target_link_libraries(test_tracks PRIVATE Qt6::Core Qt6::Test)
add_test(NAME tracks COMMAND test_tracks)
if(REEL_SANITIZE)
    target_compile_options(test_tracks PRIVATE ${REEL_SAN_FLAGS})
    target_link_options(test_tracks PRIVATE ${REEL_SAN_FLAGS})
endif()

qt_add_executable(test_profile test_profile.cpp ../src/library/DeviceProfile.cpp ../src/library/DeviceProfile.h)
target_include_directories(test_profile PRIVATE ../src ../src/core)
target_link_libraries(test_profile PRIVATE Qt6::Core Qt6::Test)
add_test(NAME profile COMMAND test_profile)

qt_add_executable(test_segments test_segments.cpp)
target_compile_definitions(test_segments PRIVATE REEL_QML_DIR="${CMAKE_SOURCE_DIR}/qml")
target_link_libraries(test_segments PRIVATE Qt6::Qml Qt6::Test)
add_test(NAME segments COMMAND test_segments)

# Installer scripts (deploy/): fake hardware, fake disks, and a full USB
# image build booted in QEMU (slow, skipped without xorriso/qemu).
add_test(NAME deploy_install COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_install.sh)
add_test(NAME deploy_choose_disk COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_choose_disk.sh)
add_test(NAME deploy_gamepad_helper COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_gamepad_helper.sh)
add_test(NAME deploy_games_helper COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_games_helper.sh)
add_test(NAME deploy_install_helper COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_install_helper.sh)
add_test(NAME deploy_update_helper COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_update_helper.sh)
add_test(NAME deploy_switch_to_package COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_switch_to_package.sh)
add_test(NAME deploy_usb_image COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/deploy/test_build_usb.sh)
set_tests_properties(deploy_usb_image PROPERTIES LABELS slow TIMEOUT 600)

qt_add_executable(test_refreshrate test_refreshrate.cpp
    ${CMAKE_SOURCE_DIR}/src/core/RefreshRate.cpp ${CMAKE_SOURCE_DIR}/src/core/DisplayMode.cpp)
target_include_directories(test_refreshrate PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/core)
target_link_libraries(test_refreshrate PRIVATE Qt6::Gui Qt6::Qml Qt6::Test)
add_test(NAME refreshrate COMMAND test_refreshrate)

qt_add_executable(test_highlights test_highlights.cpp
    ../src/highlights/HighlightCore.cpp        ../src/highlights/HighlightCore.h
    ../src/highlights/HighlightsProvider.cpp   ../src/highlights/HighlightsProvider.h)
target_include_directories(test_highlights PRIVATE ../src ../src/highlights)
target_link_libraries(test_highlights PRIVATE Qt6::Core Qt6::Qml Qt6::Network Qt6::Test)
add_test(NAME highlights COMMAND test_highlights)

qt_add_executable(test_videos test_videos.cpp
    ../src/videos/VideoSource.h ../src/videos/VideoHub.h ../src/videos/VideoHub.cpp
    ../src/videos/YouTubeSource.h ../src/videos/YouTubeSource.cpp
    ../src/videos/PeerTubeSource.h ../src/videos/PeerTubeSource.cpp ../src/videos/Listening.h ../src/videos/Listening.cpp)
target_include_directories(test_videos PRIVATE ../src)
target_compile_definitions(test_videos PRIVATE REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_videos PRIVATE Qt6::Core Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME videos COMMAND test_videos)

qt_add_executable(test_music test_music.cpp ${CLIENT_SOURCES}
    ../src/music/MusicPlayer.h ../src/music/MusicPlayer.cpp ../src/music/CoverArt.h ../src/music/CoverArt.cpp
    ../src/music/Spectrum.h ../src/music/Spectrum.cpp ../src/player/AudioOptions.h ../src/player/AudioOptions.cpp
    ../src/core/AudioLevel.h ../src/core/AudioLevel.cpp ../src/core/SleepBlocker.h ../src/core/SleepBlocker.cpp)
target_include_directories(test_music PRIVATE ../src ../src/library ../src/core ../src/music)
target_compile_definitions(test_music PRIVATE
    REEL_VERSION="${PROJECT_VERSION}" REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_music PRIVATE Qt6::Network Qt6::Qml Qt6::DBus Qt6::Test PkgConfig::VA PkgConfig::MPV)
add_test(NAME music COMMAND test_music)

qt_add_executable(test_weather test_weather.cpp ../src/weather/Weather.h ../src/weather/Weather.cpp)
target_include_directories(test_weather PRIVATE ../src)
target_compile_definitions(test_weather PRIVATE REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_weather PRIVATE Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME weather COMMAND test_weather)

qt_add_executable(test_games test_games.cpp ../src/games/GameLibrary.h ../src/games/GameLibrary.cpp
    ../src/games/BoxArt.h ../src/games/BoxArt.cpp ../src/games/GameDetails.h ../src/games/GameDetails.cpp ../src/core/AudioLevel.h ../src/core/AudioLevel.cpp
    ../src/search/Finder.h ../src/search/Finder.cpp)
target_include_directories(test_games PRIVATE ../src ../src/games)
target_link_libraries(test_games PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME games COMMAND test_games)

qt_add_executable(test_shelf test_shelf.cpp ../src/ui/AppShelf.h ../src/ui/AppShelf.cpp)
target_include_directories(test_shelf PRIVATE ../src)
target_link_libraries(test_shelf PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
add_test(NAME shelf COMMAND test_shelf)

qt_add_executable(test_outside test_outside.cpp
    ../src/apps/AppRunner.h ../src/apps/AppRunner.cpp ../src/apps/OutsideApp.h ../src/apps/OutsideApp.cpp
    ../src/videos/YouTubeSource.h ../src/videos/YouTubeSource.cpp ../src/videos/PeerTubeSource.h ../src/videos/PeerTubeSource.cpp ../src/videos/Listening.h ../src/videos/Listening.cpp
    ../src/ui/AppShelf.h ../src/ui/AppShelf.cpp
    ../src/videos/VideoSource.h ../src/videos/VideoHub.h ../src/videos/VideoHub.cpp)
qt_add_resources(test_outside "apps" PREFIX "/" BASE .. FILES ../apps/reely.ts)
target_include_directories(test_outside PRIVATE ../src)
target_compile_definitions(test_outside PRIVATE REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_outside PRIVATE Qt6::Core Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME outside COMMAND test_outside)

qt_add_executable(test_store test_store.cpp
    ../src/apps/AppStore.h ../src/apps/AppStore.cpp
    ../src/apps/AppRunner.h ../src/apps/AppRunner.cpp ../src/apps/OutsideApp.h ../src/apps/OutsideApp.cpp
    ../src/videos/YouTubeSource.h ../src/videos/YouTubeSource.cpp ../src/videos/PeerTubeSource.h ../src/videos/PeerTubeSource.cpp ../src/videos/Listening.h ../src/videos/Listening.cpp
    ../src/ui/AppShelf.h ../src/ui/AppShelf.cpp
    ../src/videos/VideoSource.h ../src/videos/VideoHub.h ../src/videos/VideoHub.cpp)
target_include_directories(test_store PRIVATE ../src)
target_link_libraries(test_store PRIVATE Qt6::Core Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME store COMMAND test_store)

qt_add_executable(test_finder test_finder.cpp ../src/search/Finder.h ../src/search/Finder.cpp)
target_include_directories(test_finder PRIVATE ../src)
target_link_libraries(test_finder PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
add_test(NAME finder COMMAND test_finder)


qt_add_executable(test_qr test_qr.cpp ../src/ui/QrCode.h ../src/ui/QrCode.cpp
    ../src/third_party/qrcodegen/qrcodegen.hpp ../src/third_party/qrcodegen/qrcodegen.cpp)
target_include_directories(test_qr PRIVATE ../src)
target_link_libraries(test_qr PRIVATE Qt6::Quick Qt6::Test)
add_test(NAME qr COMMAND test_qr)

# Keeping the computer awake while playing: against a stand-in desktop
# portal on a private session bus (skipped without dbus-run-session).
find_package(Qt6 REQUIRED COMPONENTS DBus)
qt_add_executable(test_sleep test_sleep.cpp ../src/core/SleepBlocker.h ../src/core/SleepBlocker.cpp)
target_include_directories(test_sleep PRIVATE ../src)
target_link_libraries(test_sleep PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    add_test(NAME sleep COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_sleep>)
else()
    add_test(NAME sleep COMMAND test_sleep)
endif()

# The web management interface: a live in-process server, auth, config round-trip.
if(REEL_HAVE_WEB)
    qt_add_executable(test_web test_web.cpp ../src/web/WebServer.h ../src/web/WebServer.cpp
        ../src/web/PadHub.h ../src/web/PadHub.cpp ../src/web/WebWatch.h ../src/web/WebWatch.cpp
        ../src/games/GameLibrary.h ../src/games/GameLibrary.cpp ../src/games/BoxArt.h ../src/games/BoxArt.cpp ../src/games/GameDetails.h ../src/games/GameDetails.cpp
        ../src/input/RemoteControl.h ../src/input/RemoteControl.cpp
        ../src/core/AudioLevel.h ../src/core/AudioLevel.cpp ../src/core/NowPlaying.h
        ../src/core/Installer.h ../src/core/Installer.cpp ../src/core/Updater.h ../src/core/Updater.cpp ../src/core/Power.h ../src/core/Power.cpp ../src/core/Standby.h ../src/core/Standby.cpp ../src/core/ScreensaverClips.h ../src/core/ScreensaverClips.cpp ../src/core/SoundCheck.h ../src/core/SoundCheck.cpp ../src/voice/Voice.h ../src/voice/Voice.cpp ../src/voice/VoiceWords.h ../src/voice/VoiceWords.cpp
        ../src/videos/VideoSource.h ../src/videos/VideoHub.h ../src/videos/VideoHub.cpp ../src/videos/YouTubeSource.h ../src/videos/YouTubeSource.cpp
        ../src/ui/BoxInfo.h ../src/ui/BoxInfo.cpp ../src/search/Finder.h ../src/search/Finder.cpp)
    target_include_directories(test_web PRIVATE ../src ../src/web ../src/games)
    target_compile_definitions(test_web PRIVATE REEL_VERSION="${PROJECT_VERSION}" REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}" REEL_WEB
        REEL_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_link_libraries(test_web PRIVATE Qt6::Core Qt6::Network Qt6::Quick Qt6::HttpServer Qt6::WebSockets Qt6::Test)
    # The page is a resource of the reely target; the test binary needs its own copy.
    qt_add_resources(test_web "webui" PREFIX "/" BASE .. FILES ../web/index.html ../web/watch.html ../web/hls.js)
    add_test(NAME web COMMAND test_web)
    set_tests_properties(web PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# These keep their things in the same test folder: one at a time.
set_tests_properties(videos outside store PROPERTIES RESOURCE_LOCK videosjson)

# Bluetooth, against a stand-in for BlueZ on a private session bus.
qt_add_executable(test_bluetooth test_bluetooth.cpp fake_bluez.h ../src/input/Bluetooth.h ../src/input/Bluetooth.cpp
    ../src/core/Prefs.h ../src/core/Prefs.cpp)
target_include_directories(test_bluetooth PRIVATE ../src)
target_link_libraries(test_bluetooth PRIVATE Qt6::Core Qt6::DBus Qt6::Qml Qt6::Test)
if(DBUS_RUN_SESSION)
    add_test(NAME bluetooth COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_bluetooth>)
else()
    add_test(NAME bluetooth COMMAND test_bluetooth)
endif()
qt_add_executable(fake_bluez fake_bluez.cpp fake_bluez.h)
target_link_libraries(fake_bluez PRIVATE Qt6::Core Qt6::DBus)

# Voice control: what's meant, and the way from the button to doing it, with a
# stand-in for the program that listens (the real one: .github/workflows/voice.yml).
qt_add_executable(test_voice test_voice.cpp ../src/voice/Voice.h ../src/voice/Voice.cpp ../src/voice/VoiceWords.h ../src/voice/VoiceWords.cpp)
target_include_directories(test_voice PRIVATE ../src)
target_compile_definitions(test_voice PRIVATE REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_voice PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
add_test(NAME voice COMMAND test_voice)

qt_add_executable(test_moments test_moments.cpp ../src/moments/Moments.h ../src/moments/Moments.cpp ../src/moments/MomentsFolder.h ../src/moments/MomentsFolder.cpp ../src/moments/MomentsPlaces.h ../src/moments/MomentsPlaces.cpp)
target_include_directories(test_moments PRIVATE ../src)
target_compile_definitions(test_moments PRIVATE REEL_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_moments PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME moments COMMAND test_moments)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME share-helper COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/share_helper_test.py)
endif()
