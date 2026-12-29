<p align="center">
  <img src="icons/reely.png" alt="reely" width="150">
</p>

<h1 align="center">reely</h1>

<p align="center">
  <b>Your films and series on the big screen, as calm as an Apple TV.</b><br>
  A small PC under the TV, a simple remote, and nothing in the way.
</p>

<p align="center">
  <a href="https://github.com/TrisDel/reely/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/TrisDel/reely?label=release&color=f5a623&style=for-the-badge"></a>
  <img alt="Jellyfin" src="https://img.shields.io/badge/Jellyfin-supported-00a4dc?style=for-the-badge&logo=jellyfin&logoColor=white">
  <img alt="Plex" src="https://img.shields.io/badge/Plex-supported-e5a00d?style=for-the-badge&logo=plex&logoColor=white">
  <img alt="Debian 13" src="https://img.shields.io/badge/Debian-13-a81d33?style=for-the-badge&logo=debian&logoColor=white">
</p>

---

reely turns a small, quiet PC into a TV box. Switch it on and you're on a
shelf of big app tiles. Pick **TV** and your Jellyfin or Plex library is
there: what you were watching, what's next, everything else. It plays almost
any file, starts where you left off, and stays out of the way while you
watch.

Next to your films there's music, retro games, the weather, YouTube and a few
more. Keep the apps you like on your home screen and take the others off.

## ✨ What you get

| | |
|---|---|
| 🎬 **Your library, beautifully** | Big artwork, Continue Watching, Next Up, whole seasons at a glance, cast and "More like this". |
| ▶️ **Plays almost anything** | 4K and Dolby sound. If the box can't play a file, the server converts it without you noticing. |
| 🗣️ **The right language, automatically** | Audio and subtitles follow your preferences, and what you pick for a series is remembered for every episode. |
| 🎞️ **Smooth films** | The TV switches to the film's own frame rate, so slow pans don't stutter. |
| 🔑 **No typing to sign in** | reely finds your server on the network. You approve a code on your phone, and that's it. |
| 🧩 **Your home screen, your way** | Add and remove apps, and put them in your own order, on the TV or the phone. |
| 🔎 **Search everything** | One search over films, shows, videos, music and games, on the TV or the phone. |
| 🎙️ **Say it** | Hold the microphone button on your phone: "play Blade Runner", "back ten seconds", "search YouTube for night trains". The box understands you by itself, without the internet. In English. |
| 📱 **Your phone as a remote** | Scan a QR code on the TV and your phone becomes the remote, with a keyboard for search. |
| 🎵 **Your music** | Albums, artists and playlists from the same server, with covers and an equalizer, while you browse on. |
| 🏀 **Sports highlights** | Short NBA recaps, NFL highlights and MLB games, without spoiling the score. |
| 💻 **Watch it elsewhere** | Take a film along to your phone or laptop at the same second, and back to the TV. In the browser, nothing to install. |
| 🎮 **Retro games** | NES, SNES, Mega Drive, Game Boy and Game Boy Advance, for up to four players, laid out like a film library: by genre, with each game's year, maker and how many can play. Plug in a PlayStation, Xbox or Switch controller, or use your phones. |
| 🌄 **A screensaver worth looking at** | Your own artwork drifting by, or your own aerial clips, with the time in the corner. |
| 🌙 **Standby** | The box can sleep and be back within seconds. You try it first, and your remote, a paired controller or the phone app wakes it. |
| ⚙️ **Settings on the TV** | One tile for Bluetooth, standby, sound, picture, servers, the screensaver and updates. |
| 🔄 **Updates itself** | When there's a new version, an Update tile appears. One press and it's done. |

## 🧩 The apps

| App | What it does |
|---|---|
| **TV** | Your films and series from Jellyfin or Plex |
| **Music** | The music on the same servers |
| **Games** | Retro consoles: put your own games on the box from your phone |
| **Weather** | Now, the next hours and the coming days |
| **Moments** | Your own photos and videos, from Immich and/or a shared folder on your NAS: on this day, trips, people and albums |
| **YouTube** (store) | Search and follow channels, no account needed |
| **PeerTube** (store) | Videos from independent sites, no ads |
| **NBA**, **NFL** and **MLB** | Highlights of every game, without the score. You can add them from the store |
| **Old Films** | Films up to 1930 from the Internet Archive, free to watch. You can add it from the store |
| **Radio** and **Podcasts** (store) | Stations from all over the world, and any podcast, in the music player |
| **Wiki Reader** (store) | Wikipedia to read on the TV: today's article, the most read and this day in history |

You can add, remove and move apps with the **Apps** tile, or by holding **OK**
on any tile. When you remove an app from the home screen, everything you saved
in it is kept, so you can add it back later. You can also remove YouTube,
PeerTube and the apps from the store **completely**, together with
everything you saved in them.

### The store

On the Apps page, under **From the store**, you'll find apps that other people
can make for reely. Before you add one, reely shows what it does and which
websites it can connect to. An app can't see your films, your files or anything
else on your home network.

The apps are updated by themselves. If a new version wants to connect to more
websites, reely asks you first.

Would you like to make an app yourself, or let an AI make one for you? You'll
find everything you need at
[TrisDel/reely-apps](https://github.com/TrisDel/reely-apps).

## 🚀 Getting started

> [!TIP]
> The easiest way is the **live USB stick**. It starts reely straight from
> the stick on any PC, without changing anything on it. If you like it, you
> install it from the TV in a few minutes.

**You need:** a small Intel or AMD PC with HDMI, a TV, and a Jellyfin or
Plex server on your network. A remote helps (a FLIRC receiver with any
remote, or just a USB keyboard), but your phone works too.

1. **Make the stick.** Download `reely-live-….img.xz` from the
   [newest release](https://github.com/TrisDel/reely/releases/latest) and
   write it to a USB stick of 8 GB or bigger with
   [balenaEtcher](https://etcher.balena.io) or
   [Raspberry Pi Imager](https://www.raspberrypi.com/software/) ("Use
   custom"). Both work on Windows, a Mac and Linux, and unpack the file
   themselves. Everything on the stick is erased.

   <details><summary>Or make it yourself, on Debian or Ubuntu</summary>

   ```sh
   sudo apt install debootstrap squashfs-tools gdisk dosfstools mtools debian-archive-keyring
   sudo deploy/live/build-live.sh --write /dev/sdX
   ```
   It takes about 15 minutes the first time, and asks before erasing the stick.
   </details>
2. **Start the box from the stick.** reely starts by itself. Everything you
   set up is saved on the stick.
3. **Connect your phone.** On the TV, hold **OK** on the TV tile. Scan the
   QR code, or open the address shown. The login is user **`reely`**,
   password **`reely`**; you can change it there.
4. **Install it, if you like.** Open the **Install** tile, pick the box's
   disk and hold **OK**. After a few minutes, take the stick out and
   restart. Everything you set up comes along.

> [!IMPORTANT]
> Want to log in to the box later (SSH)? Install from the **phone or laptop
> page** (Settings → Install) and fill in an **admin login** there. Without
> one, reely works fine, but nobody can log in to the system itself.

Other ways to install (a ready-made package, or building on the box itself)
are in the [full guide](docs/GUIDE.md#install-on-the-box).

## 🎛️ The remote

Arrows, OK, Back and Play/Pause are all you need. Holding a button for half
a second does a little extra, just like on an Apple TV.

| Button | While browsing | While watching |
|---|---|---|
| ⬅️ ➡️ ⬆️ ⬇️ | Move around | ⬅️ back 10 s · ➡️ forward 30 s · ⬇️ audio & subtitles |
| **OK** | Open or play | Pause |
| **OK**, held | Options (watched, favourite, …) | Audio & subtitles |
| **Play/Pause** | Play right away | Pause |
| **Play/Pause**, held | | Stop |
| **Back** | Go back | Stop |
| **Back**, held | Home screen | Stop and go home |

With a keyboard: arrows, Enter is OK, Esc is Back, Space is Play/Pause.

## 📱 On your phone

- **In the browser:** open `http://reely.local:8080` (or the address the TV
  shows). You get the remote, a keyboard for searching, and all the
  settings: sound, picture, servers, games, updates.
- **The reely app** for iPhone and Android: pair by scanning the TV's QR
  code, and your boxes are found by themselves. It has the remote, what's
  playing with its picture, audio and subtitle choices, and dragging to
  seek, plus your **library**: browse and search on the phone, and Play
  starts it on the TV. When a game runs, **Play along** turns the phone
  into a controller. See [app/README.md](app/README.md) to build it.

**Watching on the phone or laptop.** Open the web page and press the ▶ button
at the top: Continue watching, your libraries and a search. **Watch here** plays
it in the browser; while the TV plays, **Continue on this phone** takes it over
and **Back to the TV** gives it back. It works at home, on the same network.

> [!NOTE]
> The phone page is plain HTTP for your home network only. Never open port
> 8080 to the internet.

## 🔄 Updates

reely looks for a new version about once a day (and a little while after
the box starts). When there is one, an **Update** tile appears on the home
screen with what's new. To look right away: open **Settings** →
**Updates** on the TV, or in the app tap the box's name → **Check for
updates**. Press **Update now**, and
reely installs it with the system's own security updates and restarts by
itself. You can do the same from your phone.

<p align="center">
  <img src="docs/screenshots/update.png" alt="An update is ready" width="49%">
  <img src="docs/screenshots/updating.png" alt="Updating" width="49%">
</p>

Updates come signed from this project's own package repository, so a box
only installs what really comes from here.

<details>
<summary><b>A box that was built from source</b> (installed with <code>deploy/install.sh</code>)</summary>

<br>

Switch it to the package once. After that it updates like every other box,
and the build tools can go:

```sh
sudo /opt/reely/deploy/switch-to-package.sh
```

</details>

<details>
<summary><b>A box on 0.18 or older</b></summary>

<br>

Install 0.19.0 once by hand. Download `reely_0.19.0_amd64.deb` from
[Releases](https://github.com/TrisDel/reely/releases), copy it to the box,
and run:

```sh
sudo apt install ./reely_0.19.0_amd64.deb
```

</details>

## ❓ Good to know

<details>
<summary><b>I forgot the password for the phone page</b></summary>

<br>

On the TV, hold **OK** on the TV tile. It shows the address, the user and
the password, and **New password** makes a fresh one.
</details>

<details>
<summary><b>Where are the settings?</b></summary>

<br>

On the TV, open the **Settings** tile: Bluetooth, standby, sound (including
sending Dolby and DTS to a receiver), picture, servers, the screensaver and
updates. The phone page has them under the ⚙️ cog, together with games, backups
and the login for the box. Every setting shows what it is now. Everything is also in `~reely/.config/reely/reely.conf`,
explained in the [full guide](docs/GUIDE.md#settings).
</details>

<details>
<summary><b>Switching it off, on and to sleep</b></summary>

<br>

- **Shut down:** hold **OK** on the TV tile → Shut down, or the app's box
  menu, or the web page.
- **Sleep timer:** while watching, hold **OK** → Sleep timer (30 minutes to
  2 hours, or at the end of what plays). Also in the TV tile's menu and
  the app.
- **Standby:** open **Settings** → **Standby and switching off** → **Try
  standby**. The box sleeps for 20 seconds, wakes itself, and then you can test
  whether your remote, your controller or your phone wakes it.
- **When nothing happens:** the same page in Settings, or the web page. The box
  can go to standby or shut down after a few hours of nothing. Either way the TV counts down a minute
  first; any button keeps it on.
- **Turn on from the phone** (Android): switch on "Wake on LAN" once in the
  box's BIOS and use a network cable; the app then offers **Turn on** when
  the box is off.
</details>

<details>
<summary><b>Music</b></summary>

<br>

The Music tile plays the music on your Plex or Jellyfin server: albums,
artists, songs, playlists and search. Signed in to more than one server? The
button at the top right picks the one for music; your films stay where they
are. Hold OK on anything to play it next,
add it to the queue, or go to the album or artist. The music plays on while
you browse; a film, video or game stops it. On the page of what's playing,
Up shows the equalizer big. Covers your server doesn't have are looked up at
[MusicBrainz](https://musicbrainz.org) and the
[Cover Art Archive](https://coverartarchive.org); only the artist's and
album's names are sent.
</details>

<details>
<summary><b>Weather</b></summary>

<br>

Pick your town once, on the TV or by typing on your phone. The Weather tile
shows now, the next hours and the coming days; Left and Right go to your other
places. OK opens the menu: add or remove a place, °C or °F, and the small
weather under the screensaver's clock. Weather data by
[Open-Meteo.com](https://open-meteo.com) (CC BY 4.0, free for non-commercial
use); only the place you pick is sent.
</details>

<details>
<summary><b>YouTube</b></summary>

<br>

The YouTube tile needs no account: search, and hold OK on a video to follow
its channel or keep it for later. New videos from the channels you follow
wait on its first page. On the phone page, ⚙️ → Videos → **Video apps**
searches too, and plays on the TV.

Subscribed to channels on YouTube already? reely doesn't sign in to YouTube,
but there you can bring them all at once: download the list from
[Google Takeout](https://takeout.google.com/settings/takeout/custom/youtube)
(only subscriptions is enough), then choose the zip under **Bring your
subscriptions from YouTube** in Video apps. (reely plays YouTube through
[yt-dlp](https://github.com/yt-dlp/yt-dlp), not through YouTube's own app:
when YouTube changes something it can stop working for a while, and YouTube's
terms don't provide for it.)
</details>

<details>
<summary><b>PeerTube</b></summary>

<br>

[PeerTube](https://joinpeertube.org) is video sites run by people and groups
themselves: no ads, no account. The tile searches them all through
[Sepia Search](https://sepiasearch.org); following channels, Watch later and
going on where you were work as for YouTube. Follow a channel from a video, or
with its address on the phone page. The video comes straight from the site it
is on, so how fast it starts depends on that site. Videos marked as sensitive
are left out.
</details>

<details>
<summary><b>Old Films</b></summary>

<br>

Films up to 1930 that the [Internet Archive](https://archive.org) hands out
for free. OK opens a film's page: the story, Play, Watch later and more films
like it. How sharp a film is, and how good its picture and description are,
depends on who put it there.
</details>

<details>
<summary><b>Game controllers</b></summary>

<br>

Plug one in with a cable, or pair it over Bluetooth: **Settings** → **Controllers
and Bluetooth** → **Pair a Bluetooth device**. It's a remote for all of reely too. The directions
move, Cross or A is OK, Circle or B is Back, and holding OK opens the menu. In
a game, hold the PS, Xbox or Home button for a second to leave. The same
page in Settings shows what's connected.
</details>

<details>
<summary><b>No sound?</b></summary>

<br>

On the phone page, ⚙️ → Sound → **Sound check**. It shows whether reely
itself is muted, where the sound goes and whether the TV is found, and
plays a test sound on each output. Hear it on another one? Tap **Use this
one**.
</details>

<details>
<summary><b>Logging in to the box (SSH)</b></summary>

<br>

Installed it without an admin login? ⚙️ → The box → **Admin login** adds
one: then `ssh name@reely.local` from a computer on the same network.
</details>

<details>
<summary><b>Screensaver videos</b></summary>

<br>

On the phone page, ⚙️ → Screensaver → **Screensaver videos**. Tick the
kinds of Apple TV aerials you like (cities, nature and coasts, under the
sea, Earth from space), choose how many, and the box downloads them from
Apple. **Add your own videos…** sends your own. The screensaver shuffles
them, together with a library called "Screensaver" on your Plex or
Jellyfin server if you have one.
</details>

<details>
<summary><b>Moving to a new box</b></summary>

<br>

On the web page, Settings → Backup → **Download a backup**. On the new box,
**Restore from a backup…**. Your servers, sign-ins, phones, game saves and
settings come along. The file holds your sign-ins: keep it somewhere safe.
</details>

<details>
<summary><b>Something doesn't work</b></summary>

<br>

reely's log tells the story: `sudo journalctl -t reely -f`. For video
problems, see [Diagnosing video decoding](docs/GUIDE.md#diagnosing-video-decoding).
</details>

## 📚 More

| | |
|---|---|
| 📖 [Full guide](docs/GUIDE.md) | Every feature, setting and install method, in detail |
| 📝 [Changelog](CHANGELOG.md) | What's new in each version |
| 📱 [Phone app](app/README.md) | Building and installing the app for iPhone and Android |
| 🧰 [Handover](HANDOVER.md) | How it's built, for whoever works on it next |

Playing in the browser uses [hls.js](https://github.com/video-dev/hls.js)
(Apache License 2.0, [text](web/hls.js.LICENSE)). The place names Moments gives
to photos from a shared folder come from [GeoNames](https://www.geonames.org)
(CC BY 4.0), built into reely, so no photo's location leaves the box. Maps in
apps come from [OpenStreetMap](https://www.openstreetmap.org/copyright)
(© OpenStreetMap contributors).

<details>
<summary><b>For developers: making a release</b></summary>

<br>

Set the new version in `CMakeLists.txt`, add a `## X.Y.Z` section to
`CHANGELOG.md` (boxes show it as "what's new"), and push to `main`. The
release workflow builds the package on Debian 13, runs every test, signs it,
publishes it to the package repository on GitHub Pages, and makes a GitHub
release. Building and testing yourself: [full guide](docs/GUIDE.md#build).
</details>
