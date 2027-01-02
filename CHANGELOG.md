# Changelog

Each release is delivered as `reely-X.Y.Z.tar.gz` (the source folder; a git
`.bundle` works too). The running version is printed at startup
(`reely X.Y.Z`) and shown on the web page. Releases up to 0.6.2 were called
"reel".

## 0.60.2
- After an episode, the TV home puts the focus on the next one: watched to
  the end, the next episode of that show is selected (in Next Up, usually),
  so OK plays it. Stopped half-way, the same episode is selected, to go on
  with it. Before, the focus stayed in Continue Watching, and in Next Up at
  the place it had been, so you had to go down and then left.

## 0.60.1
- "Restart to finish updating" goes away once the box has restarted. The
  note was written when a new Linux kernel was installed, and stayed until
  the next daily look for updates, so the box asked again after every
  restart. Now reely checks for itself whether the box already runs the new
  kernel.

## 0.60.0
- Standby no longer gets stuck when the TV was switched to another input.
  Then the HDMI port can be left half-way through a picture, and a box
  that went to sleep like that sometimes never woke up again: not from the
  phone, not from a short press of its power button. Now the box lets go of
  the screen just before it sleeps (it switches to an empty console for a
  moment) and takes it back after waking, which also gives the TV a fresh
  picture.
- The box's power button: a short press goes to standby (or asks whether to
  shut down, where standby isn't set up). It no longer shuts the box down,
  which Debian did, sometimes even with the very press that had just woken
  it. Hold it down for a few seconds to shut down.
- A standby no longer waits behind the daily look for updates (it happened
  minutes later, out of the blue). It still waits while updates install.
- reely's log says what woke the box: the phone app, the power button or
  the clock. In the light kind of standby a network card doesn't count its
  own wake-ups, so a wake from the phone used to be written down as "by
  hand".

## 0.59.1
- After waking from standby, the remote works again straight away. reely
  gave the focus back to what had it before standby, which was often gone
  by then (the screensaver, or the menu standby was chosen from), so the
  keys did nothing until an app was opened from the phone. Now the focus
  goes to whatever is on the screen, and if it's ever lost somewhere out of
  sight, the next key press brings it back.

## 0.59.0
- Games looks like a film library now. The game you're on is large at the
  top, on a picture from inside the game, with its year, console, genre,
  how many can play it and who made it. Below are rows: Continue playing,
  Play together, then one for each kind of game you have (Platformers,
  Role-playing, Racing and so on). Along the top you can switch to every
  genre, to a row per console, or to All games.
- Every row ends in "See all": the row on a page of its own, in a grid, by
  name, by year or by when you last played. By name, the letters down the
  right jump straight to a letter.
- Pictures fill their cards. In the rows, each card is as wide as its box,
  so a wide SNES box gets a wide card. In the grid, a box of another shape
  sits whole on its own colours, blurred. A game without a box shows the
  picture from inside it, with its name. Every card has its name under it.
- What each game is comes from the libretro database (the one RetroArch
  uses), found by the game's checksum or else by its name, once for each
  game. The pictures from inside the games come from the same place as the
  boxes. Nothing to set up, and no account.
- "Legend of Zelda, The" is called "The Legend of Zelda".

## 0.58.0
- Bring the channels you're subscribed to on YouTube, without signing in to
  YouTube on the box. Google Takeout gives you the list as a zip; choose it
  on the phone page (⚙️ → Videos → Video apps → YouTube), untick any you'd
  rather leave out, and reely follows them all at once. It reads the zip in
  the phone's browser, whatever language Google named its folders in, and
  sends the box only the channels. Ones you follow already are left as they
  are, and reely says so when there are more than the 100 it follows.

## 0.57.0
- The home screen's tiles look like a TV's app icons: every tile floats on a
  soft shadow, and the one you're on grows upwards from its foot, rises on a
  deeper shadow, catches a sweep of light and leans a moment the way you
  came. Its name turns white, the others are a little dimmer.
- New tiles for reely's own apps, in layers: light from the top left, the
  drawing standing off the tile on a soft shadow with a little volume, and a
  light edge. Each drawing is kept in `icons/src`, and `tools/tile.py` makes
  them all again. The store's apps have new tiles in the same style.
- The shadows are one picture for every tile, instead of an effect for each,
  which keeps a slow box smooth.

## 0.56.0
- The live USB stick is made on GitHub for every release and attached to
  it as `reely-live-X.Y.Z.img.xz`, with its SHA-256. Write it with
  balenaEtcher or Raspberry Pi Imager; no Linux computer is needed any more.
- Signing in to Jellyfin works with the remote: the address, the name and
  the password are typed with the TV keyboard (or the phone's), as in
  Moments. A wrong password says so in plain words.
- Photos from a shared folder get place names, without the internet: reely
  has GeoNames' list of every place with 1000 or more people built in
  (CC BY 4.0). A trip from the folder is called "Manhay" or "Durbuy" instead
  of "A trip in October 2026", and a photo's details say where it was.
- The store fetches an app's picture only once its card is on the screen,
  so a store with many apps stays quick. Until then the card shows the
  app's first letter.
- In the store: Wiki Reader 1.1.0 ("ask Wiki Reader about the Eiffel
  Tower"), Launches 1.2.0 ("ask Launches when the next one is") and Podcasts
  1.3.0 ("ask Podcasts to play The Daily") can be spoken to.

## 0.55.0
- Apps can be spoken to (`"reely": 12`). "Okay Nabu, ask Radio to play
  jazz" or "tell Earthquakes to show the map" goes to the app with what came
  after its name. The app answers in a short sentence, shown where reely
  shows what it heard, and can play something, open a page or show its
  search. An app that doesn't listen yet says so, and how to search it
  instead.
- The voice pill takes two lines for a longer answer.
- In the store: Radio 1.3.0 plays a station of the kind or name asked for,
  and Earthquakes answers for the last one, the strongest, the map and the
  chart.

## 0.54.0
- Apps can show charts and maps on a page to read (`"reely": 11`). A chart is
  lines or bars over up to 60 labels, with up to four series, a legend and a
  scale in round steps. A map is around a place, from the whole world to a
  street, with up to 50 pins. reely draws both itself, so they look the
  same in every app.
- Maps come from OpenStreetMap's tile server. reely says who it is when it
  asks for map pictures, keeps them in its picture cache, and names
  OpenStreetMap on every map, as their rules ask.
- A card without a picture, such as a page to read, shows its title on a
  calm colour of its own instead of an empty grey box.
- New in the store: Earthquakes, with the world's earthquakes of the past
  week on a map and in charts, from the US Geological Survey. Launches 1.1.0
  shows the launch pad on a map.

## 0.53.4
- The volume shows on the TV: a small pill at the top right with a speaker,
  a bar and the number, for two seconds after a change from the phone, a
  remote's volume keys or a controller. Muted, it says so in the corner until
  the sound is back. It shows over films and music too (games take the whole
  screen, so not there).
- Moments, from a round of testing on the test TV from a fresh box:
  - The photo viewer sometimes showed the previous photo after Left or
    Right, while the counter said the new one. It shows the right one now.
  - A person's photos start with the newest, like the timeline, and every
    page Immich gives is read: before, only the first 1000 were shown.
  - With Immich switched off, a person or an album says why it's empty
    instead of showing a blank page. What was seen before still shows, from
    the box's own copy.
  - When Immich has password sign-in off, the API key form says why it came
    up.

## 0.53.3
- reely no longer runs out of memory after a few hours. The box's log showed
  the kernel stopping it at about 3 GB, on the screensaver and in Moments.
  The cause: big pictures are decoded on several threads, and the C library
  kept the freed memory of each one instead of giving it back. reely now
  sets a fixed limit above which memory always goes back (`mallopt` in
  main.cpp). On the test TV, the screensaver grew by about 25 MB a minute
  before, and stays level now.
- Moments shows Immich's thumbnails. Immich makes them as WebP pictures, and
  the box couldn't read those, so the rows stayed empty while a photo opened
  fine (its bigger picture is a JPEG). The update installs Qt's reader for
  WebP and other formats (qt6-image-formats-plugins).
- Pictures load more carefully: a thumbnail that's scrolled past before it
  arrives is no longer fetched, which helps a slow box with a big library.
  Only real pictures are kept in the cache, and a cached file that can't be
  read is fetched again.
- The stand-in Immich sends WebP thumbnails, like the real one, and can be
  slow (`--slow`).

## 0.53.2
- Moments can connect to Immich with an API key, made in Immich under
  Account Settings → API Keys. That's the way in for an Immich that signs in
  only through OAuth (password sign-in turned off) or with a second step.
  When Immich says password sign-in is off, Moments goes to the API key form
  by itself and explains why. Pictures, videos and everything else use the
  key; signing out forgets it.
- Moments understands the Immich address the way you'd type it. A name on
  the internet, like pics.example.org, is tried on https first; an address in
  the home, like 192.168.1.20 or immich.local, on Immich's own port 2283
  first. If the first doesn't answer, the other is tried. Before, a name
  without a port always got :2283 added, so an internet address didn't work.
- When something in front of Immich asks for its own sign-in (a second step
  such as Cloudflare Access or Authelia), Moments says so and suggests
  Immich's address at home, instead of a vague "Immich said no".

## 0.53.1
- Connecting Immich or a shared folder in Moments works with the remote or a
  controller. There's now a keyboard on the screen, as when searching, and
  the field being typed in has a coloured border and a blinking cursor, with
  its name under the keyboard. Before, the fields couldn't be picked and no
  keyboard appeared.
- The phone app's keyboard and a USB keyboard type into the same fields;
  Enter goes to the next field, and after the last one it connects.
- A password shows as dots, with the last letter readable for a moment so a
  typing mistake can be seen.
- The sign-in form is a new part, `qml/TvForm.qml`, so other screens can use
  it too.

## 0.53.0
- The Weather page has a sky that moves with the weather: the sun's glow,
  clouds that drift by, rain or snow that falls, a flash of lightning now and
  then, fog that moves slowly, and at night the stars and the moon as it is.
- Under the temperature: today's high and low, and when rain starts or stops
  in the next two hours.
- The coming days show how warm each gets, on one scale for the whole week.
- Press Down for more about today: rain in the next two hours, how warm it
  feels and why, the wind with its gusts and direction, humidity and the dew
  point, the UV index, sunrise and sunset, how clean the air is, and the air
  pressure with what it means. Up goes back.

## 0.52.0
- **Moments**, a new app for your own photos and videos, together. It shows
  what's in your Immich: on this day in earlier years, your trips and days
  out (reely finds them by itself from where the photos were taken), people,
  albums, and every month.
- A trip shows day by day where you were. A photo opens full screen, left and
  right go to the next one, and OK shows when and where it was taken, who's
  in it, and with which camera. Videos play from there. Any set can play as a
  slideshow.
- Near-copies that Immich found are shown once, unless you turn that off
  under Settings. Archived, hidden, locked and deleted photos are never shown.
- You sign in to Immich once with your email address and password. reely keeps
  the sign-in that Immich gives back, not your password.
- Moments can also show the photos and videos in a shared folder on your NAS,
  with Immich or without it. reely reads when and where each was taken from
  the file itself, and makes the small pictures once. The same photo twice in
  the folder, also in another size, is shown once. With Immich connected too,
  what Immich has already is left out. reely only reads the folder: it never
  changes or removes anything there.
- Moments on the screensaver: your own photos instead of Apple's films, with
  where and when each was taken. Turn it on under Moments' Settings.

## 0.51.0
- Apps from the store can show a short message over whatever is on, also over
  a film, for news that's worth an interruption. It sits at the top right for
  a few seconds. An app only does this once you turn on "Short messages over
  what plays" under its Settings, and never more than three times an hour.
  There are no messages over the screensaver.
- A new app in the store: **Launches**, with the next rocket launches all over
  the world. With its messages on, it tells you about half an hour before one
  that's ready lifts off.

## 0.50.0
- Apps from the store can have a screen of their own now, for games, clocks
  and boards. The app draws the whole screen and gets every key, from the
  remote or a game controller. Back closes it.
- Two new apps in the store: **Memory**, the card game where you find the
  pairs, and **Clocks**, four big clocks with the time in cities around the
  world. Neither uses the internet.
- An app that doesn't need the internet gets no network at all.
- An app's page no longer shows Search when the app can't search.

## 0.49.0
- Apps from the store can have settings now. They're under **Settings** on
  the app's first page. Left and right change a choice, OK turns a switch on
  or off, and what you choose is kept right away.
- **Radio** asks which country you'd like stations from, and whether you want
  rows by kind of music. **Podcasts** asks where you'd like to see what's
  popular.
- When an app is removed completely, its settings go with it.

## 0.48.0
- Apps from the store can play sound without a picture now: radio, podcasts
  and other things to listen to. They play in the music player, with a picture
  and the title. A station shows Live, and the song that's on when the station
  says so. A podcast goes on where you stopped, and left and right skip back
  15 seconds or ahead 30.
- Two new apps in the store. **Radio** has tens of thousands of stations from
  all over the world, from the list that the volunteers of Radio Browser keep.
  **Podcasts** finds any podcast and shows its episodes, the newest first.
- A podcast's page has a square picture and a button to play the newest
  episode.
- The music server's sign-in is never sent to a radio station or a podcast.

## 0.47.0
- Apps from the store can show pages to read now, not only films. A page has a
  title, a picture, text, headings, quotes, lists and links to other pages. Up
  and down scroll through it, and when a link is on the screen they go to it
  first, so OK opens it.
- The first app for this is **Wiki Reader**: Wikipedia on the TV, with today's
  article, what most people read, what happened on this day, and a search.
- An app with only things to read doesn't show Watch later.

## 0.46.1
- "Play the next episode of …" goes on where you were on Plex, also when Plex
  has the series off its "On Deck" list. Plex does that when it's been a while
  since you watched, and reely then started at the very first episode. The same
  goes for Play on a series in the phone app and on the TV.

## 0.46.0
- The screensaver shows where Apple's videos were filmed: a moment after the
  video starts, and again when the camera gets somewhere else. Videos of your own
  show nothing. The box fetches the names by itself, shortly after this update.
- Voice control understands more:
  - "Play the next episode of Breaking Bad", also the first or the latest one,
    and "Play Breaking Bad season two episode five".
  - "Next episode" while a series plays, "Start over", and "Turn on the
    subtitles" or "Subtitles off".
  - "Continue watching Breaking Bad", "Play Blade Runner from the beginning",
    "Play some music", "What time is it?" and "What's playing?".
  - It doesn't mind "please", "can you" or "I want to watch".
- The TV no longer waits when the player is busy starting its sound. It could
  stand still for a moment, or in rare cases for good.

## 0.45.0
- A test for hands-free voice control. Put your phone on the table, play a film
  and say "Okay Nabu" from the couch, and then what you want. The film gets
  quieter while the box listens, and comes back by itself.
- At the end, the phone shows how often it heard you, how often it reacted to
  the film by mistake, and how much battery it used.
- You find it in the reely app, version 1.13: tap the name of the box at the top,
  and then "Try hands-free". Voice control has to be switched on.
- "Okay Nabu" is a ready-made name that is only there for the test.
- Titles with unusual words no longer fill the log with warnings.

## 0.44.0
- Voice control. Hold the microphone button in the reely app, speak, and the TV
  does it: "Play Blade Runner", "Pause", "Back ten seconds", "Open YouTube",
  "Search for dinosaurs", "Go to standby". In English for now.
- The box understands you by itself. What you say isn't kept, and it doesn't go
  to the internet.
- It's off until you switch it on, in Settings under Voice or with the
  microphone button on the phone. The box then downloads about 50 MB once.
- The TV shows what it heard, and turns the sound down while you speak.
- This needs the new phone app, 1.12. The phone asks for its microphone the
  first time.

## 0.43.0
- YouTube and PeerTube are apps from the store now. If you had them on the home
  screen, they stay in the same place, with the channels you follow, Watch later
  and the videos you were in the middle of. On a new box you add them on the
  Apps page.
- They can be updated on their own from now on, without a new reely.
- Apps from the store can do more: let you follow channels, and remember things
  on the box. A backup keeps what they remember.
- The page for pairing says where the Create button is on a PS5 controller.

## 0.42.1
- Pairing a controller works better. reely now searches mostly for the kind of
  Bluetooth that controllers use, shows a controller before its name is known,
  and pairs it by itself as soon as it's found. Some controllers can only be
  found for a few seconds, and the search was often too late for them.
- The page explains the buttons on a PS5 controller step by step.
- While it searches, reely says how many other devices it hears. When that stays
  at none, the dongle is probably the problem.
- Settings, Controllers and Bluetooth, It doesn't work: shows what the dongle
  does, so that you can take a photo of it.

## 0.42.0
- There is a Settings tile on the home screen. Everything about the box is now in
  one place on the TV: controllers and Bluetooth, standby and switching off,
  sound, picture, servers, your phone, the screensaver, updates, and what the
  box is called and where it is on the network.
- You can pair Bluetooth controllers, remotes and keyboards on the TV. The box
  needs Bluetooth for that, or a USB dongle. On a PS5 controller, hold the PS
  button and the Create button together until the light flashes quickly.
- What you paired may wake the box from standby, for example with the PS button.
  Not every box keeps its USB ports switched on in standby, so test it once:
  Settings, Standby and switching off, Test what wakes the box.
- Lip sync, the speakers, and sending Dolby and DTS to a receiver now change right
  away, also while a film plays.
- You can choose when the screensaver starts, or that it never does.
- The menu of the TV tile is shorter, because most of it moved to Settings.

## 0.41.0
- reely can put the box in standby. It sleeps with everything in memory, and is
  back within seconds where you left off.
- Not every box can do this, so you try it first: hold OK on the TV tile and
  choose "Try standby". The box sleeps for 20 seconds and wakes itself. After
  that you can test whether your remote, keyboard or phone wakes it.
- If it works, you choose between Standby and Shut down. The sleep timer, and
  switching off when nothing happens, can use standby as well.
- "Turn on" in the phone app (Android) wakes the box over a network cable. The
  app (1.11.0) can also put the box in standby.
- A mouse, a controller on a cable and Bluetooth can't wake the box yet, because
  they could also wake it when nobody pressed anything.

## 0.40.0
- The MLB app is new as well, and it now comes from the store. During the season
  every day has its own row with the highlights of each game. You see who
  played, on which day and how long the video is, but never the score.
- In the winter, when there is no baseball, the MLB app shows the newest videos
  and the best plays instead of an empty page.
- If MLB was on your home screen, reely fetches the new app by itself after the
  update, and puts it back in the same place. That can take a minute.
- The old settings for MLB are gone from the web page, because the new app
  doesn't need them.

## 0.39.1
- NBA and NFL open much faster. While you are on the home screen, reely already
  looks for new games, so the page is usually ready when you open it.
- If something is still being looked up, you see the first videos right away and
  the rest appears by itself.
- After an update of reely, the box checks the store for new versions of your
  apps straight away, instead of within a day.

## 0.39.0
- The NBA app is new, and it now comes from the store. Every evening has its own
  row, with a short recap of two or three minutes for each game. You can also
  watch the whole evening in one video.
- Below every picture you see who played, on which day and how long the video
  is. The score is never shown.
- If NBA was on your home screen, reely fetches the new app by itself after the
  update, and puts it back in the same place. That can take a minute.
- There is an NFL app in the store as well, with the highlights of every game,
  week by week. You'll find it on the Apps page.
- Apps from the store show what they had last time as soon as you open them,
  also after a restart. Meanwhile they look for something new.
- An app from the store can now show YouTube channels and play one part of a
  video. It asks reely to do that, so it still can't run programs itself.

## 0.38.0
- The app store is here. On the Apps page you'll find the apps you can add
  under "From the store". For now that's Old Films, and more will follow.
- Before you add an app, reely shows what it is, who made it and which websites
  it can connect to.
- Apps are updated by themselves, once a day. If a new version wants to connect
  to more websites than before, reely asks you first. Until you allow it, you
  can keep using the version you have.
- If an app is taken out of the store, it stops working on your box and reely
  tells you why. Everything you saved in it is kept until you remove the app.
- The list of apps is signed. reely refuses apps that were changed afterwards.
- If you restore a backup on a new box, the store apps you had are installed
  again.
- Many texts on the TV, on the web page and in the phone app have been rewritten
  so they are easier to understand.
- Phone app 1.10.0: the store is there too, with the same questions.

## 0.37.0
- YouTube, PeerTube, NBA, MLB and Old Films can be removed completely: hold OK
  on the tile, or OK on the Apps page. That also deletes the channels you
  follow there, Watch later, where you were in each video and everything the
  app saved. reely first says exactly what goes, and starts on Keep it.
  Removing one from the home screen still keeps all of that.
- An app you took off earlier can still be cleared: hold OK on it under "You
  can add".
- An app that's taken off while it is looking for something new, or while one
  of its videos plays, doesn't save anything any more.
- Phone app 1.9.0: Remove asks which of the two you want.

## 0.36.0
- PeerTube videos start right away. Most sites only have files that are cut in
  pieces, and reely read through all of the pieces before it began, which
  took minutes for a long video. They now play through the site's playlist, up
  to 1080p.
- A new app: Old Films, films up to 1930 from the Internet Archive, free and
  without an account. It isn't on the home screen by itself: Apps → You can
  add. It has a page for every film, search (its own and the one for
  everything), Continue watching and Watch later.
- It's the first app that isn't part of reely's own code. Such an app runs
  locked up in a process of its own: it reaches only the websites it names,
  which reely shows before you add it, and not your files or your home
  network. If it doesn't answer, reely says so and carries on.
- A video that can't be opened says so, instead of going back in silence.
- The phone page no longer offers "Continue on YouTube" for a PeerTube video.
- Phone app 1.8.0: shows which websites such an app reaches before adding it.

## 0.35.0
- Watch on your phone or laptop. The web page has a Watch button: Continue
  watching, Next up and the libraries, with search. "Watch here" plays it in
  the browser, "Play on the TV" on the TV. While the TV plays, "Continue on
  this phone" (or "Continue here") moves it over at the same second, and
  "Back to the TV" moves it back. The player has subtitles, audio, the next
  episode and full screen, and the place you left off is kept for the TV. At
  home, on the same network; subtitles that are pictures (PGS, VobSub) aren't
  there in the browser. A YouTube video goes on at YouTube.
- Settings on the web page show what each setting is, instead of "default".
  Speakers is a list (stereo, 5.1, 7.1).
- Phone app 1.7.0: "Watch here" with a film or episode, "Continue on this
  phone" while the TV plays.

## 0.34.0
- A controller on a cable is a remote for all of reely now, not only for
  games: the directions, Cross or A for OK, Circle or B for Back, hold for
  the menu. reely says so when you plug one in, and Controllers in the menu
  of the Apps tile (hold OK) shows what's connected.
- In a game, hold the PS, Xbox or Home button for a second to leave it.
- Looking up game pictures no longer slows reely down. It ran on the thread
  that draws the screen, which made videos stutter and the Games page flicker
  since 0.33.1. It has a thread of its own now, waits while you watch or
  play, and a picture appears without the shelves being built anew.
- Adding an admin login on the web page works from a remembered phone or
  browser. It kept saying "sign in required"; now it asks for the page's
  password in the form.

## 0.33.1
- Many more games get their box art. reely knows a game by its contents now,
  whatever the file is called, and by looser names: "Pokemon Red" and "Zelda -
  Links Awakening" were too different from the official ones before. Games it
  didn't find earlier are looked up again by themselves.
- When the picture server doesn't answer, the pictures come from GitHub.
- Button layouts for PlayStation, Xbox, Switch Pro and hundreds of other
  controllers, so they can be used in games on a cable.

## 0.33.0
- The Apps manager: an Apps tile at the end of the home screen shows every
  app. Remove what you don't use, add it back, or move it. Holding OK on a
  tile does the same without leaving the home screen.
- Removing an app ends its work in the background and leaves it out of
  Search; its channels, games and settings stay for when you add it back.
- Holding OK on Apps has the box's own menu too (connect a phone, updates,
  sleep timer, shut down), also when TV isn't on the home screen.
- "Remove Games" is called "Uninstall Games" now: it takes the consoles off
  the box, not the tile off the home screen.
- Phone app 1.6.0: the Apps tile opens the same page on the phone; drag to
  change the order.

## 0.32.0
- Search everything at once: Search above the tiles on the home screen (Up
  from the top row) looks through your films and shows, NBA and MLB games,
  Games, YouTube, PeerTube and Music, with a row for each. OK opens or plays
  it; "See all" goes on in that app's own search. Typing on the phone while
  the TV shows the home screen starts it too.
- Games has a search of its own.
- A search button on a remote searches the app you're in, or everything.
- Phone app 1.5.0: "Search everything" above the tiles. It looks on the phone
  and opens what you tap on the TV.

## 0.31.1
- Games have sound. RetroArch looked for a sound system the box doesn't have
  and went on without; now it uses the same output as films and music, also
  when you chose another one in the Sound check.
- reely's volume and mute work during a game too.

## 0.31.0
- Music can come from another server than your films: the button at the top
  right of the Music page (Up from the tabs) lists the servers you're signed
  in to. Films and shows stay where they are, and the choice is remembered.
  "Same as films" is how it was, and how it stays until you choose.
- With its own server, the music plays on when you switch the films' server.

## 0.30.0
- The home screen shows the name under every app.
- The phone app (1.4.0, a new build) opens on the TV's own apps: tap one and it opens
  on the TV, with the pad below as before. What plays is on top, with
  previous and next for music. Android's own buttons at the bottom stay
  hidden while the app is open; a swipe up from the edge shows them for a
  moment.

## 0.29.0
- **PeerTube** on the home screen: videos from free sites run by people and
  groups all over the world, without ads or an account. Search them all at
  once (through Sepia Search), follow channels, keep videos for later, and go
  on where you were, just like YouTube. The first page also shows what's new
  on Framatube.
- On the phone page, Videos → Video apps lets you pick which app to search.

## 0.28.0
- **Weather** on the home screen: now, the next hours and the coming days, for
  as many places as you like (Left and Right go between them). Type the town
  on the TV or on your phone. OK opens the menu: add or remove a place, °C or
  °F, and whether it shows on the screensaver, small under the clock.
- The forecast comes from [Open-Meteo](https://open-meteo.com): no account or
  key; only the place you pick is sent.

## 0.27.0
reely's own music player.
- **Music** on the home screen: the music on your Plex or Jellyfin server, by
  albums, artists, songs and playlists, with search (your phone types too).
  Hold OK on anything for play next, add to queue, go to album or artist.
- Songs follow each other without a gap, with a queue, shuffle and repeat.
  The music plays on while you browse, small in the corner; a film, video or
  game stops it.
- The page of what's playing: the cover, and an equalizer that moves with the
  music. Press Up for a big one. The screensaver shows both while music plays.
- Covers your server doesn't have are looked up at MusicBrainz and its Cover
  Art Archive (free, no account; only the artist's and album's names are
  sent) and kept on the box. `[music] findCovers=false` in reely.conf turns
  that off.
- On the phone: the song and its cover, with buttons for the previous and
  the next one.
- Every app has its own colour on the home screen: easier to tell apart.

## 0.26.4
- YouTube's tile is a film reel now, in the style of the TV and Games tiles.

## 0.26.3
- A calmer home screen: wide, smaller tiles closer together, six to a row,
  filling up from the left. All icons are redrawn for the new shape, and
  YouTube has one of its own: an old television.

## 0.26.2
- Typing on the TV from the phone: every letter arrives. In the searches and
  the admin login, C, X and the space got lost (they counted as buttons of a
  remote control), and when the phone corrected a word, letters typed right
  after it could disappear. The same for a keyboard on the box.

## 0.26.1
- YouTube's search results: the arrows now reach every result (they stopped
  at the first). In the library's search, Up and Down now go between Movies,
  Shows and Episodes, and through the recent searches.
- Typing a search on the phone: the keyboard's search key now ends the
  typing. The TV goes to the results and the phone is a remote again (it
  pressed the highlighted letter on the TV instead).
- The video apps' names always show under their tiles.

## 0.26.0
YouTube on the home screen, the first of the video apps.
- A second row of tiles on the TV's home screen, with **YouTube**: no
  account, no key. Search (on the TV, or typed on the phone), follow
  channels (hold OK on a video), and find their new videos, what you were
  watching and Watch later when you open it.
- OK plays; a video goes on where you left it. Hold OK for the rest: play
  from the beginning, Watch later, more from the channel, follow it.
- On the phone page: Settings → Videos → **Video apps**: search and Play on
  TV, Watch later, the channels you follow (add one by @name or address),
  and whether YouTube has a tile.
- Followed channels, Watch later and positions are part of a backup.
- Underneath, a shared base for video apps: a new one only has to say where
  its videos come from. HackerTube and PeerTube are next.
- API: GET /api/videos, POST /api/videos/search | follow | unfollow | later
  | play | app.

## 0.25.0
Sound check and admin logins, from the phone page.
- Settings → Sound → **Sound check**: reely's own volume (muted? one tap
  turns it back on), which output the sound goes to, whether a TV is
  connected over HDMI (and its name), and every output on the box with
  **Test sound** (two short notes) and **Use this one**: the box points
  its sound there (/etc/asound.conf, through the updater's helper) and
  reely restarts with it.
- Settings → The box → **Admin login**: add a login for SSH and sudo on a
  box installed without one (or a new password or SSH key for one you
  have). The helper checks it all again: never root, reely or a system
  account; the password is never kept or shown.
- The phone page is no longer kept by the browser: after an update it
  always loads the new one. (After 0.24.0 a cached page showed
  "undefined videos · about NaN MB" in Screensaver videos.)
- API: GET /api/sound, POST /api/sound/test | use {"card", "dev"},
  /api/sound/unmute; GET /api/admin, POST /api/admin {"name", "password",
  "key"} (the web password only, not a phone's token).

## 0.24.0
Apple TV's own aerials for the screensaver, instead of the NASA set.
- Web page → Settings → Screensaver → **Screensaver videos** → From Apple:
  tick Cities, Nature and coasts, Under the sea and/or Earth from space,
  choose how many (5 or 15 of each, or all), and **Get them**. The box
  reads Apple's current list (the one Apple TVs use, about 140 films) and
  downloads the 1080p H.264 versions straight from Apple: long, slow,
  steady shots that any box plays smoothly. "5 of each" means five
  different places. Each film joins the screensaver as soon as it's in;
  Remove takes a group off again.
- These are Apple's films: the box fetches them for itself, the way the
  Aerial screensaver for Mac does; reely doesn't include or pass them on.
- Apple's server uses Apple's own root certificate, which Debian doesn't
  carry: reely accepts exactly a chain with Apple's "Server
  Authentication CA" in it (pinned), nothing else.
- The NASA set is no longer offered; if it's on your box, the sheet shows
  it with a Remove button.
- API: POST /api/screensaver/get {"groups": [...], "each": 5},
  /api/screensaver/refresh; remove-set {"set": "apple", "groups": [...]}.

## 0.23.0
Screensaver videos on the box itself.
- Web page → Settings → Screensaver → **Screensaver videos**. **Get these
  videos** downloads a ready-made set: 12 NASA videos of Earth from the
  space station (two longer views, ten time-lapses: the southern lights,
  storms, the planet at night), about 1.3 GB, 720p H.264, public domain
  (NASA Johnson Space Center on the Internet Archive). The box downloads
  them by itself; if the connection drops, the next try carries on where
  it stopped.
- **Add your own videos…** sends any video file from the phone or a
  computer to the box (in pieces, so size doesn't matter); Remove takes
  one off again.
- The screensaver shuffles the box's videos together with a "Screensaver"
  library on the server (Plex or Jellyfin), round after round, and plays
  them even when no server is signed in. Long videos of your own play a
  few minutes at a time from a random point, like the server's.
- The videos are in `~reely/.local/share/reely/screensaver` (not in
  backups).
- For the app and others: GET /api/screensaver, POST /api/screensaver/get,
  /cancel, /remove-set, /remove, /api/screensaver-upload.

## 0.22.0
A sleep timer, switching off when nothing happens, switching on from the
phone, and backups.
- Sleep timer: 30 minutes, 1, 1½ or 2 hours, or at the end of what plays.
  While watching: hold OK → the third column, Sleep timer. Also in the TV
  tile's menu (with the time left), the app's box menu and the web page.
- Shut down when nothing happens: never (as before), or after 2, 4 or 6
  hours with nothing playing, no remote and no game (web page → The box).
- Either way the TV counts down a minute first ("Shutting down in 0:58 ·
  press any button to stay on"); the app shows it too, with Stay on.
- Turn on from the phone (Android): when the app can't reach the box it
  offers Turn on (Wake-on-LAN). The box switches Wake-on-LAN on for its
  wired network card at each start (reely-wol.service, ethtool) and tells
  the app its MAC address (/api/info "wake"). The box's BIOS must allow
  waking from the network, once; Wi-Fi rarely wakes a box. On iPhone this
  needs Apple's multicast entitlement first.
- Backup and restore (web page → Backup): one file with reely's settings,
  server sign-ins, paired phones, game saves and save states, and chosen
  covers; restoring checks every name in it first, writes them back and
  restarts reely. Not in it: the games themselves and screensaver videos.
- For the app and others: GET /api/power, POST /api/power/sleep, /idle,
  /stay; GET /api/backup, POST /api/backup/restore.

## App 1.3.0
- The box's menu: Sleep timer. The remote: Turn on when the box is off
  (Android), and Stay on during the last minute.

## 0.21.0
Shut down the box from the TV, the phone or the web page.
- TV: hold OK on the TV tile → Shut down, then confirm (Cancel is
  selected first). Also on the live stick.
- App (1.2.0): the box's menu → Shut down, with a confirm.
- Web page: Settings → The box → Shut down the box.
- Whatever plays stops first, so its place is saved on the server; the
  TV says "Shutting down…", and two seconds later the box switches off
  (through the updater's root helper: POST /api/power/shutdown). Not while
  updates are being installed.

## App 1.2.0
- The box's menu has Shut down (needs reely 0.21.0).

## App 1.1.0 (phone app; works with reely 0.20.1 and later)
- The gamepad: when a game runs on the TV, the remote shows it with Play
  along. The phone turns sideways and becomes a controller: the D-pad
  (slide your thumb, diagonals too), the console's own buttons (NES and
  Game Boy A B; SNES A B X Y L R; Game Boy Advance A B L R; Mega Drive
  A B C), Select and Start, several fingers at once, a short buzz on each
  press. Pause: Resume, Save and go on, Load the save, Quit the game. The
  screen stays on; after a Wi-Fi blip it reconnects as the same player.
- Also in this build: the library, the box's menu (Check for updates),
  the arrows fixed on Android, room for Android's navigation buttons.
- Lint is part of the app now (npm run lint: ESLint 9 with Expo's config).

## 0.20.1
Look for an update whenever you like, from the TV or the app.
- TV: hold OK on the TV tile for a small menu: Connect a phone, or Check
  for updates. Something new opens the Update screen; otherwise a note
  says it's up to date (or why it couldn't look).
- App: tap the box name on the remote for the box's menu: which reely it
  runs, Check for updates (the result shows as the update line, or "up to
  date"), and Switch box.
- The box itself looks 15 minutes to 3 hours after it starts, then about
  once a day (a random delay, so not every box asks at once).

## 0.20.0
Your library in the phone app: browse and search on the phone, play on the TV.
- The app has a Library next to the Remote (a switch at the bottom):
  Continue watching, Next up and your libraries, search as you type, a
  grid per library (with a filter), and a page per film or series: Play or
  Resume on the TV, From the beginning, Watched, Favourite, and for a
  series its seasons and episodes (tap one to play it). After Play the
  app goes to the remote, with what's playing at the bottom.
- Playing from the phone while something plays on the TV stops that (its
  place is saved as usual) and starts the new one; the screensaver goes.
- For the app: /api/library/home, /items/ID, /item/ID?season=N,
  /search?q=, /image/KEY, and POST /play, /played, /favorite. Pictures go
  through the box, and only pictures the library handed out are fetched;
  Play, Watched and Favourite take only items the phone was shown.
- App: the remote's pad uses plain touch handling (no change in use), and
  the app is clean under Expo's lint (React's newer rules).

## 0.19.1
- Installing from the live stick on the TV can now set the admin login
  (for SSH and sudo): the Admin login row under the disks. A name and a
  password, typed with the remote's on-screen keyboard, a USB keyboard or
  the phone (Enter goes from the name to the password, then saves). The
  password is shown while typing, so it can be checked. An SSH key set on
  the phone page is kept.
- Phone app: the remote's arrows did the wrong thing on Android (a tap on
  the right arrow went left): the arrow icons took the touch and reported
  where in the icon it was. They no longer take touches.
- Phone app: on Android the now-playing bar, the scan screen's Cancel and
  the ends of lists sat under the phone's navigation buttons. Every screen
  now leaves room for the phone's own bars.

## 0.19.0
Updates from the TV, the phone or the web page: reely looks for a new
version once a day and installs it when you press Update.
- reely's own package repository, signed: https://trisdel.github.io/reely/apt/
  (the package adds it, with its key). A release is a tag (`v0.19.0`): the
  workflow builds the package in Debian 13, runs every test, signs the
  repository and publishes it with GitHub Pages, plus a GitHub release.
- Debian's updates come along with reely's, in the same press (security
  fixes included). A new kernel asks for a restart, from the same screen.
- On the TV: an Update tile on the home screen when there is something
  to install, with what's new, progress, and a Restart button when needed;
  "Updated to reely X" afterwards. The web page has an Updates group, the
  phone app a line on the remote (`GET /api/update`,
  `POST /api/update/check|install|restart`).
- The work is done by a small root helper (reely-update-helper, started by
  reely-update.path like the Games and Install helpers; a daily
  reely-update-check.timer). apt's own full-upgrade, keeping changed
  settings files; an interrupted install is finished first and tried again.
- Boxes built from source switch to the package once:
  `sudo /opt/reely/deploy/switch-to-package.sh` (removes the build in
  /usr/local and the build tools; `--keep-build-tools` keeps them).

## 0.18.0
The phone app (in `app/`, Expo/React Native; see app/README.md) and what
reely gives it:
- Pairing by QR code: the TV's "Connect a phone" code now carries a
  pairing code (`#pair=...`, valid 10 minutes while the screen shows, void
  after 10 wrong tries). The app trades it for its own token; a browser
  that scans it is signed in too. No password typed.
- `GET /api/info` (no sign-in): the box's name, reely version, API version.
- Boxes announce themselves on the network (Avahi, `_reely._tcp`), written
  by reely-setup.
- Now playing for the app: the picture (`GET /api/remote/artwork`, fetched
  by reely), audio and subtitle tracks in `/api/remote/state`, and
  `POST /api/remote/player`: pause, play, seek (to a time, precisely, or by
  a step), stop, choose a track.

## 0.17.2
- Connect a phone, from the TV: hold OK on the TV tile. It shows the web
  page's address (NAME.local and the IP), a QR code, the user and the
  password, on any box: the stick or installed. "New password" makes a
  fresh one (OK twice), in use at once; remembered phones sign in again.
  The way back in when the password is lost, without SSH.
- The web page's sign-in says so ("Forgot it? On the TV, hold OK on the
  TV tile"), instead of pointing at `sudo reely-setup`, which never showed
  it.

## 0.17.1
- The live stick's web login is the fixed default again, `reely` /
  `reely`, instead of a password made on its first start (which you could
  only read on the TV). Change it on the page; installing keeps it.

## 0.17.0
A live USB stick: try reely on any box, then install it from the TV.
- `deploy/live/build-live.sh` builds a stick that starts straight into
  reely (Debian 13, with the drivers and firmware for Intel and AMD boxes;
  UEFI with Secure Boot, and BIOS). Nothing on the box changes.
- What you do while running from the stick is kept on it: its first start
  makes a data partition in the rest of the stick.
- The Install tile (only on the stick): choose the box's disk, hold OK to
  erase it and install. It copies the stick's system with everything set
  up, in a few minutes, offline. Also on the phone/laptop page (Settings →
  Install), which sets an admin login (SSH, sudo) for the installed box.
- reely asks for full screen once its window has drawn: newer cage (0.2.1,
  in Debian's next release) aborted when asked earlier.
- Boot picture: Plymouth's label add-on (`plymouth-label`) is installed
  too. Without it Plymouth 24's script themes crash when they start, and
  the box showed text instead of the picture (0.16.0). On a box set up with
  0.16.0: `sudo apt install plymouth-label && sudo update-initramfs -u`.
- reely-setup: `--offline` (no yt-dlp/Deno downloads); on Ubuntu-style
  systems with no Plymouth theme registered it registers reely's.

## 0.16.0
Starting up.
- The box starts quietly: the PC's own logo, then reely's picture (the new
  icon, its ring still dark) instead of scrolling text, no boot menu (Esc
  while starting still shows it), no cursor. On Intel graphics the TV keeps
  its picture mode on the way in. Set up by reely-setup on a box that's
  just for reely (`--keep-boot`, or the panel on the same machine, leaves
  the boot alone); undo: `sudo rm /etc/default/grub.d/reely.cfg && sudo update-grub`.
- reely takes the screen straight from that picture (no text console in
  between) and plays its start-up animation from it: the dial's ticks light
  up, the ring ignites, the play button rises, then into the home screen.
  Any key skips it; "Start-up animation" in the phone's settings turns it
  off. It waits for the TV when reely switches its mode at start.
- Plymouth is installed with reely (and recommended by the package).
- A test fix: the games library no longer leaves the web server pointing
  at it once it's gone (crashed the web tests now and then).

## 0.15.2
- New home tiles for TV (reely) and Games.
- NBA and MLB tiles: no more black square around their rounded corners.

## 0.15.1
- The last bit of the previous video's frame while the next one starts
  (0.13.1 left a split second): the picture is now covered until the new
  video's first frame has actually been drawn, not just decoded.

## 0.15.0
Plex.
- Add a server: on first start, and from "Add a server" in the server
  list, choose Jellyfin or Plex. Servers found on the network are shown on
  their card (Plex servers are found too).
- Plex sign-in on the TV: go to plex.tv/link on a phone or computer and
  enter the code shown (the QR code opens that page). A Plex Home asks
  "Who's watching?", with a PIN pad for protected users (the phone's
  number keys work too).
- Then tick the servers to add: yours and the ones friends share with you.
  reely checks each address plex.tv knows for a server (its home network
  first, so a VPN into it works) and ticks the ones it reaches.
- Plex servers work like Jellyfin ones: home rows (Continue Watching,
  Next Up, libraries), details with seasons and cast, search, watched
  marks, the screensaver, and playback, direct when this box decodes the
  file, otherwise converted by Plex (H.264, up to 1080p). Progress and
  watched state go back to Plex. Audio and subtitle languages come from
  the Plex account. Plex has no favorites, so that button is hidden.
- The server list (TV and phone) shows Jellyfin or Plex per server, and
  who shares it.

Groundwork for Plex; nothing changes on screen.
- The media server code is split in two: a neutral library (accounts,
  home rows, search, details, playback) and one backend per kind of
  server. Jellyfin is the first; Plex comes next. Saved servers, the one in
  use, and everything else carry over unchanged.

## 0.13.2
- 4K TVs at 30 Hz on small boxes (Protectli FW2B): the switch to 1080p
  60 Hz now also happens after a reboot. reely often starts before the TV
  is there; it now waits for it (up to a minute and a half) instead of
  giving up, and checks again whenever the TV re-connects (turned off and
  on, it picks its own 4K 30 Hz again).
- Frame rate matching starts from that 1080p mode too: a 23.976 fps film
  plays at 1080p 24 Hz instead of 4K 24 Hz (too heavy for the box), and
  afterwards the TV goes back to 1080p 60 Hz rather than 4K 30 Hz.

## 0.13.1
- Starting a video (a highlight above all, whose stream takes a few
  seconds to look up) no longer shows the previous video's last frame
  behind the spinner: the picture stays black until the new video has its
  first frame.

## 0.13.0
Search.
- On the TV home, Search at the top right, beside the server button (Up
  from the first row). A field on top, a keyboard on the left (letters and
  digits in a 6x6 grid, then space and delete: quick with the arrows), and
  the results as you type on the right: Movies, Shows and Episodes, from
  the server in use. OK opens the details as anywhere; Left from a shelf's
  first card goes back to the keyboard, Back too. While the field is
  empty: your recent searches (OK fills them in).
- The phone: while the TV's search page is up, the remote opens a keyboard
  sheet by itself: typing there types on the TV, letter by letter, and the
  sheet lists what the TV found; tap one and the TV opens it. Done closes
  the sheet until the search page is opened again.

## 0.12.1
For boxes like the Protectli FW2B (Celeron J3060) on a 4K TV.
- Smooth films and menus: such a box can drive a 4K TV at 30 Hz at most,
  and drew every menu and every film frame in 4K, too much for its
  graphics. When the TV's own mode runs below 50 Hz, reely now switches the
  screen to the largest mode at 50 Hz or more (1920x1080 at 60 Hz) when it
  starts; the menus look the same (they scale), films then play at 1080p
  with the frame rate matched as before. A box that drives 4K at 60 Hz (the
  GK41) keeps 4K. [display] mode in reely.conf: auto, keep, or a size.
- No sound: an empty /etc/asound.conf (left by the first install) counted
  as "there already", so the sound kept going to the analog jack instead
  of HDMI. reely-setup now writes it when it's empty.
- Logs: `sudo journalctl -t reely -f`. `journalctl -u reely` never showed
  reely's own lines: its login session files them under the session, not
  under reely.service; they're labelled "reely" now.

## 0.12.0
Box art for the games, and a fix for playing on the phone.
- The Games shelves show each game's box, like the library's posters:
  "Recently played" on top, then a shelf per console. A box that isn't
  card-shaped (US SNES boxes are wide) shows whole, on a dark wash of its
  console's colour; a game without a picture is a name tile striped in its
  console's colour. The focused game's clean name underneath ("Star
  Courier", not "Star Courier (USA).sfc"). A picture arriving, or a game
  added from the phone, no longer moves the focus.
- The pictures: the libretro thumbnails project's (those RetroArch shows),
  found by the game's file name: exactly, else by its name without
  brackets and punctuation, preferring the game's own region, then USA,
  World, Europe, Japan, and never a beta's or demo's box. Downloaded when a
  game is added, kept on the box (~/.local/share/reely/boxart); each
  console's list of pictures is fetched once a week.
- On the phone (Settings › Games), each game shows its picture; "No picture
  found" offers Choose: a search of the pictures by name, a photo from the
  phone, or keeping the name tile. "…" on a game: change its picture or
  delete it.
- Playing along: tapping A or B fast no longer zooms the page (iPhones zoom
  on double taps whatever the page asks; the pad now cancels the touches
  itself, and asks Android not to zoom while playing).

## 0.11.2
- Games can be sent as .zip, as most downloads are: every game inside goes
  to its console by extension and is unpacked (folders in the zip don't
  matter; the zip isn't kept). Readmes and the like are ignored; the phone
  says what came out ("Super Puzzle (USA).sfc · SNES") or why not ("No
  game in Docs.zip", "Mega Drive / Genesis isn't set up", "needs a
  password"). Unpacked by Python's zipfile, streamed with the same 64 MB
  cap per game (and 256 MB per zip), so a zip that lies about its sizes
  stops there. `PUT /api/games-zip/<file>`.

## 0.11.1
- Installing and updating from source stopped with "apt offers none of
  reely's packages" although apt had them all: the check piped apt-cache
  into `grep -q`, which stops reading at the first match; apt-cache then
  died of SIGPIPE and, with pipefail, every package counted as missing.
  The output is captured first now. The same pattern is gone from
  reely-setup (the web password check, Deno's version, the port check)
  and the USB builder, and the installer test's stand-in apt-cache now
  writes the way the real one does, so it would have caught this.

## 0.11.0
Phones as game controllers.
- While a game plays, the phone remote's now-playing card shows it with a
  "Play along" button: it lists Players 1-4 (taken by a controller or a
  phone, or free) and joins as the next free player. Up to four players;
  with no controller plugged in, the first phone is Player 1.
- The pad: sideways, a D-pad (slide your thumb, diagonals too) and the
  console's own buttons (SNES: A B X Y with L/R; GBA: A B with L/R; NES and
  Game Boy: A B; Mega Drive: A B C), Select and Start. Upright, the same
  pad lower down, with "You are Player 2" above it. Presses light up, and
  buzz on Android.
- Menu pauses the game for everyone (every phone shows it): Resume, Save
  state, Load state, Leave, Exit game (asks "for everyone?").
- The TV shows "Player 2 joined · iPhone" (RetroArch's own message: it has
  the screen while a game runs).
- A phone that drops (screen off, Wi-Fi) lets go of every button and keeps
  its player for 20 seconds to come back.
- How: the phone keeps a WebSocket to reely (/api/pad); reely asks the box's
  gamepad helper (reely-gamepad-helper, root, started by its socket
  /run/reely-gamepad.sock, which only reely may open) for a virtual gamepad
  through the kernel's uinput. It can only make gamepads: a fixed set of
  buttons, at most four. RetroArch gets a profile for them ("reely phone
  pad") and takes commands on its standard input now (pause, save/load
  state, quit, messages).

Games can be set up from the TV or the phone: no command line.
- The Games tile says "Not set up · Press OK to set up" (with a small "+")
  on a box without RetroArch. OK opens a page to tick the consoles: NES,
  SNES, Game Boy (Color) and Game Boy Advance by default, Mega Drive /
  Genesis when wanted. "Set up" installs RetroArch and those consoles'
  emulators from Debian, with a progress bar; you can go back meanwhile
  and the tile shows the percentage. When it's done, a QR code opens the
  phone remote's Games page to send game files.
- Hold OK on the Games tile: Add or remove consoles, Add games from your
  phone (the QR code again), Remove Games (asks first; game files and saves
  stay).
- The phone remote's Settings › Games opens a Games page: set up, follow
  the progress, then "Add games": pick several files at once, each goes to
  its console by extension, with its upload progress. The consoles with
  their games (delete one), add or remove consoles, remove Games.
- How: reely is a plain user and can't install packages, so it leaves a
  request for the box's Games installer (reely-games-helper, run as root by
  reely-games.path, both set up by reely-setup). The installer installs or
  removes only RetroArch and its five cores, nothing else. The first time
  it adds Debian's contrib and non-free sections in a file of its own,
  /etc/apt/sources.list.d/reely-games.sources, using the mirror the box
  already uses (SNES and Mega Drive live in non-free). Its log:
  /var/lib/reely-games/last.log.

- Highlights open straight away: the NBA and MLB lists are kept on disk
  (~/.cache/reely/highlights-nba.json, -mlb.json) and shown as soon as reely
  starts, instead of being listed from YouTube again every time.
- Updating asks only for the newest 30 videos and adds what's new to what's
  kept; the full listing (150) only when nothing is kept, the list is older
  than the days shown, or the newest 30 are all new. At most every 15
  minutes per channel, also across restarts; after a failed try, the next
  visit tries again.
- No more "Loading" over a list you already have: it stays on screen and
  changes only when there are new games (the focus stays put otherwise).

## 0.9.1
- The computer no longer goes to sleep or blanks the screen during a film
  or highlight (it did on a laptop or desktop). While something plays,
  reely asks the desktop through its portal (GNOME, KDE...), like a browser
  playing a video, or systemd-logind where there's no desktop; it lets go
  on pause, stop or reely's own screensaver. mpv does this itself only in
  its own window. Logged once as "keeping the computer awake while a video
  plays (portal|logind)".

## 0.9.0
More than one Jellyfin server.
- On the TV home a small button at the top right shows the server in use
  (Up from the first row). Select lists every server reely is signed in
  to: green is reachable right now, red isn't, grey is being asked; "In
  use" marks the current one. Select switches (the library reloads), hold
  Select removes one, "Add a server" opens the usual sign-in; servers found
  on the network that aren't added yet are listed to add with one press.
- The phone remote's settings have a "Jellyfin servers" section: Use,
  Remove, and Add a server (address, user, password). Adding from the phone
  doesn't switch the TV away from what it's showing.
- A server's token is only ever sent to that server.
- reely.conf: the sign-ins live under [servers] (an array) with
  [session] active=<id>; the single [session] of 0.8 and before is moved
  there by itself. API: GET/POST /api/servers, POST /api/servers/<id>/use,
  DELETE /api/servers/<id>.

## 0.8.2
- The phone remote has the look of the reely remote design: graphite with
  reely's orange, a round pad with dots and an orange ring for OK, Mute at
  the top left, Type and Settings at the top right, Home and Back as round
  buttons with an orange Play/Pause below them (one row on short screens).
  Gestures are unchanged: tap, swipe, hold and turn for volume.

## 0.8.1
- Highlights: a video YouTube refused (403 Forbidden) left the player on
  screen and the remote couldn't leave it. The player now always closes
  when a highlight fails.
- Highlights: the 403 itself. yt-dlp may pick a YouTube client (iOS,
  visionOS) whose stream addresses only work with that client's
  User-Agent; reely passed the addresses alone. It now asks yt-dlp for the
  headers too (`--dump-json`) and sends them. If a stream still doesn't
  open, it tries once more with a single plain stream before giving up.

## 0.8.0
The web page is now a **phone remote**. It opens on the remote; the cog
opens the settings (and games) in a drawer.
- One screen, no scrolling: a round pad with OK, then Home, Play/Pause,
  Type and Back (Back on the right, under the thumb). Hold OK for the menu,
  hold Back for home, hold Play/Pause to stop.
- The pad: tap an arrow for one step; swipe across it to scroll (a quick
  flick goes further); hold an arrow until the ring lights up, then turn
  round it for the volume, and lift to stop. A short guide shows the first
  time (Settings › This phone shows it again).
- Volume and mute are reely's own (mpv's volume, kept across restarts in
  `[state]` in reely.conf), not the TV's. A remote's or keyboard's own
  volume keys change it too.
- Type: what you type on the phone goes into the text field on the TV
  (the Jellyfin sign-in, for one).
- Now playing: the title and position of the film or highlight.
- Signing in once is enough: "Remember this phone" gives the phone a token
  of its own (only its hash is kept, under `[phones]` in reely.conf).
  "Forget this phone" in the drawer removes it; a new web password signs
  every phone out. The API: `/api/remote/key`, `text`, `state`, `volume`
  and `pair` (see WebServer.cpp).

## 0.7.0
The name is now **reely** (user, service, settings in
`~/.config/reely/reely.conf`); a box running "reel" is reinstalled, not
upgraded. New since 0.6.2: the app launcher (TV, NBA, MLB, Games), the NBA
and MLB highlights apps, the Games app (RetroArch) and the web page for
settings and ROMs (port 8080).

Installing:
- **A Debian package, built elsewhere**: `deploy/build-deb.sh` builds
  `reely_X.Y.Z_amd64.deb` in a Debian 13 container (Docker or Podman, any
  computer); `sudo apt install ./reely_…deb` on the box adds only what
  reely needs to run, no compilers or development packages. Its setup
  (`reely-setup`, shared with the source install) does the user, service,
  web password, yt-dlp, Deno and the start.
- Sound on the GK41: the package recommends `firmware-sof-signed` (and
  install.sh installs it for Intel graphics again). Without it Gemini Lake
  has no sound card at all, HDMI included. `reely-setup` now checks for a
  sound card and says what to do when there's none.
- Sound goes to the HDMI output with the TV on it. ALSA's default is the
  card's first device, which on the GK41 is the analog jack: films and
  highlights played in silence. `reely-setup` writes `/etc/asound.conf`
  (only when there's none) for the HDMI output with a TV, through ALSA's
  mixer with a large buffer: straight to the hardware, the sound stuttered
  and dropped out. `[audio] device=` (also on the web page) still picks
  another output, quoted or not.
- `[audio] delayMs` (also on the web page) shifts the sound for lip sync.
- Highlights: in the European morning the lists could come up empty (the
  US game day is still yesterday there, and uploads dated today were taken
  for the future).
- Games are optional: `install.sh --games`, or apt-install RetroArch later.
- install.sh: found nothing to install on a box whose language isn't
  English (apt's "Candidate:" is translated), and showed Debian's version
  as reely's; both fixed.
- `deploy/install.sh` is simpler: it no longer changes apt sources or the
  boot menu, keeps the source in `/opt/reely`, builds a copy first (a failed
  build leaves the installed reely running), and gives the web page a
  random password (shown at the end) instead of reely/reely.
- `deploy/update.sh` is back: `sudo /opt/reely/deploy/update.sh
  reely-X.Y.Z.tar.gz` (or a `.bundle`).
- Installs Deno and python3: since late 2025 yt-dlp needs a JavaScript
  runtime to play YouTube.
- Writes nothing in the `reely` user's home as root (reely.conf and yt-dlp
  are put there as reely), so a link planted there can't become root.
- Shows the web address and password before starting reely, and doesn't
  start it when run on the TV's own console (that would end the session).
- Replaces a Deno older than 2.3; refuses to run from the build area of a
  failed build; an existing `password = x` (spaces), CRLF or empty password
  in reely.conf is handled as QSettings reads it.
- The service caps reely at 2 GB and makes it the first to go when memory
  runs out, never Jellyfin or the panel next to it.
- The USB install's log is no longer readable by everyone (it has the
  web password).
- Notices the panel on the same machine and says what to do about the
  screen, its firewall and Jellyfin.
- The service starts cage with a login session again (`PAMName=login`),
  makes way for the console on tty1 and restarts reely whenever it stops;
  the reconstructed one lacked these, so cage most likely couldn't start.
- USB stick: builds from an unpacked release as well as a git checkout;
  asks for your admin password again and refuses `reely` as the admin name
  (it's the app's own, unprivileged account); `--ssh-key` is back.

Fixes:
- Building: the QML module and the program were both called `reely` and
  collided in the build folder; the module is now `Reely`. Missing files
  restored (`qml/segments.js`, `tests/fake_jellyfin.py`, the installer tests,
  `tools/split-scenes.sh`; `icons/reely.png` was named `reel.png`).
- Highlights after a film no longer send your Jellyfin access token to
  YouTube's servers, and no longer change the film's remembered tracks.
- Highlights: the separate YouTube audio is attached and selected before
  track preferences are applied (they ran first, while the video had no
  audio yet, which could leave a highlight silent).
- Highlights: choosing another game while one is still loading plays the
  one chosen last (it could play the first); Back stops the lookup.
  Scores no longer slip through (5-3, "(120-115 OT)", F/10), nor empty
  brackets. The NBA list no longer picks up Seahawks, Kings (hockey) or
  Spurs vs Wolves (football). Games are grouped by the US game day. A
  failed refresh keeps the list and shows why. yt-dlp's first download
  works on a fresh box (its folder didn't exist), refuses a web page in
  place of the program, and a hung update no longer blocks later ones.
  H.264 streams first.
- Launcher: the focus no longer jumps back to TV when the highlights
  refresh. After signing in on the TV you land in the library, Back leaves
  the sign-in page, and the screensaver no longer covers the Quick Connect
  code.
- Web page: Restart works (reely quits and the service starts it again;
  it used systemctl, which the reely user may not run). Settings are
  checked (ports, numbers, web addresses) and saved all or nothing. ROM
  names can't inject script into the page. The first ROM of a system can
  be uploaded (systems without ROMs were missing), uploads are written
  safely, and the page says why an upload was refused. The password is no
  longer sent to the page.
- Sign-in: a Jellyfin on the same machine is found even behind a firewall
  that drops discovery broadcasts (reely also asks 127.0.0.1). Back on the
  password step returns to the first step.
- Settings written as a list (`nbaKeywords=Lakers, Celtics`,
  `passthrough=ac3,eac3` without quotes) are read correctly; before, the
  keyword filter silently turned off.
- Games: work on ARM boxes (the core folder was the x86 one only), Back
  leaves a game with one press (also with an existing retroarch.cfg), a
  crashed emulator is handled once, and a chatty emulator can no longer
  freeze.

## 0.6.2
- Track choices are remembered: audio and subtitles you pick in the track
  panel come back when you resume, and for a series in every next episode
  (matched by language, forced/SDH and name, since each file numbers its
  tracks differently). Turning subtitles off is remembered too.

## 0.6.1
- Home: the "Recently Added" rows are gone; the home screen is Continue
  Watching (movies, shows), Next Up and Libraries. `recentlyAdded=true`
  under `[home]` in reel.conf brings them back.

## 0.6.0
- Match frame rate: while a video plays, the TV switches to a refresh rate
  that fits it (23.976 Hz for most films, 50 Hz for 25 fps, 59.94 Hz for US
  TV) and back afterwards, so slow pans no longer judder. Playback waits
  ~2 s for the TV to settle. Same resolution, never above 60 Hz; uses 24 Hz
  for 23.976 fps if the TV lacks 23.976. Settings: `[display]` in reel.conf.
  If a switch ever crashes the display, Reel turns this off by itself.
- Home: "Continue Watching: Movies" and "Continue Watching: Shows" as
  separate rows at the top, and the home screen starts on the first row even
  when another row loads first.
- Installer: adds `wlr-randr` (used for the mode switch).

## 0.5.0
- USB installer: `deploy/usb/build-usb.sh` turns Debian 13's network
  installer into a stick that installs a Reel box without questions (except
  which disk, when there are several), then sets Reel up on the first boot.
  Admin login with your password and/or SSH key; reachable as `reel.local`.
- `deploy/install.sh` (was `setup-debian.sh`, which still works): checks the
  hardware and installs the matching VA-API driver and firmware (Intel, AMD;
  i965 for older Intel GPUs), enables Debian's non-free components for it,
  reports which codecs the GPU decodes, quiet 1-second boot. `--check` only
  reports.
- `deploy/update.sh reel-X.Y.Z.bundle`: update in one step.
- Screensaver: clips and backdrops are shuffled in Reel every time it
  starts, and again after each round, never the same clip twice in a row
  (the server's random order kept coming back the same).

## 0.4.2
- Screensaver: no movie backdrop flashes up before the videos start, and
  the fades between video segments now go to black (a backdrop showed
  through). Until Reel knows whether there are videos, it shows just the
  clock.
- `tools/split-scenes.sh`: warns when an output name would make Jellyfin
  hide the file (names ending in `-clip`, `-trailer`, `-scene`, ...); the
  chapters output is now named "NAME (scenes).mkv".

## 0.4.1
- Screensaver videos of any length: long videos play about 3 minutes at a
  time from a random point, fading to black between segments. If the video
  has chapters, segments start and end at a scene.
- `tools/split-scenes.sh`: finds scene changes in a long video with ffmpeg
  and adds them as chapters (lossless), or splits the video into clips
  (lossless at keyframes, or frame-exact with `--exact`).
- Screensaver clips now go through the same playback check as films: a clip
  the box can't decode (e.g. AV1 on the GK41) is converted by the server
  instead of stuttering, and that conversion is stopped after each segment.
- A clip that won't play or stalls is skipped; if none play, the screensaver
  shows backdrops instead.
- A library named "Screensaver" no longer shows on the home screen.

## 0.4.0
- Hardware check at startup: asks the GPU (VA-API) which video formats it
  decodes; logged as `reel: hardware decode (...): H.264, HEVC, ...`.
- Transcoding fallback: Reel tells Jellyfin what it can play (based on that
  check); files it can't (e.g. AV1 on the GK41) are converted by the server.
  If playing the original fails anyway, Reel retries once as a transcode.
  The player shows "Converted by server" when that happens. Transcodes are
  stopped on the server when playback ends. `REEL_DIRECTPLAY=all` turns this off.
- Audio passthrough to a receiver/soundbar via `~/.config/reel/reel.conf`
  (see README).
- Detail pages: Cast & Crew with photos, and More Like This. Selecting a
  person shows their movies and shows.
- Screensaver: slow camera moves in changing directions, title logos fading
  in and out, a nicer clock with the date that drifts slightly (no OLED
  burn-in), and a video mode: clips from a library, collection or playlist
  named "Screensaver" play silently.
- mpv no longer tries youtube-dl or user scripts on Jellyfin streams.
- Fix: logout and other fire-and-forget requests could be cancelled before
  they were sent.

## 0.3.2
- Series pages never open on Specials (season 0) by default: an unstarted or
  finished series opens on its first regular season.
- Next Up explicitly offers S1:E1 for series you haven't started.

## 0.3.1
- Fix: keys stopped working after waking the screensaver (a page could take
  keyboard focus from the screensaver while it was showing).

## 0.3.0
- Audio & subtitle panel during playback (Down, or hold Select).
- Audio and subtitles chosen automatically from the Jellyfin profile
  (preferred languages, subtitle mode incl. Smart); external subtitle files.
- Screensaver: backdrop slideshow with clock after 5 minutes idle
  (`--screensaver=SECONDS`, 0 = off).

## 0.2.0
- Detail pages for movies and series: logo, facts, quality badges, summary,
  Resume / From Beginning / Watched / Favorite.
- Series: season tabs and episode row, opening on the next episode to watch.
- Long-press remote: hold Select = context menu, hold Back = home,
  hold Play/Pause = stop; FLIRC Kodi keys C and X.
- Live refresh of home rows, grids and detail pages after playback or changes.
- Warnings as errors, sanitizer build, tests (fake Jellyfin server).

## 0.1.1
- Hardware decoding: prefer VA-API, EGL on X11, decoder diagnostics
  (`REEL_HWDEC`, `REEL_MPV_LOG`).
- Fix a QML warning in the library grid caption.

## 0.1.0
- First prototype: server discovery, Quick Connect sign-in, home rows,
  library grid, playback through libmpv with progress reporting.
