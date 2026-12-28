# reely: the full guide

Everything about reely in detail: what each screen does, the remote, every
setting, the ways to install, and how it's built. For the short version,
see the [README](../README.md).

A Jellyfin (and Plex) client for the TV, built to feel like an Apple TV: boots into an
app launcher, works with a 7-button remote, and stays out of the way while
you watch. The Jellyfin library is the main app; the other apps share
the shelf.

## What works

- **Sign-in without typing**: finds Jellyfin servers on the network (UDP
  discovery), then signs in with **Quick Connect**: a code on the TV that you
  approve on your phone. Username/password is the fallback.
- **More than one Jellyfin server**: the small server button at the top right
  of the TV home (Up from the first row) lists every server reely is signed
  in to, green when it's reachable right now, red when not; Select switches,
  hold Select removes one, "Add a server" signs in to another. The phone
  remote's settings do the same (Use / Remove / Add a server, with address,
  user and password).
- **Home**: full-screen backdrop of the focused item with title and summary;
  rows for Continue Watching (movies and shows separately), Next Up, and
  Libraries. Rows load in parallel and appear in a fixed order once they have
  content, so focus never lands on an empty row.
- **Detail pages** for movies and series: title logo (when the library has
  one), year · rating · runtime · score · genres, quality badges (4K, Dolby
  Vision / HDR10, Dolby Atmos, 5.1), summary, "Ends at 22:41", and buttons for
  Resume / From Beginning / Watched / Favorite.
- **Series**: the big button plays the next episode to watch (with resume);
  season tabs and an episode row open on that episode's season. Going down
  into the episodes slides the page up and shows each episode's summary.
- **Context menu** (hold Select): Resume / Play from Beginning, Go to Series,
  Show Details, Mark as (Un)watched, Add to / Remove from Favorites.
- **Audio & subtitles**: chosen automatically from your Jellyfin profile
  (Settings → Playback / Subtitles: preferred languages and subtitle mode,
  including Smart: full subtitles only when the audio is in another language).
  External subtitle files on the server are included. Press Down (or hold
  Select) while watching for the track panel: readable names like
  "Dutch · Dolby Digital · 5.1" or "English · Forced · PGS". What you pick
  there is remembered: per film, and per series for all its episodes.
- **Plays everything**: a hardware check asks the GPU which formats it decodes;
  Jellyfin plays the original file when the box can handle it and converts
  it on the server when it can't (e.g. AV1 on a J4125). The player says
  "Converted by server" when that happens.
- **Cast & Crew and More Like This** on detail pages; selecting a person
  shows everything they're in.
- **Match frame rate**: films play with the TV at their own refresh rate
  (23.976 Hz, 25/50 Hz, ...) instead of 60 Hz: no judder in slow pans. See
  [Settings](#settings).
- **Screensaver**: after 5 minutes without input (browsing, or with a video
  paused). Backdrops from your library drift slowly with their title logos,
  or videos play silently: the ones on the box (web page → Screensaver
  videos: Apple TV's own aerials, or your own) and, if
  your server has a library, collection or playlist named **Screensaver**,
  its clips, all shuffled together. Long videos play about
  three minutes at a time from a random point, fading between segments; with
  chapters (see [Screensaver videos](#screensaver-videos)) each segment is a
  whole scene. A clock with the date sits top right. Any button wakes it
  without doing anything else.
  `--screensaver=SECONDS` changes the delay, `--screensaver=0` turns it off.
- **App launcher**: reely starts on an Apple-TV-style shelf of app icons:
  TV (your Jellyfin library, or sign-in when there's no session yet) and one
  tile for each other app. Focus enlarges the icon with a soft shadow; the
  app's name and status sit underneath.
- **Standby**: suspend to memory, tried on the TV before it's offered
  (`src/core/Standby`). The updater's helper does the sleeping: it sets the
  clock that wakes the box during a try, and allows wired network cards and USB
  devices with keys to wake it. A mouse and a
  controller on a cable may not. Bluetooth may, as long as something is paired and
  the setting is on (`Bluetooth::canWake`). If
  a try never comes back, reely says so at the next start and keeps shutting
  down as before. Log: `/var/lib/reely-update/last-sleep.log`.
- **Settings**: `qml/SettingsView.qml`, a list of rows per topic. The values in
  reely.conf that it may change are in `src/core/Prefs.cpp`. What needs more
  than a switch is asked of `Main.qml` (`doSetting`).
- **Bluetooth**: `src/input/Bluetooth.cpp` talks to BlueZ over the system bus and
  shows controllers, remotes and keyboards only. A device that has been on
  something else since (a controller on a console) is forgotten and paired
  again when you choose it. Debian's `bluez` comes with the package; USB dongles
  often need `firmware-realtek` as well. To try it without a dongle:
  `dbus-run-session sh -c 'fake_bluez & REEL_BLUEZ_BUS=session reely'`.
- **Music**: reely's own player for the music on the Plex or Jellyfin server
  in use. A second libmpv without a picture, gapless, with a queue; songs
  half heard count as played on the server. The equalizer comes from a
  third, silent one that decodes the song ahead. Missing covers come from
  MusicBrainz and the Cover Art Archive and are kept in
  `~/.local/share/reely/covers`.
- **Weather**: Open-Meteo's forecast for the places picked on the TV, asked
  again after ten minutes while it's on screen. Places are kept in reely.conf
  (`[weather]`).
- **NBA, NFL and MLB**: apps from the store. The NBA's channel posts one video
  with every game of the evening, and each game is a chapter in it; the app
  shows every chapter as a short recap. The NFL app shows one video per game,
  in rows by week, and the MLB app does the same day by day. In the winter,
  when there is no baseball, the MLB app shows the channel's newest videos.
  The apps never show the score themselves.
- **Self-updating yt-dlp**: everything from YouTube runs on a reely-owned copy of
  yt-dlp, downloaded on first use (or during installation) and checked for
  updates every 15 minutes. YouTube also needs a JavaScript runtime: the
  installer puts Deno in `/usr/local/bin`.
- **Games**: NES, SNES, Mega Drive/Genesis, Game Boy (Color) and GBA through
  RetroArch. Set up from the TV (OK on the Games tile) or the phone: reely
  installs RetroArch and the chosen consoles from Debian. ROMs are sent
  from the phone (Settings › Games › Add games) or go in
  `~reely/games/<system>/`. Hold OK on the tile to change consoles or
  remove Games. Back (Esc) leaves a game. Controllers on a cable
  (PlayStation, Xbox, Switch Pro and most others) are known by their
  layout (`data/controllers.txt`); hold the middle button to leave a game.
  In reely itself they work as the remote (`src/input/Gamepads`). Box art comes from the libretro
  thumbnails project, matched by contents or name (the phone can choose another,
  or a photo). Phones are game controllers too:
  "Play along" on the phone remote while a game plays (up to four players).
- **Apps**: add, remove and move the tiles on the home screen (or hold OK on
  one). Removing an app keeps everything that belongs to it.
- **Search everything** from the home screen (Up from the top row, or just
  type on the phone): a row for each app that found something. A new app
  joins in with one source in `src/search/FinderSources.cpp`.
- **Browse** a whole library in a grid, or **search** it (Search on the
  home, top right; the phone remote brings up a keyboard for it by itself).
- **Live refresh**: after playback or a menu action, home rows, detail pages
  and grids update in place, keeping focus where it was.
- **Playback** through libmpv: direct play, VA-API hardware decode, resume
  position, subtitle/audio track cycling, a minimal OSD.
- **Sync**: start/progress/stop are reported to Jellyfin, so resume points and
  "watched" stay correct on every other client.
- **Artwork disk cache** (512 MB): instant after the first load, survives
  restarts.

## Remote (FLIRC, Kodi profile, or any keyboard)

The three non-arrow buttons have a long press (hold ~½ s), Apple TV style.

| Button | Browsing | Playing |
|---|---|---|
| Arrows | Move | ←/→ −10 s / +30 s, hold to scrub; ↓ audio & subtitles panel (↑ opens it on subtitles) |
| Select (Enter) | Open; plays from Continue Watching / Next Up | Pause |
| **hold** Select | Context menu | Audio & subtitles panel |
| Play/Pause (Space) | Play the focused item | Pause |
| **hold** Play/Pause | | Stop |
| Back (Esc / Backspace) | Back | Stop |
| **hold** Back | Home screen | Stop and go home |

Keyboards and remotes with real Menu / Home / Stop keys work without holding
anything; FLIRC's Kodi profile keys `C` (context menu) and `X` (stop) too.
Long presses are turned into those keys in one place, `src/input/RemoteInput`.

## Phone app

`app/` holds reely's own phone app (iPhone first; Expo/React Native, so
Android can follow): pair by scanning the TV's code (hold OK on the TV
tile), boxes found on the network by themselves, the remote (pad with
arrows and swipes, Back/Home/Play, -10/+30, Menu, typing for the search,
the phone's volume buttons for the TV's volume) and now playing (picture,
drag to seek, tracks, stop). How to build and install it: `app/README.md`.

What it uses on the box (all but `/api/info` need the phone's token):

| | |
|---|---|
| `GET /api/info` | name, reely version, API version (no sign-in) |
| `POST /api/remote/pair` | `{"code"}` from the TV's QR code (or the password) → the phone's token |
| `GET /api/remote/state` | volume, what's playing (with its tracks and a picture key), the TV's search |
| `POST /api/remote/key`, `/text`, `/volume`, `/open` | as the web remote |
| `GET /api/remote/apps`, `POST /api/remote/apps` `{"key"}`, `GET /api/remote/app-icon/<key>` | the tiles on the TV's home screen, opening one there, a tile's picture |
| `POST /api/remote/player` | `{"action": "pause"/"play"/"toggle"/"stop"}` (music also `"next"`/`"previous"`), `{"action": "seek", "position" or "delta"}`, `{"action": "audio"/"subtitles", "id"}` |
| `GET /api/remote/artwork` | the playing item's picture |
| `GET /api/update`, `POST /api/update/check`, `/install`, `/restart` | updates (below) |
| `POST /api/power/shutdown` | switch the box off (what plays stops first; not while updating) |
| `GET /api/power`, `POST /api/power/sleep` `{"minutes"}` or `{"end": true}`, `/idle` `{"hours"}`, `/stay` | the sleep timer, shutting down when nothing happens, and the last minute's "stay on" |
| `GET /api/videos`, `POST /api/videos/search` `{"app","text"}`, `/follow` `{"app","text"}`, `/unfollow` `{"app","id"}`, `/import` `{"app","channels":[{"id","name"}]}` (many at once, from Google Takeout; says `imported` `{added, already, full, wrong}`), `/later` `{"key","on"}`, `/play` `{"key"}`, `/app` `{"app","on"}` | the video apps (YouTube, PeerTube): search, channels, Watch later, play on the TV, their tiles |
| `GET /api/sound`, `POST /api/sound/test` `{"card","dev"}`, `/use`, `/unmute` | Sound check: where the sound goes, test tones, choosing the output |
| `GET /api/admin`, `POST /api/admin` `{"name","password","key"}` | admin logins (SSH, sudo); web password only |
| `GET /api/screensaver`, `POST /api/screensaver/get` `{"groups", "each"}`, `/refresh`, `/cancel`, `/remove-set` `{"set", "groups"}`, `/remove` `{"file"}` | screensaver videos on the box: Apple's aerials (downloaded by the box) and your own |
| `POST /api/screensaver-upload?file=NAME&offset=N[&total=BYTES]`, `?file=NAME&done=1` | your own video, in pieces of up to 16 MB, in order |
| `GET /api/backup`, `POST /api/backup/restore` | a backup file (settings, sign-ins, saves, covers); restoring restarts reely |
| `GET /api/apps`, `POST /api/apps` `{"key","on"}`, `{"key","erase":true}`, `{"key","allow":true}` or `{"order":[keys]}` | the Apps manager: every app, on the home screen or not, and the order. One from outside reely also has `more`, `sites` (what it can reach) and `icon`: show the sites before adding it. One with `kept` (`{channels, later, started}`, counted) can be erased: off the home screen, with all of that deleted for good. `adding`: it is being downloaded; `update` (`{version, sites}`): a new version that wants to connect to these websites too, `allow` says yes; `pulled`: why it is no longer available |
| `GET /api/search`, `/in/APP?q=`, `/image/KEY`; `POST /open` `{"id"}`, `/all` `{"app","text"}` | searching everything: the apps that can, what one of them finds, opening it (or the app's own search) on the TV |
| `GET /api/library/home`, `/items/ID`, `/item/ID?season=N`, `/search?q=`, `/image/KEY` | the library, from the media server reely is signed in to (pictures by key, only ones handed out) |
| `POST /api/library/play`, `/played`, `/favorite` | `{"id", "fromStart"}` plays it on the TV; watched, favourite (items the phone was shown) |
| `POST /api/watch` | `{"id", "position"}` or `{"takeOver": true}` (what the TV plays, which stops): a page to watch it on in a browser, `{"session", "url": "/watch/SESSION"}`. The page and what it plays (`/w/SESSION/…`) need no sign-in: that address, 128 random bits, is the key, until 15 minutes after it was last used |

### Voice control

Switch it on in **Settings** → **Voice** (or press the microphone button in the
app, which offers it). The box downloads the speech software once: the Vosk
program and its small English model, both open source, about 50 MB. After that,
hold the microphone button on the phone's remote, speak, and let go.

| To | Say, for example |
|---|---|
| Control what plays | "Pause", "Play", "Stop", "Next", "Back ten seconds", "Forward two minutes", "Volume up", "Volume thirty", "Mute" |
| Go somewhere | "Open YouTube", "Music", "Home", "Back", "Settings", "What's the weather?" |
| Play or open a title | "Play Blade Runner", "Play Blade Runner from the beginning", "Open Heat" |
| Watch a series | "Play the next episode of Breaking Bad", "Play the latest episode of Severance", "Breaking Bad season two episode five", and "Next episode" while it plays |
| Change what plays | "Turn on the subtitles", "Subtitles off", "Start over", "What's playing?" |
| Search | "Search for dinosaurs", "Search YouTube for night trains" |
| The box | "Go to standby", "Shut down" (asks first), "Sleep timer one hour", "Sleep timer off" |

- The sound goes from the phone to the box over your own network, and the box
  works it out by itself. Nothing is recorded or sent to the internet.
- It knows the names of the films and series on your server, so those work best
  with "play" and "open". In a search it can be any word, which takes the box a
  bit longer. Unusual names can go wrong; the TV shows what it heard.
- The speech software uses about 200 MB of memory. It stops ten minutes after
  you last used it, and starts again by itself.
- Switching it off deletes the download.
- **Trying it hands-free:** in the app, tap the box's name at the top and then
  **Try hands-free**. The phone lies on the table and is the microphone: say
  "Okay Nabu", wait for "Yes?" or go straight on, and say what you want. The box
  downloads another 2 MB the first time. It's a test, to find out how well this
  works in your room while a film plays.
- It needs the reely app: a browser on a phone doesn't give a web page on your
  own network the microphone.

## Updates

A box with the reely package looks for updates once a day: a newer reely
from reely's own signed repository (https://trisdel.github.io/reely/apt/,
which the package adds with its key) and Debian's updates. When there is
something, an **Update** tile shows on the TV's home screen with what's
new; press OK, then "Update now". The web page (Updates) and the phone app
(a line on the remote) do the same. reely restarts by itself when it's
done; a new kernel asks for a restart of the box, from the same screen.

Boxes that build reely from source (deploy/install.sh, in /opt/reely)
switch to the package once, after which they update the same way and need
no build tools:

```
sudo /opt/reely/deploy/switch-to-package.sh      # --keep-build-tools keeps them
```

Releasing (for the maintainer): set the version in CMakeLists.txt, add its
`## X.Y.Z` section to CHANGELOG.md (the boxes show it as "what's new"),
and push to main. The release workflow sees a version that isn't out yet,
builds the package in Debian 13, runs every test, signs the repository
(repository secret `REELY_SIGNING_KEY`, the private half of
deploy/apt/reely-archive-keyring.gpg), publishes it with GitHub Pages
(branch gh-pages) and makes a GitHub release with the .deb.

## Architecture

```
src/
  main.cpp                  app setup, OpenGL scene graph, image disk cache
  core/DiskCacheNamFactory  persistent cache for QML Image
  core/HardwareCaps         which codecs the GPU decodes (VA-API)
  core/DisplayMode          match frame rate: TV mode switch via wlr-randr
                            (QML singleton `Display`); RefreshRate picks the mode
  jellyfin/
    JellyfinClient          all server I/O: discovery, auth, browsing, reporting
                            (QML singleton `Jellyfin`)
    MediaItem               BaseItemDto → the fields the UI uses, image URLs
    ItemListModel           one list of items (a row, a grid); refreshes in place
    HomeModel               ordered rows that appear only once they have items
    ItemDetails             one movie/series: seasons, episodes, next up
  web/
    WebServer               phone remote + settings page, JSON API (port 8080)
  highlights/
    HighlightCore           the streams in yt-dlp's answer
    HighlightsProvider      yt-dlp: fetching it, keeping it up to date, finding
                            a video's streams (QML singleton `Highlights`)
  input/
    RemoteInput             long presses -> Menu / Home / Stop keys
  player/
    MpvItem                 libmpv render API inside Qt Quick (QML `MpvPlayer`),
                            track lists, external subtitles
    Tracks                  track names and automatic audio/subtitle choice
qml/
  Main.qml                  window, navigation stack, player overlay, toasts
  Theme.qml                 colours, sizes (1080p canvas, scales to 4K), key helpers
  LoginView / AppsHome / HomeView / DetailView / GridPage / PlayerView
  MediaRow / PosterCard / Backdrop / DetailButton / ActionMenu
  ServerPicker              the Jellyfin servers list (switch, add, remove)
  TrackPanel / Screensaver / AppIcon
  segments.js               which part of a long screensaver video to play
icons/                      app-icon artwork, bundled into the binary
tests/
  fake_jellyfin.py          small stateful fake Jellyfin server
                            (--media DIR also serves video, to run the app)
  test_client               the real client against the fake server
  test_remoteinput          long-press timing
  test_tracks               subtitle modes, language codes, track names
  test_profile              what the DeviceProfile asks the server for
  test_segments             screensaver segment planning
  test_refreshrate          mode choice, wlr-randr parsing, switch + restore
  test_highlights           fetching and updating yt-dlp, stream URLs
  test_games                systems, ROM import/delete, the emulator process
  test_web                  the web API: login, phone tokens, remote, settings, ROM upload
  deploy/test_install.sh    install.sh and update.sh on a fake system
  deploy/test_build_usb.sh  the USB image, booted in QEMU (label slow)
  deploy/test_install_helper.sh  the live stick's installer: disks, refusals
  deploy/test_update_helper.sh   the updater against a stand-in apt
  deploy/test_switch_to_package.sh  a source install switching to the package
tools/
  split-scenes.sh           scene detection: chapters or clips for the screensaver
deploy/
  build-deb.sh              a Debian 13 package, built in a container (Docker/Podman)
  deb/                      the package's build script and install/remove scripts
  reely-setup               user, service, web password, yt-dlp, Deno, start (both ways)
  install.sh                build on the box itself, in /opt/reely, then reely-setup
  update.sh                 a newer release (.tar.gz or .bundle) → install.sh
  reely-update-helper       updates (root, asked by reely through an inbox; daily check)
  switch-to-package.sh      a source install → the package and its updates, once
  apt/                      the repository's public key and apt source (in the package)
  release/make-repo.sh      the signed apt repository (used by .github/workflows/release.yml)
  reely.service              systemd unit: cage kiosk on tty1
  reely-firstboot.service    one-time setup on the first boot after the USB installer
  usb/build-usb.sh          USB installer: Debian 13 netinst + answers + reely
  live/build-live.sh        live USB stick: reely starts from it; installs from the TV
  live/reely-install-helper the stick's installer (root, asked by reely through an inbox)
  live/reely-live-start     on the stick, per box: video decoding, sound, web password
  live/initramfs/           first boot: makes the stick's data partition
```

Design rules: the C++ side owns data and the network; QML owns presentation
and navigation. Nothing in QML builds URLs or parses JSON.

## Apps from outside reely

YouTube and PeerTube are such apps since 0.43.0. What people save in an app
(channels, Watch later, how far they watched) is kept by reely, in
`~/.local/share/reely/videos.json`, under the app's id. An app with `"follow": true`
gets the same pages that YouTube always had (`VideosView.qml`). What an app
remembers by itself is in `~/.local/share/reely/app-memory/ID.json`. The searching
of YouTube and PeerTube is still done by reely (`YouTubeSource`,
`PeerTubeSource`), because an app may not start programs or reach hundreds of
sites; it asks through `OutsideApp::help`.

An app can be a folder of three files, without any of reely's own code:
`app.json` (its id, name and the websites it reaches), `main.ts` (what it
does) and `icon.png` (its tile, 1040 × 640). `apps/old-films` is one, and
`apps/reely.ts` holds everything an app can use, with its types. The app
answers questions (`home`, `search`, `open`, `play`); reely draws the screens
and plays the films.

It runs in [Deno](https://deno.com), started when it's needed and stopped after
five minutes of nothing, and it's locked up twice:

- Deno lets it reach the websites in `app.json` and nothing else: no files,
  programs, settings, other code or anything at home.
- Linux itself (Landlock) keeps the process out of the home folder, even if
  Deno's lock had a hole. On a system without Landlock only Deno's lock is there.

Since 0.47.0 (`"reely": 6`) an app can also give pages to read: a card made
with `article()` has `read` set, and `open` answers with `read`, a list of
blocks (heading, text, picture, quote, list, link). `OutsideApp::reading` keeps
at most 300 blocks and 120000 characters, and a link only when the app can
`open`. `qml/ReadView.qml` shows them; `OutsidePageView` uses it when a page has
something to read.

Since 0.54.0 (`"reely": 11`) `read` may also hold `{ chart }` and `{ map }`.
`OutsideApp::chart` keeps 2 to 60 labels, up to 4 series (a value that isn't
a number is a gap) and works out `low` and `high`; `OutsideApp::map` keeps a
place, zoom 2 to 17 and up to 50 pins. ReadView draws a chart on a Canvas
with round steps on its scale, and a map from OpenStreetMap tiles in Web
Mercator, with the pins on top and OpenStreetMap named in the corner. The
tiles go through the QML picture cache; `TileFriendlyNam` gives those
requests reely's User-Agent and prefers the cache. `REEL_MAP_TILES` sets
another tile server, for testing.

Since 0.55.0 (`"reely": 12`) an app can be spoken to. VoiceWords turns "ask
Radio to play jazz" into the wish `ask` with the app's key and "play jazz"
(taken from all the words before "manners" are removed). Main.qml calls
`Videos.ask`; the app's `voice(words)` answers `{ say, open, play, search }`,
checked by `OutsideApp::ask` (cards go through `card()`), and
`onVoiceAnswered` shows `say` with `Voice.tell` and then plays, opens or
searches.

Since 0.48.0 (`"reely": 7`) an app can give things to listen to: `sound()`
cards play in the music player (`VideoHub::listen`, then `Music.play`), and
`album()` cards are square and open a page. Radio stations and podcasts are on
too many sites to name, so `src/videos/Listening` asks Radio Browser and
Apple's podcast search and reads the feeds itself. Play answers `{radio: id}`
or `{podcast: id}`, and reely looks up the address again, so an app can't make
it play anything else. Addresses of the home network are refused. Pictures
that Listening handed out may be shown by the app that asked. A track from an
app is marked `outside`, so the music server's sign-in isn't sent with it.

Since 0.49.0 (`"reely": 8`) an app can declare `settings` in `app.json`:
choices and switches, each with a default. `OutsideApp::load` checks them,
`qml/AppSettingsView.qml` shows them, and what's chosen is kept in
`~/.local/share/reely/app-settings/ID.json`, apart from the app's own memory.
The app asks for them with `settings()`, and gets only values that are still
allowed. A change asks the app's first page again.

Since 0.50.0 (`"reely": 9`) an app can draw a screen of its own:
`screen()` cards open `qml/ScreenView.qml`, which asks the app for a scene
(`OutsideApp::scene` keeps boxes, circles, lines, text and pictures of the
app's sites, up to 600, on a sheet of 1920 × 1080) and sends it every key,
one at a time. `after` in a scene asks `tick` later. An app with no `sites`
runs without `--allow-net`, so it has no network at all.

Since 0.51.0 (`"reely": 10`) an app with `"watch": N` in `app.json` is
asked `watch()` every N minutes by `VideoHub::lookForNotes`, but only when
it's on the home screen and "Short messages over what plays" is on in its
settings (`videos/notes/ID` in reely.conf). Each message id is shown once
(`videos/notesSeen/ID`), at most three an hour, in `qml/NoteBanner.qml`.

reely takes only the fields it knows from an answer, and only `https`
addresses of the app's own websites. `tests/test_outside.cpp` tries every way
out that we could think of; a release isn't made without it.

Apps come from the store, [reely-apps](https://github.com/TrisDel/reely-apps).
Once a day the box reads `index.json` from its `gh-pages` branch. The list is
signed with the store's key (`data/store-key.pub` is the public half) and
holds the SHA-256 of every file, so the box only installs what the store
approved, and it never accepts a list that is older than the last one. Installed
apps are in `~/.local/share/reely/apps/ID/VERSION`. The websites you agreed to
are kept in `reely.conf` (`[store] sites`); a new version that needs more waits
until you allow it.

## Weather

`src/weather/Weather` asks Open-Meteo for the forecast (now, every hour, a
quarter of an hour for the next two hours, and every day) and its air-quality
service for the European air index. `qml/WeatherSky.qml` draws the moving sky
from the weather code (`kind`: sun, partly, cloud, fog, drizzle, rain, pour,
snow, storm), day or night, and the moon's phase (worked out from a known new
moon). `tests/fake_weather.py` answers both services.

## Moments

Your own photos and videos, from Immich (`src/moments/Moments`, the QML
singleton `Moments`). It signs in with `POST /api/auth/login` and keeps the
token in reely.conf, `[moments]`. Every photo's date, place and kind come from
the timeline (`/api/timeline/buckets` and `/bucket`; before Immich 1.133 those
need `size=MONTH` and answer a list, after it a column per field) and are kept
in `~/.cache/reely/moments/index.json`, so the first page is there at once.
Trips are worked out from that: days whose photos were mostly taken more than
40 km from home (where most days are spent), with one day at home in between
allowed. Near-copies are Immich's `/api/duplicates`. Pictures go through the
image provider `image://moments/…` (`MomentsImages`), which sends the sign-in
and keeps them in `~/.cache/reely/moments/pictures`. `tests/fake_immich.py` is
a stand-in Immich with two years of photos, a trip and a day at the beach.

Signing in to Immich or a shared folder uses `qml/TvForm.qml`: fields on
the left, a keyboard on the right (letters, digits and `. @ : / - _`; `#+=`
for more signs). The field being typed in has a coloured border. Letters
from the phone or a USB keyboard arrive as key presses (`takesText`, see
RemoteInput); Enter then goes to the next field.

Immich can also be connected with an API key (`signInWithKey`, checked with
`GET /api/users/me`, then sent as `x-api-key`). When `/api/auth/login`
answers 401 "Password login has been disabled" (OAuth only), Moments emits
`needsKey` and the settings switch to the key form. A typed address is tried
as `addressesFor` says: a name on the internet on https first, an address at
home on port 2283 first. The stand-in has `--oauth-only` and the key
`key-for-reely`.

A shared folder (SMB) is connected by `deploy/reely-share-helper`, as root,
when reely drops a request in `/var/lib/reely-share/inbox` (the path unit
`reely-share.path` starts it). It writes the password to
`/etc/reely/share-credentials` (root only) and a read-only cifs mount with an
automount at `/var/lib/reely-share/folder`. `MomentsFolder` reads every photo
and video there once: EXIF (date, GPS, camera), a video's `mvhd` and `©xyz`,
the SHA-1 and a 64-bit picture hash, and makes the pictures in the cache.
Copies inside the folder are the same SHA-1, or the same second with nearly
the same picture hash. Against Immich: `POST /api/assets/bulk-upload-check`
with the SHA-1s, and the same second as an Immich photo. `REEL_SHARE_FOLDER`
points it at any folder, for tests.

## Build

Needs Qt ≥ 6.5 (Debian 13 ships 6.8) and libmpv.

```sh
sudo apt install build-essential cmake ninja-build pkg-config \
  qt6-base-dev qt6-base-private-dev qt6-declarative-dev libqt6opengl6-dev libmpv-dev \
  qt6-httpserver-dev \
  qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates \
  qml6-module-qtquick-window qml6-module-qtquick-effects qml6-module-qtqml-workerscript
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/reely --windowed      # on a desktop, for development
```

## Settings

`~/.config/reely/reely.conf` (the installer creates it with the web password; edit while reely is closed, or use the web page).
On the box that's `/home/reely/.config/reely/reely.conf`:
`sudo systemctl stop reely`, edit, `sudo systemctl start reely`.

```ini
[audio]
# Where the sound goes. Default: ALSA's default output, which reely-setup
# points at the HDMI output with the TV (/etc/asound.conf: on the GK41,
# HDMI 1 of the sof-essx8336 card instead of its analog jack, through
# ALSA's mixer with a large buffer, since straight to the hardware it
# stuttered). To choose yourself, an mpv audio device: `sudo aplay -l`
# lists them. Keep the quotes; without them the comma splits the value.
#device="alsa/plughw:CARD=sofessx8336,DEV=6"
# Lip sync, in ms: negative plays the sound earlier, positive later.
# Try your TV's own "A/V sync" setting first.
#delayMs=0
# Send these formats untouched to an AV receiver or soundbar (HDMI/ARC).
# Leave out what your device can't decode. Without this line, reely decodes
# all audio itself, which works with any TV.
passthrough=ac3,eac3,dts,dts-hd,truehd
# Speaker layout: 2, 6 (5.1) or 8 (7.1). Default: whatever HDMI reports.
maxChannels=6

[home]
# "Recently Added in <library>" rows on the home screen (default false).
recentlyAdded=false

[display]
# Match frame rate (default true): while a video plays, the TV runs at the
# video's rate (23.976 Hz for most films), so slow pans don't judder.
# The screen goes black for a moment when a video starts and ends.
matchFrameRate=true
# How long to wait for the TV after switching, in ms (some TVs need 3000).
switchDelayMs=2000
# reely's own screen mode. auto (default): the TV's own mode, unless that
# runs below 50 Hz (a 4K TV on a box whose HDMI does 4K at 30 Hz at most):
# then 1920x1080 at 60 Hz. keep: never switch. Or a size: 1920x1080, 1280x720@60.
mode=auto

[highlights]
# yt-dlp update check interval in minutes (default 15; 0 = off).
updateMinutes=15

[music]
findCovers=true          # look up covers the server doesn't have
server=                  # its own server (set on the Music page); empty: the films' one

[web]
# The phone remote and settings page (default on): open http://reely:8080 on
# your phone, on the same network. It opens on the remote; the cog has the
# settings (audio, display, highlights) and games. Sign in once with user
# reely and the password the installer made (shown at the end of the
# install); "Remember this phone" keeps it signed in. Settings changed there
# take effect when reely restarts (the drawer's Restart button).
# Plain HTTP for your own network only: never forward this port.
enabled=true
port=8080
user=reely
password=<random, set by the installer>
```

If a mode switch ever crashes the display, reely sets `matchFrameRate=false`
by itself and logs why (`sudo journalctl -t reely | grep "frame rate"`).

Audio and subtitle languages come from your Jellyfin profile (Settings →
Playback / Subtitles), not from this file. Tracks you pick in the track
panel are remembered under `[tracks]` (per film / per series, the last 300);
delete a line there to forget one.

## Screensaver videos

While one of Apple's videos plays, the screensaver shows where it was filmed:
at the start, and again when the camera gets somewhere else. The names come from
Apple's own list. Your own videos and those of your server show no place.

The easiest way: on the web page, Settings → Screensaver → **Screensaver
videos**. Under "From Apple", tick groups of Apple TV's own aerials
(cities, nature and coasts, under the sea, Earth from space), choose 5 or
15 of each or all, and **Get them**: the box reads Apple's current list and
downloads the 1080p H.264 films from Apple (a few hundred MB each).
**Add your own videos…** sends any video file from your phone or computer. They live in
`~reely/.local/share/reely/screensaver` (you may also copy files there
yourself) and play even without a server.

On the server instead (Plex or Jellyfin): put videos in a library (Jellyfin:
type "Home videos and photos"), collection
or playlist named **Screensaver**. A library with that name is used only by
the screensaver; it doesn't show on the home screen.

- Any length works. Clips up to 4½ minutes play whole; longer videos play
  about 3 minutes at a time, each time from a different random point, with
  a fade to black in between. One hour-long compilation is fine.
- Formats: H.264 or HEVC (MP4 or MKV) play directly on the GK41; VP9 too.
  Anything the box can't decode (AV1 on the GK41) still works, but the
  server has to convert it while the screensaver runs.
- Audio is never played; leave it out to save space.
- Don't end a file name in `-clip`, `-trailer`, `-sample`, `-scene`,
  `-featurette`, `-short`, `-extra` or similar: Jellyfin takes such files for
  extras of some film and hides them. `Aerials.mp4` is fine;
  `screensaver-clip.mp4` is never shown.

`tools/split-scenes.sh` (needs ffmpeg) finds the scene changes in a long
video, so segments start and end at a cut instead of mid-shot:

    # Same video, losslessly, with a chapter at each scene (recommended):
    tools/split-scenes.sh --chapters aerials.mp4          # -> "aerials (scenes).mkv"
    # Or separate clips of 20 s to 3 min, cut at scene changes:
    tools/split-scenes.sh aerials.mp4                     # -> aerials-clips/
    tools/split-scenes.sh --exact --no-audio aerials.mp4  # frame-exact (re-encodes to HEVC)
    tools/split-scenes.sh --dry-run aerials.mp4           # just print the cuts

`--min`/`--max` set the shortest and longest clip (default 20 and 180 s),
`--threshold` the sensitivity (default 0.3; lower finds more cuts). The
lossless split starts each clip at the next keyframe after the cut, often a
second or two later; `--exact` doesn't. Jellyfin reads the chapters when it
scans the file (refresh the item's metadata if it was already there).

## Tests and safety checks

Warnings are errors for reely's own code (`REEL_WERROR`, on by default). For
development, build with AddressSanitizer + UndefinedBehaviorSanitizer and the
tests:

```sh
cmake -S . -B build-dev -G Ninja -DCMAKE_BUILD_TYPE=Debug -DREEL_SANITIZE=ON -DREEL_BUILD_TESTS=ON
cmake --build build-dev
ASAN_OPTIONS=detect_leaks=0 ctest --test-dir build-dev --output-on-failure
ASAN_OPTIONS=detect_leaks=0 ./build-dev/reely --windowed   # memory bugs stop here, with the exact line
```

`detect_leaks=0` because GPU drivers deliberately don't free everything at exit.

The installer has tests too (in `ctest`): `install.sh` against fake hardware
with apt/systemctl stubbed out, the disk choice against fake disks, and a
full USB image built from a stand-in for Debian's ISO and booted in QEMU
(UEFI and BIOS; label `slow`, skipped without xorriso/qemu; `ctest -LE slow`
leaves it out).

## Diagnosing video decoding

When a video starts, reely logs the decoder in use:

```
reely: mpv render context, native display: wayland
reely: playing hevc, decoder: vaapi (Qt platform: wayland)
```

`software` means the CPU is decoding. Check that VA-API works at all with
`vainfo` (needs `intel-media-va-driver-non-free` on Intel), then rerun with
`REEL_MPV_LOG=v` to see why each hardware decoder was accepted or rejected.
`REEL_HWDEC` overrides the decoder choice (e.g. `vaapi`, `vaapi-copy`, `no`).

## Install on the box

Four ways. Easiest: the live USB stick (below) starts straight into reely
on any PC, and installs it on the box from the TV when you like. For a box
with other jobs: build a package on another computer and
install that; the box gets only what reely needs to run. Or build on the
box itself, or install an empty box with the network-installer stick.

### Live USB stick: try it, then install (recommended for a new box)

On a Debian or Ubuntu computer, in an unpacked release:

```sh
sudo apt install debootstrap squashfs-tools gdisk dosfstools mtools debian-archive-keyring
sudo deploy/live/build-live.sh --write /dev/sdX      # or: --out reely-live.img
```

It builds reely's package (in a Debian 13 system of its own, 10-20 minutes
the first time; `--deb reely_X.Y.Z_amd64.deb` uses one you have), then a
Debian 13 system with reely, the drivers and firmware for Intel and AMD
boxes, and writes it to the stick (8 GB or more; it asks before erasing).
The `.img` can also be written with balenaEtcher or Rufus (DD mode).

1. **Boot any box or PC from the stick** (Beelink: F7 at power-on). It
   starts straight into reely: no installing, nothing on the box changes.
   UEFI (Secure Boot too) and older BIOS machines both work. The
   phone/laptop page: `http://reely.local:8080`, **user `reely`, password
   `reely`** (change it there; an install keeps your choice). No remote
   yet? Any USB keyboard works: arrows, Enter = OK, Esc = Back.
   Lost the password? On the TV, hold OK on the TV tile: it shows the
   address, user and password, and can make a new one.
2. **Everything you do is kept on the stick**: on its first start it makes
   a data partition in the rest of the stick, so sign-ins, settings and
   Games stay between restarts (the boot menu, Esc while starting, has
   "forgetting this session's changes" for a clean try). Moved to another
   box, it checks that box's video decoding and sound on its first start
   there.
3. **Install**: the Install tile on the home screen (only on the stick).
   It shows the phone/laptop page's address and password, and the box's
   disks (never the stick itself; 8 GB or more). Choose one, **hold OK**
   to erase it and install: a few minutes, copying the stick's system with
   everything you set up, no internet needed. Then take the stick out and
   restart. The same is on the phone or laptop page (Settings → Install),
   which also sets an **admin login** for SSH and sudo (name, password,
   optional SSH key; without one the box works but nobody can log in).

An installed box updates itself from 0.19.0 on: an Update tile appears on
the TV when there's something new (see [Updates](#updates)). Boxes on an
older version get 0.19.0 once by hand: `sudo apt install ./reely_0.19.0_amd64.deb`
(from the GitHub release).

### A package, built on another computer (recommended)

On any Linux computer with Docker or Podman (a Mac or Windows PC with
Docker Desktop works too), in an unpacked release:

```sh
deploy/build-deb.sh            # -> dist/reely_X.Y.Z_amd64.deb (10-20 minutes the first time)
```

It builds in a Debian 13 container, so the package fits the box's
libraries exactly, and runs the tests first. Copy the `.deb` to the box and:

```sh
sudo apt install ./reely_X.Y.Z_amd64.deb
```

apt adds what reely needs to run: cage, Qt's libraries and QML parts,
mpv's library, the video driver (Intel or AMD), python3. No compilers, no
development packages. Then the package's setup (`reely-setup`):

- creates the user `reely` (no login) and the service that starts reely
  full-screen on the first screen at boot (`cage`, no desktop);
- gives the web page a random password and shows it;
- fetches yt-dlp and Deno for everything from YouTube (it needs both);
- checks hardware video decoding; older Intel graphics get `i965`;
- checks there's a sound card (on the GK41, HDMI sound needs
  `firmware-sof-signed` from Debian's `non-free-firmware`, then a reboot),
  and points the system's sound at the HDMI output with the TV on it
  (`/etc/asound.conf`, written only when there's none);
- sets up how the box starts (a box that's just for reely): reely's picture
  instead of scrolling text (a Plymouth theme), the boot menu hidden (Esc
  while starting still shows it). `--keep-boot` leaves the boot as it is,
  and so does a box with the panel on it. To undo:
  `sudo rm /etc/default/grub.d/reely.cfg && sudo update-grub`;
- starts reely (not when you run it on the TV's own console: then reboot).

When reely starts it plays a short start-up animation from that same
picture (any key skips it; "Start-up animation" in the phone's settings
turns it off).

It changes nothing else: no apt sources, no network or firewall settings
(setting Games up later adds Debian's contrib and non-free sections, see
below). `sudo reely-setup` repeats it any time (say, if the box
was offline for the downloads). Logs: `sudo journalctl -t reely -f`.

**Updating**: build the newer release the same way and
`sudo apt install ./reely_X.Y.Z_amd64.deb` again; settings, sign-in and the
web password are kept. **Removing**: `sudo apt remove reely` (your settings
stay in /home/reely).

**Games**: not installed by default; set it up from the TV (OK on the
Games tile) or the phone (Settings › Games). reely asks the box's Games
installer, `reely-games-helper`, which `reely-setup` installs with two
systemd units: `reely-games.path` watches `/var/lib/reely-games/inbox`
(reely's to write) and starts `reely-games.service`, which runs the helper
as root. The helper only ever installs or removes `retroarch` and the five
`libretro-*` cores, and the first time adds Debian's contrib and non-free
sections in `/etc/apt/sources.list.d/reely-games.sources` (the box's own
mirror; delete the file to undo). Progress: `/var/lib/reely-games/status.json`,
apt's output: `last.log` there. By hand, the same is
`sudo apt install retroarch libretro-nestopia libretro-snes9x libretro-genesisplusgx libretro-gambatte libretro-mgba`.

**Phones as controllers**: `reely-setup` also installs the gamepad helper,
`reely-gamepad-helper`, started by `reely-gamepad.socket`
(`/run/reely-gamepad.sock`, group reely only). It makes virtual gamepads
through `/dev/uinput` for the phones playing along, and nothing else.

**On a machine with the panel** (the router/NAS manager) the setup notices
the panel and adds three notes at the end:

- reely takes the first screen (tty1), where the panel's console was.
  `Ctrl+Alt+F2` gives a text console; the panel itself is in the browser
  as always.
- The panel's firewall decides who may reach reely's web page: allow TCP
  8080 from the LAN on its Firewall page to use it from your phone.
- Jellyfin on the same machine (the panel's Media/Apps) is found by itself
  at sign-in (reely also asks the machine it runs on, which no firewall
  stops); otherwise its address is `http://127.0.0.1:8096`.

### Building on the box

On a Debian 13 that may have build tools:

```sh
tar -xzf reely-X.Y.Z.tar.gz && cd reely
sudo ./deploy/install.sh --check     # only shows what it finds and would install
sudo ./deploy/install.sh             # --games adds RetroArch and its cores
```

It installs the build tools and Qt's development packages, copies the
source to `/opt/reely`, builds it there (a failed build changes nothing
installed) and runs the same setup as the package. Updating:
`sudo /opt/reely/deploy/update.sh reely-X.Y.Z.tar.gz` (or a git `.bundle`);
the release before stays in `/opt/reely.previous`.

### Network-installer USB stick (empty box, fully automatic)

On any Linux computer, in an unpacked release (or a git checkout, where
only committed work goes on the stick):

```sh
sudo apt install xorriso curl openssl
deploy/usb/build-usb.sh --ssh-key ~/.ssh/id_ed25519.pub
sudo dd if=reely-installer-vX.Y.Z.iso of=/dev/sdX bs=4M status=progress conv=fsync
```

It downloads Debian 13's network installer (checked against Debian's
checksums), adds reely and the answers to all of the installer's questions,
and asks for the password of your admin login (your own user name, for SSH
and sudo; not `reely`, which is the app's own account). `--write /dev/sdX`
writes the stick for you; `--help` lists the rest (`--disk`, `--hostname`,
`--timezone`, `--keymap`, ...).

Then boot the box from the stick (Beelink: F7 at power-on) and press Enter
on **Install reely**:

1. Debian installs by itself (10–20 minutes). **It erases the disk**: the
   only internal disk (never a USB disk). With more than one internal disk
   (eMMC plus an SSD) it asks which; that question hasn't been tried on a
   real installer yet, so for such a box pass `--disk` when building
   (`/dev/mmcblk0` is the GK41's eMMC).
2. When done, the box switches off. Take out the stick and switch it on.
3. On the first start the screen shows "Setting up reely": the installer
   above runs by itself (about 10 minutes on a GK41). Then reely starts,
   and does so on every boot from then on.

Log in with `ssh YOURNAME@reely.local`. Setup log: `/var/log/reely-install.log`
(the web password is in it); if setup failed (no network?), fix that and
reboot to retry.

## Known limits / next steps

1. **HDR**: video is rendered inside the Qt scene in SDR. Plan: hand mpv the
   display directly (DRM/KMS) during playback for HDR10 output and
   refresh-rate matching, and return to the UI afterwards.
2. Trailers on detail pages; library paging for very large collections.
3. CEC/TV power integration; subtitle styling (size, background).
4. The USB installer is tested on a stand-in for Debian's ISO in a virtual
   machine; the first real install is the real test.
5. The sports apps lean on YouTube's pages and the channels' titles; when YouTube changes something, updating yt-dlp is usually the
   whole fix (it updates itself). If a channel writes its titles differently,
   the app in the store needs a new version.
