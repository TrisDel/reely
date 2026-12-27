# reely — Project Handover

A kiosk-style TV appliance: a Jellyfin and Plex client with apps and
retro gaming (RetroArch), managed entirely from a phone browser. Qt 6 / QML /
libmpv, Debian 13, fanless-mini-PC class hardware (J4125+ and friends).

## State at handover

**Mature (pre-existing core):** Jellyfin sign-in (Quick Connect), home rows,
detail pages, playback through libmpv with VA-API hardware decode, server-side
transcoding fallback, frame-rate matching via wlr-randr, screensaver
(backdrops or a "Screensaver" library's clips), artwork disk cache, remote
long-press handling.

**Added in this development phase:**
- **App launcher** (`qml/AppsHome.qml`): tvOS-style shelf, four tiles (TV,
  NBA, MLB, Games; a fifth, Install, when running from the live stick), focus lift + shadow, app-icon artwork in `icons/`.
- **yt-dlp** (`src/highlights/`): fetches it, keeps it up to date and finds a
  video's streams. The NBA, NFL and MLB apps are in the store (reely-apps).
- **Web management UI** (`src/web/`, `web/index.html`): http://box:8080,
  user reely with a random password the installer writes to reely.conf
  (page-side form; credentials in sessionStorage — Qt 6.8's
  QHttpServerResponse has no header API, see "Sharp edges"), settings editor
  (typed and validated, all-or-nothing; the password is never sent back),
  Restart button (the app quits; systemd's Restart=always brings it back),
  and **Games ROM upload/delete** (`PUT/DELETE /api/games/<system>/<file>`,
  raw body, written with QSaveFile).
- **Games app** (`src/games/`): systems NES/SNES/Genesis/GB+GBC/GBA; ROMs in
  `~/games/<system>/`; systems appear only when ROMs AND their libretro core
  exist; RetroArch runs fullscreen, Esc (or its own hotkeys) returns to reely.
- **Games set-up** (0.10.0): `GameLibrary::setUp(ids)` writes
  `{"id","consoles"}` (QSaveFile) to `/var/lib/reely-games/inbox/request`;
  `reely-games.path` (PathExists) starts `reely-games.service` = the root
  helper `deploy/reely-games-helper` (python3 -I; in the .deb at
  /usr/libexec/reely/). The helper takes and deletes the request, accepts
  only the five console ids, refuses a state folder others can write,
  writes `status.json` (atomic, 0644) and `last.log`, adds
  `reely-games.sources` (contrib non-free, mirror from `apt-cache policy`
  o=Debian, else deb.debian.org) only on Debian when those sections aren't
  on yet, and runs apt-get with APT::Status-Fd for the percentages. reely
  polls status.json (400 ms) for its own id; no pickup in 20 s =
  "installer didn't start" (REEL_GAMES_PICKUP_MS in tests). UI:
  `qml/GamesSetupView.qml` (choose/working/ready/failed), `QrCode` item
  (Nayuki's qrcodegen, src/third_party), `Box.webUrl()`; phone: the
  `#gamesSheet` in web/index.html, `POST /api/games/setup`. The page link
  `/#games` opens it (the TV's QR code). No polkit: the path unit means
  no extra package and no D-Bus rule.
- **Phones as controllers** (0.11.0): `src/web/PadHub` takes WebSockets on
  `/api/pad` (upgrade verifier in WebServer; auth in `?auth=`, since browsers
  can't set headers on a WebSocket). Per phone: helper `open <id>` /
  `set <id> <mask>` / `close <id>` over `/run/reely-gamepad.sock`
  (`deploy/reely-gamepad-helper`, socket-activated, uinput; REEL_GAMEPAD_FAKE
  logs instead, REEL_GAMEPAD_LISTEN for a socket of its own). Mask bits:
  up down left right A B X Y L R Select Start; key codes chosen so RetroArch's
  udev driver numbers them 0-11 (it counts from BTN_MISC in code order:
  checked in udev_joypad.c, 1.20). GameLibrary writes the "reely phone pad"
  autoconfig into ~/.config/retroarch/reely-autoconfig/udev (system profiles
  linked in) and sets stdin_cmd_enable: pause (GET_STATUS first, then
  PAUSE_TOGGLE if needed), SAVE_STATE/LOAD_STATE, SHOW_MSG, QUIT (then
  terminate after 3 s). Player numbers mirror RetroArch's port order:
  controllers with a js handler in /proc/bus/input/devices first, then the
  lowest free; a phone can't pick a number (RetroArch hands them out).
  Unverified on real hardware: the uinput device itself, Debian's
  RetroArch having stdin commands built in, and the Mega Drive's A B C =
  RetroArch Y B A (Genesis Plus GX).
- **Box art** (0.12.0): `src/games/BoxArt` (REEL_BOXART_URL / REEL_BOXART_DIR
  in tests; tests point the URL at a dead port, test_games runs Python's
  http.server as the thumbnails server). Index per libretro folder: the
  server's HTML listing (href="...png"), cached a week in
  ~/.cache/reely/boxart-index; one download at a time; `<rom>.none` retried
  after 14 days, `<rom>.keep` never. Rom entries carry title, console,
  artState, art (file URL ?v=mtime). Web: GET/POST/PUT
  /api/games-art/<sys>/<file>, GET /api/games-art-search/<sys>?q=. GamesView
  keeps its focus across rebuilds by recording it on key release only.
- **Tests** (ctest): client, remoteinput, tracks, profile, segments,
  refreshrate, highlights, games, qr, sleep, web, the Games installer
  (deploy_games_helper: the real helper against a fake apt), the gamepad
  helper (deploy_gamepad_helper), web's phonePlaysAlong (real helper, a
  stand-in RetroArch, a WebSocket phone), and the deploy suites (installer +
  update on a fake system, disk choice, the USB image booted in QEMU, label
  `slow`). All green at 0.7.0 on Qt 6.4 and Qt 6.8.3 (see "Testing on Qt 6.8"
  below).

## Layout

```
src/core        HardwareCaps (VA-API probe), DisplayMode/RefreshRate, disk cache
src/jellyfin    JellyfinClient singleton, models, DeviceProfile
src/input       RemoteInput (long-press -> Menu/Home/Stop)
src/player      MpvItem (libmpv in the scene graph), Tracks, TrackMemory
src/highlights  HighlightsProvider singleton (yt-dlp: resolve, auto-update)
src/games       GameLibrary singleton (scan/import/delete/launch, registers
                itself with WebServer when REEL_WEB is defined)
src/web         WebServer (QHttpServer): config API, actions, games API, page
qml/            Main, AppsHome, HomeView, DetailView, GridPage, PlayerView,
                GamesView, TrackPanel, Screensaver, AppIcon...
web/index.html  the management page (single file, no build step)
icons/          bundled app-icon artwork (tv, games, music ... .png)
deploy/         install.sh (Debian 13 -> appliance), update.sh,
                reely.service, reely-firstboot.service, usb/ (USB installer)
tests/          per-module suites; fake_jellyfin.py; deploy/ test scripts
```

## Build, run, test

```sh
sudo apt install build-essential cmake ninja-build pkg-config \
  qt6-base-dev qt6-base-private-dev qt6-declarative-dev libqt6opengl6-dev \
  libmpv-dev qt6-httpserver-dev qt6-websockets-dev \
  qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-templates \
  qml6-module-qtquick-window qml6-module-qtquick-effects qml6-module-qtqml-workerscript
cmake -S . -B build -DREEL_BUILD_TESTS=ON
cmake --build build
./build/reely --windowed      # dev on a desktop
ctest --test-dir build --output-on-failure
```

## Deploy

- **Package (the way for a box that also runs other software)**:
  `deploy/build-deb.sh` on any machine with Docker/Podman builds in a
  `debian:trixie` container (`deploy/deb/build-inside.sh`: build deps,
  cmake to /usr, ctest, dpkg-shlibdeps + a fixed runtime Depends list,
  dpkg-deb). On the box `apt install ./reely_X.Y.Z_amd64.deb`; postinst runs
  /usr/sbin/reely-setup (same script as the source install, paths set for
  /usr/bin), never failing the package. Checked at 0.7.0 on an Ubuntu 25.04
  stand-in (no Debian mirror from the dev sandbox): built, installed into a
  system without dev packages, reely started, reinstall kept the password.
  Built in a real trixie system at 0.17.0 (build-live.sh's build root), all tests passing.
- **Existing Debian 13, building on the box**: unpack, `sudo ./deploy/install.sh` (`--check`
  first if you like). Source goes to /opt/reely, the build happens on a
  copy (a failed build changes nothing installed); no apt sources or
  network settings are touched. The boot is (reely's Plymouth picture,
  hidden boot menu: the setup's "Boot picture" step; --keep-boot skips it). Prints the web password at the end.
- **Live stick (0.17.0)**: `deploy/live/build-live.sh` (root, on a Debian/
  Ubuntu PC). debootstraps trixie, installs reely's .deb (built first in a
  cached debootstrapped build root via deb/build-inside.sh, or `--deb`),
  live-boot, plymouth(+label), firmware, VA drivers, signed shim/GRUB, grub
  BIOS+EFI bins; the stick's own parts from deploy/live/. Image assembled
  without mounting anything (the dev sandbox can't mount FAT or see loop
  partitions): FAT made with mkfs.vfat -C + mcopy, GPT with sgdisk, GRUB's
  BIOS boot.img/core.img written and patched in Python (what
  grub-bios-setup does: kernel sector at 0x5c, diskboot block list in
  core.img's first sector). Layout: p1 BIOS boot, p2 FAT "REELY" (EFI/BOOT
  shim + signed grub + tiny grub.cfg searching the label; /boot/grub menu;
  /live/{vmlinuz,initrd.img,filesystem.squashfs}), p3 "reely-data" made on
  first boot by an init-premount script (sgdisk -e, new partition, mke2fs,
  persistence.conf "/ union"), so live-boot keeps everything. On each new
  box (DMI hash) reely-live.service runs `reely-setup --no-start --keep-boot
  --offline` before reely (the stick's web login is fixed: reely/reely,
  set at build time; old
  asound.conf/vaapi drop-in of another box dropped first).
  Installing: reely (Installer, QML singleton + /api/install) drops requests
  in /var/lib/reely-install/inbox; reely-install.path starts
  reely-install-helper (root): lists disks (lsblk; never the medium's disk,
  >= 7.5 GB), or partitions (bios/EFI 512M/root ext4 "reely-root"), rsyncs
  the running overlay root (-aHAXx, progress), writes fstab, purges
  live-boot and the stick's units, dpkg -i grub-efi-amd64 or grub-pc from
  /usr/share/reely/live/debs (kept on the stick: offline), grub-install
  (EFI: --force-extra-removable), reely-setup --offline in the target (boot
  picture for that box's GPU), update-initramfs/update-grub, the admin user
  (chpasswd, authorized_keys). Admin password is only ever in memory and
  in the one request file. Tested end to end in QEMU, on real Debian 13
  (0.17.0, built here once deb.debian.org was allowed; security updates
  from deb.debian.org/debian-security; REEL_LIVE_CHROOT_HOOK put the
  sandbox's proxy into the chroots): package built in trixie with all 17
  test suites passing (Qt 6.8.2), stick boots with Secure Boot (MS keys) and
  in BIOS mode, boot picture, data partition made and kept, Install tile,
  install onto NVMe from the web API (and earlier from the TV, hold OK),
  installed disk boots alone with Secure Boot, the stick's settings and web
  password, SSH key + sudo, no live-boot or stick units left. Ubuntu 26.04
  works as a stand-in too (REEL_LIVE_DISTRO=ubuntu, plain http mirror).
- **USB**: `deploy/usb/build-usb.sh` (asks for your admin password; the
  admin can't be `reely`, the app's own unprivileged account), boot
  the box from the stick, one Enter, fully automatic; first boot installs
  (drivers, build, retroarch + five libretro cores, yt-dlp seed).
- **Updates (0.19.0)**: releases are tags on GitHub (TrisDel/reely).
  .github/workflows/release.yml, on a push to main with a version that has
  no GitHub release yet (or a `v*` tag; tags can't be pushed from the dev
  sandbox, so the workflow makes the tag with the release): checks
  CMakeLists.txt and CHANGELOG.md, builds and tests in debian:trixie
  (deb/build-inside.sh), then deploy/release/make-repo.sh makes a flat apt
  repository (Suites ./; Packages, Release, InRelease, Release.gpg; the
  newest 3 debs; notes.json = CHANGELOG sections, markdown code marks
  dropped) signed with the secret REELY_SIGNING_KEY (ed25519, fingerprint
  4F0F618686D44008A891304C7BBBFD83BC6CB6D1; the workflow refuses a key
  that isn't deploy/apt/reely-archive-keyring.gpg), pushed to the
  gh-pages branch under apt/ (GitHub Pages) plus a GitHub release. The
  package ships the keyring (/usr/share/keyrings) and
  /etc/apt/sources.list.d/reely.sources (a conffile). On the box:
  Updater (QML singleton + /api/update) drops requests in
  /var/lib/reely-update/inbox; reely-update.path starts
  reely-update-helper (root): check = apt-get update + `apt-get -s
  full-upgrade` parsed (reely's new version, the others, a kernel), notes
  fetched from the repository's notes.json (only versions between the two);
  install = apt full-upgrade with Status-Fd progress (download 0-40,
  install 40-99), --force-confold, `dpkg --configure -a` and one retry on
  failure, autoremove, clean. The reely package's postinst restarts reely,
  whose new Updater reads installedAt and shows "Updated to reely X".
  reely-update-check.timer checks daily (15 min after boot, then 1 day,
  3 h random delay). Tested end to end in QEMU at 0.19.0: an installed
  0.17.0 box upgraded by apt from a local copy of the signed repository,
  then 0.19.1 (a test build) found by the daily-check path, shown on the
  TV's Update tile with its notes and 7 real Debian security updates,
  installed from the TV with progress, reely restarted into 0.19.1.
  Source installs: deploy/switch-to-package.sh (adds the repository,
  installs the package, deletes the build's files under /usr/local via
  install_manifest.txt, marks install.sh's build packages auto and
  autoremoves them). The old way still works there:
  `sudo /opt/reely/deploy/update.sh reely-X.Y.Z.tar.gz`.
- **With the panel on the same machine** (another management app on the box,
  Go, its own project): checked at 0.7.0. reely touches nothing the panel
  owns (network, nftables, dnsmasq, apt sources, boot). Interactions:
  reely takes tty1 (`Conflicts=getty@tty1`; the panel's on-screen console
  goes, Ctrl+Alt+F2 still works since cage runs with -s); the panel's
  firewall decides about port 8080 (open it for the LAN on its Firewall
  page); its Jellyfin (Media/Apps, Podman, host network, 8096) is reached
  over loopback, and discovery asks 127.0.0.1 too since the firewall drops
  the broadcast reply path. On a Pi (no PCI GPU, no VA-API) video is CPU-
  decoded or transcoded by Jellyfin, whose container has no GPU either.
- **Manage**: browser to `http://reely:8080` on the LAN.
- Box logs: `sudo journalctl -t reely -f`. (Not `-u reely`: PAMName=login
  moves cage and reely into a login session scope, so their lines aren't
  filed under reely.service; SyslogIdentifier=reely labels them.)

## Conventions that keep this maintainable

- C++ owns data and the network; QML owns presentation. No URL building or
  JSON parsing in QML.
- Every external tool is replaceable per-test via env vars, the house
  pattern: REEL_YTDLP, REEL_YTDLP_DOWNLOAD, REEL_YTDLP_RETRY_MS, REEL_GAMES_DIR,
  REEL_LIBRETRO_DIR, REEL_RETROARCH, REEL_WLR_RANDR, REEL_HWDEC, REEL_MPV_LOG,
  REEL_SHOW_CURSOR, REEL_CONF... Tests never touch the network or real HW.
- reely.conf ([web]/[highlights]/[audio]/[display]/[home]) documents itself;
  changed settings need `systemctl restart reely` (the web UI has a button).
- Warnings are errors for first-party code (-Werror -Wshadow...).

## Sharp edges (learned the hard way)

1. **moc silently dies on `//` inside `R"(...)"` raw strings** — a Q_OBJECT
   .cpp with a URL in a raw string compiles fine but produces no metaobject
   ("undefined reference to vtable"). No raw strings with URLs in moc'd files.
2. **Qt's HTTP-server header API exists only in fragments**: 6.8 none, 6.9
   WellKnownHeader/setHeader, 6.10 QHttpHeaders/setHeaders. reely therefore
   sets NO response headers; auth is page-side.
3. **Qt 6.10's Qt6HttpServer config requires Qt6WebSockets dev package** even
   if you never use WebSockets; both are in install.sh.
4. **`git apply` here applies a patch atomically** — one failed hunk means
   nothing landed. Use `--exclude` for files handled separately.
5. **Q_ASSERT skips its argument in release builds** — never put open()/write
   side effects inside it.
6. **The USB image carries only committed work** when built in a git
   checkout (build-usb.sh clones it). In an unpacked release folder it
   takes the folder as it is.
7. **Minimal Debian has wget but no curl** — install.sh uses wget.
8. **The QML module URI must not equal the executable's name.** Both get
   an entry in the build folder (`build/reely/` vs `build/reely`); with URI
   `reely` and target `reely` the link fails ("Is a directory"). The URI is
   `Reely`.
9. **`QSettings::status()` reports AccessError after writes that worked**
   (seen on Qt 6.4 and 6.8.3); don't fail on it.
10. **yt-dlp needs a JavaScript runtime for YouTube** (2025.11+): Deno by
    default; Node only from 22 (Debian 13 has 20); QuickJS is too slow.
11. **A command or option must never come from settings unguarded**: feed
    URLs are checked to be http(s) and passed after `--`.
12. **Root never writes in ~reely**: install.sh puts reely.conf and yt-dlp
    there via `runuser -u reely` (a planted symlink would otherwise give
    reely root). Keep it that way when adding install steps.
13. **An unquoted `a, b` in reely.conf is a QStringList** to QSettings, and
    `.toString()` on it is empty: read list settings with a check for that.
14. **apt speaks the box's language**: parse `apt-cache` output under
    `LC_ALL=C` (a Dutch box said "Kandidaat:" and nothing got installed).
    And never source /etc/os-release into the script's own scope: it sets
    VERSION, NAME, ID.
15. **Plymouth 24's script plugin crashes without plymouth-label**
    (NULL console viewer in script_lib_sprite_refresh). Keep plymouth-label
    wherever plymouth is installed. On Ubuntu the initramfs hook also takes
    the theme only from the default.plymouth alternative.
16. **cage 0.2.1 (wlroots 0.19) aborts if a client asks for fullscreen
    before its first commit**: Main.qml goes full screen after frameSwapped.
17. **A live system's sshd needs keys made before `sshd -t`** (host keys
    are deleted from the image so sticks don't share them).
18. **The TV is the way back into the web page**: hold OK on the TV tile
    (ConnectView: address, QR, user, password; New password via
    BoxInfo::newWebPassword, applied at once by WebServer::reloadLogin and
    signing phones out). Whoever holds the remote is trusted.
19. **The phone app (app/, 0.18.0)**: Expo SDK 58 + expo-router; tested
    here with tsc, node tests of src/lib/logic.ts, an iOS bundle export,
    an iOS prebuild (Info.plist: Local Network, Bonjour _reely._tcp,
    camera, NSAllowsLocalNetworking), and tests/against-box.ts driving a
    real reely (26.04 chroot + fake Jellyfin with a 2-audio-track film):
    16 checks incl. artwork, seek, subtitles, stop, unpair; and the TV's
    QR read off the screen (zbarimg) and paired with. Not run on a phone
    from here: the screens themselves, the camera, Bonjour discovery and
    the volume-button trick (VolumeManager holding the phone at 0.5) are
    unverified until it runs on the iPhone. `expo install` needs
    EXPO_OFFLINE=1 here (api.expo.dev is blocked); .npmrc has
    legacy-peer-deps (react-dom's peer range vs react 19.3.0).
20. **The phone library (0.20.0)**: src/library/PhoneLibrary implements
    src/web/LibraryApi (WebServer only knows the interface; test_web uses a
    stand-in). It calls the Backend directly (fetch/librarySource/
    fetchItem/seasonsSource/episodesSource/nextUp/searchSource), never the
    TV's models (home is the TV's HomeModel, read only). Routes answer with
    a QFuture<QHttpServerResponse> (QPromise, 20 s timeout → 504); works on
    Qt 6.8 and 6.10. Items go out with picture KEYS (sha1 of the server
    URL); /api/library/image/KEY fetches only known keys (cached, 48 MB),
    so the box can't be used to fetch arbitrary URLs. play/played/favorite
    take ids that were handed out (m_known). Play: LibraryClient::
    playRequested → Main.qml; if the player shows, pendingPlay + player.
    stop(), then onClosed plays it. Tested: test_web phoneLibrary, curl
    against real reely + fake Jellyfin (incl. switching while playing,
    resume), app/tests/against-box.ts REELY_LIBRARY=1 (13 checks). App:
    library/[id]/index (home+search), items/[parent] (grid+filter),
    item/[item] (details, seasons, episodes); BoxTabs (Remote | Library,
    router.replace). `npx expo lint` is clean (React's compiler rules: no
    setState in effect bodies, no ref writes during render; the pad uses
    responder props, not PanResponder). Screens not yet seen on a phone.

## Testing on Qt 6.8

Debian 13's Qt is 6.8.2; a dev box may have older (Ubuntu 24.04: 6.4, no
QtHttpServer). An Ubuntu 25.04 (plucky, Qt 6.8.3) system folder made with
`debootstrap plucky DIR http://archive.ubuntu.com/ubuntu` plus the install.sh
package list (universe enabled) builds and runs everything, the web server
included: `chroot DIR sh -c 'cd /src && cmake ... && ctest'` (mount proc).
On Qt 6.4, three swaps make a check build: `REQUIRES 6.4`,
`engine.load(QUrl("qrc:/Reely/qml/Main.qml"))` for `loadFromModule`, and the
Wayland branch in MpvItem off; QtQuick.Effects (6.5+) needs a stand-in
MultiEffect on QML_IMPORT_PATH.

## Known limitations / sensible next steps

- ROM artwork (local image beside the ROM file; scraping later); PS1 and
  beyond; 64 MB upload cap per ROM (raise for disc systems).
- Login is page-side basic-auth over HTTP on the LAN; the upgrade path is a
  PIN shown on the TV. Don't expose port 8080 beyond the LAN.
- The sports apps depend on YouTube and on how the channels write their
  titles. yt-dlp updates itself; other titles need a new version of the app.
- The rename reel -> reely (0.7.0): fresh installs only; a box running
  `reel` keeps that user/config/service until reimaged (two services would
  fight over tty1 - disable `reel.service` first).
- Not done from the 0.7.0 review: a Host-header check against DNS
  rebinding (the random password covers most of it), a body-size limit
  before Qt buffers an upload (Qt 6.8 has none; reely.service's MemoryMax=2G
  and OOMScoreAdjust=500 contain it), a static
  QML-singleton-instance for GameLibrary (it's created lazily, by
  AppsHome, so /api/games answers 503 until the launcher has shown once),
  "Today"/"Yesterday" labels not refreshing past midnight.

## Backlog (decided to do later)

- **Netflix (and similar) as a launcher tile** (raised 2026-10-23). A full-
  screen browser with Widevine, started like RetroArch for Games; Home
  returns to reely. Findings so far:
  - Use Debian's `firefox-esr` (140 on Debian 13; it fetches the Widevine
    plugin itself), not Chrome (needs Google's apt source on the box).
    Start it with `--kiosk https://www.netflix.com` and a profile of its own,
    so Netflix stays signed in.
  - Netflix officially supports Chrome 117+ / Firefox 129+ on Linux up to
    1080p (help.netflix.com/node/23742), "on some computers", no support.
    No 4K/HDR; most likely stereo only.
  - Protected video is decoded by the browser, maybe without VA-API: test on
    the GK41 (J4125) before building anything.
  - The Netflix site wants a mouse: plan a touchpad mode on the phone
    remote while the browser is open (player keys work: space, arrows).
  - First step: a manual test on the box (stop reely, run Firefox in cage
    on Netflix, play something, start reely again).
- **The physical remote** (design canvas "reely remote: hardware"): layout B
  chosen, the reely finish (graphite, orange Play/Pause, orange ring around
  OK, "OK" on it), Mute top left, top right left free. Volume side buttons
  are drawn, but not decided for the hardware. Next: custom PCB (XIAO
  nRF52840, low-profile switches, one rocking clickpad), ZMK firmware,
  case for a print service (nylon MJF or resin), about 12-14 mm thick. The
  earlier perfboard version (~/reely-remote) is superseded.
- **Multiple servers, later**: switching while a film plays keeps playing
  it (reports then go to the new server); servers are per box, not per
  person (no user switching on one server yet).
- **"Pair a remote" in the phone remote's settings drawer**, so a Bluetooth
  remote can be paired without `bluetoothctl` (BlueZ over D-Bus; the box's
  controller is "media").

## History

Long development via a ~40-patch series; full story in `git log`. The test
suite is the safety net — run it before every image build.

## Power and backups (0.21.0, 0.22.0)
- Shut down: Updater::shutDownBox() emits aboutToShutDown (Main.qml stops
  the player, shows "Shutting down…"), then after 2 s sends "poweroff" to
  reely-update-helper (systemctl --no-block poweroff). Refused while an
  install is asked for or at work (a waiting check may be replaced).
- src/core/Power (QML singleton): the sleep timer ("timer" with an end
  time, or "end": Main.qml calls playbackEnded() when the player closes),
  "when nothing happens" (power/idleHours in reely.conf; idle = no
  activity() and not busy, busy = playing unpaused, a game, installing or
  updating), and the 60 s warning (any key: userActivity → activity()). At
  zero: shutDownNow → Updater::shutDownBox (main.cpp). Tests use
  setTimings(). The remote state carries "power" during the warning.
- Wake-on-LAN: reely-setup writes reely-wol.service (ethtool -s IFACE wol
  g for wired, real NICs at each boot; $$ escapes in the unit). /api/info
  "wake": the default route's NIC (/proc/net/route), MAC, broadcast,
  wired. App: modules/reely-wake, a local Expo module, Android only
  (Kotlin DatagramSocket broadcast, ports 9 and 7); on iOS
  requireOptionalNativeModule gives null (needs Apple's multicast
  entitlement; add platforms "apple" + Swift + the entitlement once
  granted). The Kotlin hasn't been compiled here (no Android SDK): the
  first EAS build is its compile check.
- Backup: GET /api/backup = {"reely-backup": 1, version, created, files:
  {name: base64}}, names "settings" (QSettings().fileName()),
  "saves/…", "states/…" (~/.config/retroarch), "boxart/…"
  (GenericDataLocation/reely/boxart); 64 MB at most. Restore validates
  every name (known place, no "..", no empty parts) and the base64 before
  writing anything (QSaveFile), then restartRequested.

## Screensaver videos on the box (0.23.0)
- src/core/ScreensaverClips (QML singleton, made in main.cpp so the web
  page has it at once): the folder GenericDataLocation/reely/screensaver;
  clips() = [{url (file://), file, name, seconds, bytes, set, onBox}]
  (names and lengths of the ready-made set from its table; others: file
  name, seconds 0).
- The ready-made set "nasa-earth": 12 files from archive.org/download/…
  (NASA JSC items marked Public Domain Mark 1.0, checked on each item's
  page: ISSVideoResourceEarthViews720p, ISSVideoResourceExteriorViews720p,
  Time-lapseAstronautPhotographyOfEarth; the .mov originals, 720p H.264).
  Downloaded one after another into ".NAME.part" (QNetworkAccessManager,
  written as it arrives, 60 s transfer timeout), resumed with a Range
  request (200 = start over, 416 = already whole), renamed when done. A
  space check (sizes from the table + 512 MB spare) comes first.
- Uploads: POST /api/screensaver-upload?file&offset[&total] appends to
  ".NAME.upload" (pieces ≤ 16 MB, in order: 409 with "have" otherwise);
  &done=1 renames it, never over another file ("name (2).mp4"). Names:
  plain, no folders, not hidden, a video suffix (fileNameOk).
- Screensaver.qml: localClips (from clips() at each start) + the server's
  ItemListModel as one pool (poolCount/poolAt, box first); videoMode no
  longer needs a server. A box clip plays its file directly ({method:
  "DirectPlay"}); with seconds 0 the segment plan waits for mpv's duration
  (planNow, or 1.2 s after start), seeking before the fade-in.
- Test: test_web screensaverVideos (a local QHttpServer as the video site:
  resume, 404, uploads, names, removal).

## Apple's aerials (0.24.0, replacing the NASA set)
- Places (0.46.0): `pointsOfInterest` in Apple's list has a key per second, whose
  text is in `TVIdleScreenStrings.bundle/en.lproj` (a binary property list, read
  by `ScreensaverClips::strings`). Lists from before this are fetched once more.
- Catalogue: Apple's tvOS 26 resources tar (two URLs, tried in order;
  feeds listed at gist.github.com/theothernt/57a51cade0c12c407f48a5121e0939d5),
  ≤ 16 MB, entries.json found by name inside (tarMember, plain ustar).
  Per asset: id, accessibilityLabel, timeOfDay, scene (tvOS 26: "space"
  on space shots), url-1080-H264 (the only tier used: AVC plays on every
  box). Cached in the folder as .apple-aerials.json (names survive
  offline), refreshed after a week; sizes by HEAD, 4 at a time.
- Groups (groupOf): scene first, else comp_GMT/_ISS_ in the URL = space,
  name keywords for sea creatures and cities, the rest nature. Files:
  apple-<id hex, 12>.mov. get {"groups", "each"}: per group, places not
  on the box yet first, up to "each" in total on the box (0 = all).
- TLS: sylvan.apple.com chains to "Apple Root CA" (not in Debian).
  trustApple() ignores only missing-root errors, and only when the chain
  holds "Apple Server Authentication CA" (SHA-256 efd0c335…caceb, valid
  to 2029-03-08: after that, pin its successor). Test: test_web
  screensaverVideos makes a root → intermediate → leaf chain with openssl
  and checks both the pinned and a wrong pin.
- The NASA files stay nameable and removable (kNasaFiles), not offered.

## Sound check and admin logins (0.25.0)
- src/core/SoundCheck (made in main.cpp, web only): reads /proc/asound
  (cards, pcm, cardN/eld*: monitor_present, monitor_name) and
  /etc/asound.conf (hw:CARD=,DEV=) or [audio] device; REEL_ASOUND and
  REEL_ASOUND_CONF in tests. test(): src/player/TestTone (its own libmpv,
  vo=null, av://lavfi sine 660 then 880 Hz; the output in use through
  alsa/default, others alsa/plughw:CARD=,DEV=). use(): Updater::ask
  ("sound") → the helper writes asound.conf (reely-setup's template, for
  an output in /proc/asound/pcm only) → [audio] device dropped → reely
  restarts.
- Updater::ask(action, fields): the helper's jobs other than updates,
  answered in answer.json ({id, action, ok, message}), status.json left
  alone; the request file 0600 (it can hold a password). answered()
  within 60 s.
- Admin: POST /api/admin (basic auth only) → ask("admin") → the helper:
  the installer's name/password/key rules, getent passwd: an existing
  login only if uid 1000-59999; useradd with sudo,adm,video,render,audio,
  input; chpasswd on stdin; authorized_keys without doubles; systemctl
  enable --now ssh. GET /api/admin lists uid ≥ 1000 logins with a shell
  (REEL_PASSWD, REEL_SSHD in tests).
- The page: Cache-Control: no-cache on / (0.24.0's cached page).
- Tests: test_web soundAndAdmin (the test answers as the helper),
  pageNotCached; tests/deploy/test_update_helper.sh: sound and admin.

## Video apps (0.26.0)
- src/videos/VideoSource.h: what an app is (id, name, search, channel,
  cancel, channelFromText). YouTubeSource: reely's yt-dlp (HighlightsProvider::
  program()), --flat-playlist, "--" before anything typed. main.cpp hands
  sources to VideoHub::addSource; everything else is shared.
- VideoHub (QML singleton Videos): videos.json (channels, later, watched;
  in backups as "videos"), ~/.cache/reely/videos-feeds.json (12 newest per
  channel, asked again after 30 min, 2 at a time), [videos] off= in
  reely.conf. The web page can only play keys handed out before (m_known).
- QML: AppsHome has two TileRows (an inline component can't see the page's
  ids: `launcher`); VideosView (home, channels, later, channel),
  VideoSearchView, VideoCard, LetterKeys (shared with SearchView).
  PlayerView.playVideo = playHighlight + a start position + videoPosition.
- HackerTube (next): the list is ODC-By 1.0, credit HackerTube and
  open-index/hacker-news; its videos play from YouTube. PeerTube: Sepia
  Search (/api/v1/search/videos, no key); yt-dlp plays its pages.
- Sandbox: screenshots of playing video under Xvfb are black or torn
  (software GL); pause first.
- Tests: test_videos (a stand-in yt-dlp), test_web videoApps.

## Apps from outside reely (0.36.0)
- The plan has five steps; this is step 2 (running them). Next: a public
  repository `reely-apps` with checks and signing, then the store part of the
  Apps page.
- src/apps/AppRunner: one Deno process per app, a JSON line in and out
  (marked, so what an app prints can't be taken for an answer). The app's
  code travels as a data: address inside boot.ts and the import map says no
  to every file:, because importing a file reads it without asking.
- src/apps/OutsideApp: a VideoSource with outside() true. VideoHub gives it
  Continue watching, Watch later and search; Shelf keeps it off until added.
- qml: OutsideView (first page, Watch later), OutsidePageView (a film),
  OutsideRows (posters or wide cards), AddAppSheet (which websites).
- Trying one out: REEL_APPS_SITE="https://archive.org=http://127.0.0.1:18095"
  puts tests/fake_archive.py in the place of its website.

## Removing an app completely (0.37.0)
- AppShelf::setErasable (main.cpp): which apps, what they keep (counted) and
  how to let go of it: VideoHub::forget and, for an
  app from outside, its folder in the cache. A new app that keeps something
  has to delete it there.
- Agreed with the owner: TV, Games, Music and Weather stay part of reely. The
  others move to the store once it's there; a box that uses them keeps them.

## The store (0.38.0)
- src/apps/AppStore reads the signed list, installs, updates and takes back.
  Shelf shows what it offers; adding an app from outside always goes through
  the store (AppShelf::setStore), then place().
- The store's signing key is a secret of the reely-apps repository
  (APPS_SIGNING_KEY); its public half is data/store-key.pub. A new key means a
  new reely release first.
- Trying it out without GitHub: REEL_STORE (an address that ends in /) and
  REEL_STORE_KEY (a public key). tests/test_store.cpp does the same.
- NBA (0.39.0) and MLB (0.40.0) left the program and are in the store,
  together with NFL. A box that used them gets them back by itself
  (AppStore::moveOut, called in main.cpp).
- "reely": 4 (0.40.0) adds nothing; it keeps the MLB app away from older
  boxes, which still have their own MLB. Do the same (5) for the next move.
- "reely": 3 (0.39.1): home may be a generator, each yield is the page so far
  (AppRunner "part", VideoHub::Home::partly). VideoHub::lookAhead asks the
  added apps while the home screen shows.
- "reely": 2 in app.json (OutsideApp::kKit) means the app may use youtube.*
  and from/to. reely runs yt-dlp for it (AppRunner::setHelper,
  OutsideApp::help, YouTubeSource::details). tests/fake_ytdlp.py stands in for
  yt-dlp, here and in reely-apps.
- The NBA app cuts the "Nightly Recap" of the NBA's channel into its chapters.
  Without chapters it shows the longer video of each game.
- Standby (0.41.0): never tried on real hardware by the one who wrote it. The
  test on the TV is the guard: "standby/trying" is written before a try, and if
  it's still there at the next start, standby is off again.
- Settings and Bluetooth (0.42.0): built against a stand-in for BlueZ
  (tests/fake_bluez.h), not against a real dongle or controller. If pairing
  goes wrong on a box: `journalctl -u reely -u bluetooth`, reely logs every
  refused request with BlueZ's own words.
- 0.42.1: the PS5 controller pairs on the owner's box (the first tries failed on
  the wrong button).
- Asked for: another start-up animation. The owner has a prompt for ChatGPT and
  sends the pictures.
- "reely": 5 (0.43.0): YouTube and PeerTube are in the store. "follow": true,
  channel(), by/at/live on a card, youtube.search, peertube.*, and memory.
  AppStore::moveOut puts them back on boxes that had them, in the same place.
  tests/store-apps holds copies of both for test_outside: copy them again from
  reely-apps when they change.
- "reely": 6 (0.47.0): pages to read. article() cards, Page.read blocks,
  qml/ReadView.qml, and Wiki Reader in the store. The store's check knows an
  app to read needs open and not play.
- "reely": 7 (0.48.0): sound and album cards, radio.* and podcasts.* through
  src/videos/Listening (Radio Browser, Apple's search, feeds read by reely).
  Radio and Podcasts are in the store. tests/fake_listening.py is the same in
  both repos.
- "reely": 8 (0.49.0): settings in app.json, AppSettingsView, settings() in
  the kit. Radio and Podcasts 1.1.0 choose their country.
- "reely": 9 (0.50.0): screen cards, screen/key/tick, ScreenView, and apps
  with "sites": [] (no --allow-net at all). Memory and Clocks are in the store.
  Colours from apps are #rrggbbaa; OutsideApp turns them into Qt's #aarrggbb.
- "reely": 10 (0.51.0): watch in app.json and main.ts, NoteBanner, the
  permission as reely's own switch at the top of the app's Settings. Launches
  is in the store (Launch Library 2, about 15 questions an hour without a key).
- Moments (0.52.0): reely's own app for photos and videos from Immich and/or a
  shared folder (reely-share-helper mounts it; cifs-utils is a dependency now),
  and on the screensaver. Photos from the folder have no place names yet:
  offline names from GeoNames would be next. Then Weather gets animations and
  more details (asked for), then features 6 to 10 of the kit.
- Weather (0.53.0): a moving sky (WeatherSky.qml, icons/weather) and "more
  about today" under Down. The owner asked for it like Apple's weather.
- 0.53.1: Moments' sign-in had plain TextFields, which a remote can't type
  into (no keyboard appears). Typed screens use TvForm.qml or LetterKeys.
  LoginView.qml (Jellyfin) still has TextFields: the same problem.
- 0.53.2: the owner's Immich has password sign-in off and OAuth on (with
  2FA there), so Moments connects with an API key. Addresses: internet names
  on https first, home addresses on :2283 first.
- 0.54.0, kit 11: charts and maps in `read` (OutsideApp::chart, ::map;
  ReadView.qml draws them). Map tiles from tile.openstreetmap.org with a
  reely User-Agent and PreferCache (DiskCacheNamFactory.h). REEL_MAP_TILES
  points at stand-in tiles for testing (/tmp/tiles.py draws z/x/y and real
  places as squares). Next free kit number: 12.
- 0.55.0, kit 12: "ask/tell <app> …" (VoiceWords, before manners are taken
  off) → Videos.ask → the app's voice(words) → {say, open, play, search};
  Main.qml's onVoiceAnswered, Voice.tell() shows the answer. Next free: 13.
- 0.56.0: LoginView uses TvForm (no TextFields left). MomentsPlaces: data/places.qz
  (tools/make-places.py, GeoNames cities1000 via the reverse_geocoder
  package), nearest within 25 km, for folder photos. Store icons on demand
  (AppStore::wantIcon from AppsView when a card is on screen). Still to do:
  kinds of apps and a search in the store, once it has about 20 apps.
- 0.53.3: the owner's box was killed by the kernel (out of memory, ~3 GB)
  every few hours. glibc kept freed memory of big decoded pictures; main.cpp
  sets M_MMAP_THRESHOLD and M_ARENA_MAX. Measure with VmRSS in
  /proc/PID/status on the test TV, with SS=15 for the screensaver.
- Releases go out as a pull request: this chat may push branches but not
  main. Push a branch, open a PR with `gh api repos/TrisDel/reely/pulls`, and
  the owner merges it.
- Watch out: `QSet(list.split().cbegin(), list.split().cend())` builds from two
  different copies and crashes. Keep the list in a variable first.
- A QML file that doesn't load isn't caught by ctest: always open the changed
  screens on the test TV before a release.
- Being built, one at a time, each released before the next (the owner said to
  go on without waiting for him): apps with their own screen together with the
  controller, short messages over what plays, maps and charts, voice for apps,
  the phone as a second screen, home devices with permission, and signing in
  (last, without API keys).
- Bluetooth and standby work on the owner's box, and the PS5 controller wakes it.
- Asked about: searching and commands by voice, kept local.
- Texts: write whole, natural sentences, the way you would say them. The owner
  asked for that explicitly.

## Voice control (0.44.0)
- The phone (app 1.12, `app/src/components/Voice.tsx`, `lib/speaking.ts`) sends
  16-bit sound while the button is held: `POST /api/voice/start|sound|stop|drop`,
  one request at a time. `GET /api/voice` gives the state, `/api/voice/switch`
  switches it.
- `src/voice/Voice` (QML singleton) runs `deploy/reely-voice`: Python with
  ctypes to Vosk's library, fetched with its model on switching on, checked with
  SHA-256, in `~/.local/share/reely/voice`. It stops after ten idle minutes.
- It listens in two ways at once: only the commands, and commands plus every
  title. A whole command wins (next to 3000 titles "pause" was heard as "class").
  The slow way, with every word there is, runs only after "search", "find",
  "look" or when something wasn't understood.
- `src/voice/VoiceWords` turns words into a wish, without Qt objects: numbers and
  years as they're said, the closest title (0.75 alike or better). main.cpp does
  keys, volume and playing; Main.qml `doVoice` does the rest.
- Titles come from `Backend::titles` in parts of 400, asked again after six hours.
- Tests: `tests/test_voice.cpp` with `fake_voice.py` (what's "said" is text), and
  `.github/workflows/voice.yml` with the real model and a computer voice (weekly).
- Episodes (0.46.0): `VoiceWords` finds which one, `src/library/Episodes` looks it
  up. "Season to" is two and "episode for" is four. After "play" and the like, the
  commands only win when it's one whole command: with "is" among the words, "the
  office" was heard as "the off is". Every loose word that's added can do that, so
  run `voice.yml` after changing the lists.
- Plex's OnDeck is often empty (not watched for 16 weeks, or a season just
  finished): `PlexBackend::whereYouWere` works it out from allLeaves. The stand-in
  shows that with `fake_plex.py --off-deck`.
- The phone remote (app 1.14): a swipe area (`lib/glide.ts`, tested) instead of
  the round pad, six buttons with a job each (`lib/buttons.ts`), the volume at the
  side, and Remote | Library as a switch at the top. Saved on the phone.
- While something plays, the screens never wait for mpv (`set()` in MpvItem): a
  blocked `mpv_set_property` once stopped the whole TV.
- Hands-free (0.45.0, a test): `POST /api/voice/room`, and then sound without
  end; every piece is answered with how it's going (`Voice::roomStatus`). The
  helper's `Room` listens for a name, then for a command, and ignores what's five
  times softer than whoever said the name (the film, turned down).
- Vosk can't hear a name while a film talks (0 to 3 of 16). The name is caught by
  microWakeWord's ready-made "Okay Nabu" (Apache 2.0, 2 MB, hardly any work),
  used with ctypes and without numpy. `SURE` is 0.3 where its makers say 0.85: in
  19 minutes of talk it still wasn't wrong once. With computer voices: 16 of 16
  in a quiet room, 15 with a soft film, 11 with a film a third as loud as the
  speaker, 7 with one half as loud (`tests/voice_room.py`).
- If hands-free turns out to work in a real room: train a name of our own
  ("Hey reely") for microWakeWord, take the film's own sound out of what the
  microphone hears, and a microphone that stays on the table.
- Not done: the PS5 controller as the microphone (over the cable it's an ordinary
  USB microphone; over Bluetooth Linux doesn't offer it), other languages.
