import QtQuick
import QtQuick.Controls
import Reely

ApplicationWindow {
    id: win
    width: 1920
    height: 1080
    visible: true
    // Full screen once the window has drawn its first frame: asked for any
    // earlier, newer cage (0.2.1, wlroots 0.19) aborts. Under cage the window
    // fills the screen either way.
    property bool shown: false
    visibility: Qt.platform.os === "linux" && !debugWindowed && shown ? Window.FullScreen : Window.Windowed
    onFrameSwapped: if (!shown) Qt.callLater(() => shown = true)
    color: Theme.background
    title: "reely"
    font.family: "Inter"   // falls back to the system sans if not installed

    readonly property bool debugWindowed: Qt.application.arguments.indexOf("--windowed") >= 0

    // Screensaver after this long without input: --screensaver=SECONDS
    // (else what the settings say, 0 = never).
    readonly property int screensaverSeconds: {
        const arg = Qt.application.arguments.find(a => a.startsWith("--screensaver="))
        if (arg) return parseInt(arg.split("=")[1])
        return Prefs.count >= 0 ? Prefs.value("screensaver/minutes") * 60 : 0
    }
    property double lastActivity: Date.now()
    property var pendingPlay: null      // the phone's Play while something played
    // Called from C++ (RemoteInput) on every key, before the key is delivered.
    function userActivity() {
        lastActivity = Date.now()
        // You've moved yourself: the home no longer puts the focus on what
        // was just watched.
        if (!player.showing && stack.currentItem && stack.currentItem.following)
            stack.currentItem.stopFollowing()
        Power.activity()   // also: "stay on" in the last minute
        // Safety net: if the screensaver is showing without focus, give it
        // focus now, so this key wakes it instead of acting on the page behind.
        if (screensaver.active && !screensaver.activeFocus)
            screensaver.forceActiveFocus()
        // And if the focus is on nothing, or on something no longer on the
        // screen, it goes back to what's showing: the keys always do something.
        else if (!win.activeFocusItem || !win.activeFocusItem.visible)
            win.restoreFocus()
    }

    // The power button (the box's, or a remote's power or sleep key): standby
    // where it works, else the question whether to shut down. Not the press that just woke the
    // box: that one sometimes arrives right after waking.
    property double wokeAt: 0
    function powerButton() {
        if (Standby.asleep || win.shuttingDown || Date.now() - wokeAt < 10000) return
        if (Games.running || Installer.state === "working") return
        if (Standby.possible && Standby.works) goStandby()
        else if (Updater.supported) askShutDown()
    }

    Binding { target: Theme; property: "s"; value: win.height / 1080 }

    // ---- Navigation ------------------------------------------------------

    // Opens an item the way a TV would:
    //   Movie / Series        -> detail page
    //   Episode               -> plays from rows like Continue Watching,
    //                            otherwise opens its series
    //   Library / folder      -> grid
    function open(item, playDirect) {
        if (!item || !item.itemId) return
        if (item.type === "Person") {
            stack.push(gridPage, { title: item.name, model: Library.personItems(item.itemId) })
        } else if (item.type === "Movie" || item.type === "Series") {
            if (playDirect && item.type === "Movie") play(item, false)
            else showDetails(item.itemId, item)
        } else if (item.type === "Episode") {
            if (playDirect) play(item, false)
            else showDetails(item.seriesId, null)
        } else if (item.playable) {
            play(item, false)
        } else {
            stack.push(gridPage, { title: item.name, model: Library.libraryItems(item.itemId) })
        }
    }

    function showDetails(itemId, preview) {
        if (!itemId) return
        stack.push(detailPage, { itemId: itemId, preview: preview || ({}),
                                 details: Library.details(itemId) })
    }

    function play(item, fromStart) {
        if (item && item.itemId) player.playItem(item, fromStart)
    }

    function playVideo(video, fromStart) {
        if (video.sound) listenTo(video)
        else if (video.screen) openVideo(video)
        else player.playVideo(video, fromStart ? 0 : Videos.position(video.key))
    }
    // Radio, a podcast: in the music player, with its own screen.
    property string listening: ""
    property var soundCard: ({})          // what plays, to remember how far it got
    function listenTo(video) {
        listening = video.key
        soundCard = video
        toast.show(video.live ? qsTr("Tuning in to %1…").arg(video.title) : qsTr("Getting %1…").arg(video.title))
        Videos.listen(video)
    }

    // OK on a video: some have a page of their own first.
    function openVideo(video) {
        if (video.screen) stack.push(screenPage, { app: video.app, video: video })
        else if (video.page) stack.push(videoPage, { video: video })
        else playVideo(video, false)
    }

    // Hold OK on a video app's video.
    function showVideoActions(video) {
        const at = Videos.position(video.key)
        const actions = [{ label: at > 0 ? qsTr("Resume from %1").arg(Theme.fmtTime(at)) : qsTr("Play"),
                           run: () => playVideo(video, false) }]
        if (at > 0) {
            actions.push({ label: qsTr("Play from Beginning"), run: () => playVideo(video, true) })
            actions.push({ label: qsTr("Remove from Continue watching"), run: () => Videos.forgetPosition(video.key) })
        }
        actions.push(Videos.isLater(video.key)
            ? { label: qsTr("Remove from Watch later"), run: () => Videos.setLater(video, false) }
            : { label: qsTr("Watch later"), run: () => { Videos.setLater(video, true); toast.show(qsTr("In Watch later")) } })
        if (video.channelId) {
            const page = stack.currentItem
            if (!(page && page.channelId === video.channelId))
                actions.push({ label: qsTr("More from %1").arg(video.channel),
                               run: () => stack.push(videosPage, { app: video.app, page: "channel",
                                                                   channelId: video.channelId, channelName: video.channel }) })
            const follows = Videos.isFollowed(video.app, video.channelId)
            actions.push({ label: follows ? qsTr("Stop following %1").arg(video.channel) : qsTr("Follow %1").arg(video.channel),
                           run: () => {
                               Videos.setFollowed(video.app, video.channelId, video.channel, !follows)
                               toast.show(follows ? qsTr("You no longer follow %1").arg(video.channel)
                                                  : qsTr("Following %1").arg(video.channel))
                           } })
        }
        actionMenu.open(video.title, actions)
    }

    function showWeatherMenu() {
        const at = Weather.index, name = Weather.places[at].name
        actionMenu.open(name, [
            { label: qsTr("Add a place"), run: () => stack.push(weatherPlacePage) },
            { label: qsTr("Remove %1").arg(name), run: () => Weather.removePlace(at) },
            { label: Weather.onScreensaver ? qsTr("Not on the screensaver") : qsTr("Show on the screensaver"),
              run: () => {
                  Weather.onScreensaver = !Weather.onScreensaver
                  toast.show(Weather.onScreensaver ? qsTr("On the screensaver, under the clock") : qsTr("Not on the screensaver any more"))
              } },
            { label: Weather.fahrenheit ? qsTr("Degrees in °C") : qsTr("Degrees in °F"), run: () => Weather.fahrenheit = !Weather.fahrenheit },
        ])
    }

    // ---- Music ---------------------------------------------------------------
    // The remote's play, stop and skip buttons, on any page that has no use
    // for them itself.
    function musicKey(key) {
        if (Theme.isPlayPause(key)) Music.togglePause()
        else if (Theme.isStop(key)) Music.stop()
        else if (key === Qt.Key_MediaNext) Music.next()
        else if (key === Qt.Key_MediaPrevious) Music.previous()
        else return false
        return true
    }
    function openMusicNow() {
        if (stack.currentItem && stack.currentItem.objectName !== "musicNow") stack.push(musicNowPage)
    }
    // Where the music comes from: the films' server, or one of its own.
    function chooseMusicServer() {
        const all = Music.servers, films = all.find(s => s.films)
        const items = all.map(s => ({ label: s.name, detail: qsTr("%1 · only for music").arg(s.detail), ticked: s.chosen,
                                      run: () => Music.useServer(s.id) }))
        items.push({ label: qsTr("Same as films"), detail: films ? qsTr("Now %1").arg(films.name) : "",
                     ticked: Music.followsFilms, run: () => Music.useServer("") })
        actionMenu.open(qsTr("Music comes from"), items)
    }
    // Hold OK on a song, album, artist or playlist.
    function showMusicActions(item, list, index) {
        if (!item || !item.id) return
        const page = stack.currentItem, track = item.kind === "track"
        const actions = []
        if (page.objectName !== "musicNow") {
            actions.push({ label: qsTr("Play"), run: () => {
                if (track && list) Music.play(list, index); else Music.playAll(item, "play")
                win.openMusicNow()
            } })
            if (!track) actions.push({ label: qsTr("Shuffle"), run: () => { Music.playAll(item, "shuffle"); win.openMusicNow() } })
            if (Music.active) {
                actions.push({ label: qsTr("Play next"), run: () => { Music.playAll(item, "next"); toast.show(qsTr("Playing next: %1").arg(item.title)) } })
                actions.push({ label: qsTr("Add to queue"), run: () => { Music.playAll(item, "last"); toast.show(qsTr("In the queue: %1").arg(item.title)) } })
            }
        }
        const here = id => page.item && page.item.id === id
        if (track && item.albumId && !here(item.albumId))
            actions.push({ label: qsTr("Go to album"), run: () => stack.push(musicPage, { page: "album", item: {
                kind: "album", id: item.albumId, title: item.album, artist: item.albumArtist || item.artist, artUrl: item.artUrl } }) })
        if (item.kind !== "artist" && item.artistId && !here(item.artistId))
            actions.push({ label: qsTr("Go to artist"), run: () => stack.push(musicPage, { page: "artist", item: {
                kind: "artist", id: item.artistId, title: item.albumArtist || item.artist } }) })
        if (page.objectName === "musicNow") actions.push({ label: qsTr("Stop the music"), run: () => Music.stop() })
        if (actions.length > 0) actionMenu.open(item.title, actions)
    }
    // How far a podcast got, so it goes on there next time.
    Connections {
        target: Music
        property real saved: 0
        function onPositionChanged() {
            const t = Music.track
            if (!t.outside || t.live || t.key !== win.soundCard.key || Math.abs(Music.position - saved) < 10) return
            saved = Music.position
            Videos.savePosition(win.soundCard, Music.position, Music.duration)
        }
    }
    Connections {
        target: Music
        function onFailed(message) { toast.show(message) }
        function onServerSwitched() {   // an album of the other server: back to the start of Music
            const start = stack.find(p => p.objectName === "music" && p.page === "home")
            const now = stack.currentItem
            if (start && now !== start && (now.objectName === "music" || now.objectName === "musicNow")) stack.pop(start)
        }
        function onActiveChanged() {   // the queue is over
            if (!Music.active && stack.currentItem && stack.currentItem.objectName === "musicNow") stack.pop()
        }
    }
    // A film, video or game has its own sound.
    Connections { target: player; function onShowingChanged() { if (player.showing) Music.stop() } }
    Connections { target: Games; function onRunningChanged() { if (Games.running) Music.stop() } }
    // Watching: no looking up of game pictures in the background now.
    readonly property bool watching: player.showing
    onWatchingChanged: Games.setQuiet(watching)

    // Gives focus back to whatever is in charge: an open menu, the player, or
    // the current page. Pages remember which of their own parts had focus.
    // (Used after overlays close. Never relies on a remembered item: it may
    // have been replaced by a refresh meanwhile.)
    function restoreFocus() {
        if (actionMenu.isOpen) actionMenu.forceActiveFocus()
        else if (addSheet.isOpen) addSheet.forceActiveFocus()
        else if (player.showing) player.forceActiveFocus()
        else if (stack.currentItem) stack.currentItem.forceActiveFocus()
    }

    // While an overlay is showing, it owns the keys. Pages may still ask for
    // focus in the background (a page finishing its transition, a refresh,
    // the player closing); if that happens, the overlay takes it right back.
    function isInside(item, container) {
        for (let i = item; i; i = i.parent)
            if (i === container) return true
        return false
    }
    onActiveFocusItemChanged: {
        const overlay = screensaver.active ? screensaver : actionMenu.isOpen ? actionMenu : addSheet.isOpen ? addSheet : null
        if (overlay && activeFocusItem && !isInside(activeFocusItem, overlay))
            Qt.callLater(() => { if (overlay === screensaver ? screensaver.active : overlay.isOpen)
                                     overlay.forceActiveFocus() })
    }

    function goHome() {
        if (stack.depth > 1) stack.pop(null)
    }

    // A tile tapped on the phone: home, and in there. What plays stops first
    // (its place is saved).
    function openFromPhone(key) {
        if (Games.running || Installer.state === "working" || win.shuttingDown || Standby.asleep) return
        win.lastActivity = Date.now()
        Power.activity()
        if (screensaver.active) screensaver.stop()
        if (player.showing) {
            win.pendingPlay = { app: key }
            player.stop()
            return
        }
        actionMenu.close()
        addSheet.close()
        serverPicker.close()
        if (stack.depth > 1) stack.pop(null, StackView.Immediate)
        const page = stack.currentItem
        if (page && page.objectName === "apps") page.openKey(key)
    }
    Connections {
        target: Store
        function onAdded(key, name) { toast.show(qsTr("%1 is on the home screen").arg(name)) }
        function onFailed(key, message) { toast.show(message) }
    }
    Connections { target: Shelf; function onOpenRequested(key) { win.openFromPhone(key) } }

    // ---- Searching everything (FindView) ----------------------------------
    // Something it found, opened as its own app would. row: what else that
    // app found (a song plays with the other songs after it).
    function openFound(item, row) {
        const d = item.data
        if (item.kind === "item") open(d, false)
        else if (item.kind === "game") Games.play(d.system, d.name)
        else if (item.kind === "video") openVideo(d)
        else if (item.kind === "track") {
            const songs = row ? row.items.filter(i => i.kind === "track").map(i => i.data) : [d]
            Music.play(songs, Math.max(0, songs.findIndex(s => s.id === d.id)))
            openMusicNow()
        } else stack.push(musicPage, { page: item.kind, item: d })
    }
    function showFoundActions(item) {
        if (item.kind === "item") showActions(item.data, "")
        else if (item.kind === "video") showVideoActions(item.data)
        else if (item.kind === "artist" || item.kind === "album" || item.kind === "track") showMusicActions(item.data, null, 0)
    }
    // An app's own search, with the text filled in already.
    function searchIn(app, text) {
        const at = { text: text, straight: true }
        if (app === "tv") stack.push(searchPage, at)
        else if (app === "games") stack.push(gamesSearchPage, at)
        else if (app === "music") stack.push(musicPage, Object.assign({ page: "search" }, at))
        else stack.push(videoSearchPage, Object.assign({ app: app }, at))
    }
    // A search button on the remote: in an app its own search, else everything.
    function searchHere() {
        const page = stack.currentItem, name = page ? page.objectName : ""
        if (player.showing || page && page.takesText !== undefined && ["find", "search", "videoSearch", "gamesSearch"].indexOf(name) >= 0) return
        if (name === "home") stack.push(searchPage)
        else if (name === "games") stack.push(gamesSearchPage)
        else if (name === "videos") stack.push(videoSearchPage, { app: page.app })
        else if (name === "music" || name === "musicNow") { if (page.page !== "search") stack.push(musicPage, { page: "search" }) }
        else stack.push(findPage)
    }
    // Said to the phone (the keys, the volume and playing a title are main.cpp's).
    function doVoice(what, arg, app, number) {
        const music = Music.active && !player.showing
        if (what === "pause") { if (music) Music.setPaused(true); else if (player.showing) player.setPaused(true) }
        else if (what === "resume") { if (music) Music.setPaused(false); else if (player.showing) player.setPaused(false) }
        else if (what === "stop") { if (player.showing) player.stop(); else Music.stop() }
        else if (what === "next") {
            if (player.showing && player.item && player.item.type === "Episode") Library.playEpisodeAfter(player.item)
            else if (music) Music.next()
            else if (arg === "episode") toast.show(qsTr("Say of which series: \"play the next episode of\" and its name."))
        }
        else if (what === "restart") { if (music) Music.seek(-100000); else if (player.showing) player.seek(-100000) }
        else if (what === "subtitles") { if (player.showing) player.setSubtitles(number > 0) }
        else if (what === "playing") { if (player.showing) player.showInfo(); else if (!Music.active) toast.show(qsTr("Nothing is playing.")) }
        else if (what === "previous") { if (music) Music.previous() }
        else if (what === "seek") { if (music) Music.seek(number); else if (player.showing) player.seek(number) }
        else if (what === "open") openFromPhone(arg)
        else if (what === "ask") Videos.ask(app, arg)
        else if (what === "show") { if (goingThere({ show: arg })) win.showDetails(arg, null) }
        else if (what === "search") {
            if (app) openFromPhoneSearch({ app: app, text: arg })
            else if (goingThere({ search: arg })) stack.push(findPage, { text: arg }, StackView.Immediate)
        }
        else if (what === "standby") {
            if (Standby.possible && Standby.works) goStandby()
            else askShutDown()
        }
        else if (what === "shutdown") askShutDown()
        else if (what === "sleep") { if (number > 0) Power.setSleepMinutes(number); else Power.clearSleep() }
    }
    // An app's answer when it was spoken to ("reely": 12): what it says goes
    // where reely's own answer was; then what it opens, plays or searches.
    Connections {
        target: Videos
        function onVoiceAnswered(app, a, error) {
            const name = Videos.appName(app)
            if (!a || !(a.say || a.open || a.play || a.search)) {
                Voice.tell(error === "" ? qsTr("%1 doesn't listen yet. Say \"search %1 for\" and what you want.").arg(name)
                         : error === "nothing" ? qsTr("%1 didn't know what to do with that.").arg(name) : error, false)
                return
            }
            Voice.tell(a.say || (a.play ? a.play.title : a.open ? a.open.title : qsTr("Searching %1 for \"%2\"").arg(name).arg(a.search)))
            if ((a.play || a.open || a.search) && goingThere({ app: app, answer: a })) win.followAnswer(app, a)
        }
    }
    function followAnswer(app, a) {
        if (a.play) playVideo(a.play, false)
        else if (a.open) openVideo(a.open)
        else if (a.search) searchIn(app, a.search)
    }
    // Off to another page: what plays stops first (its place is saved), and
    // then this comes again.
    function goingThere(what) {
        if (Games.running || Installer.state === "working" || win.shuttingDown || Standby.asleep) return false
        if (player.showing) {
            win.pendingPlay = { voice: what }
            player.stop()
            return false
        }
        actionMenu.close()
        addSheet.close()
        serverPicker.close()
        if (stack.depth > 1) stack.pop(null, StackView.Immediate)
        return true
    }
    Connections {
        target: Voice
        function onWished(what, arg, app, number) { win.doVoice(what, arg, app, number) }
        function onListening(on) {
            win.lastActivity = Date.now()
            Power.activity()
            if (on && screensaver.active) screensaver.stop()
        }
    }

    // Tapped on the phone: a result, or "See all" of an app.
    function openFromPhoneSearch(what) {
        if (Games.running || Installer.state === "working" || win.shuttingDown || Standby.asleep) return
        win.lastActivity = Date.now()
        Power.activity()
        if (screensaver.active) screensaver.stop()
        if (player.showing) {
            win.pendingPlay = { found: what }
            player.stop()
            return
        }
        actionMenu.close()
        addSheet.close()
        serverPicker.close()
        if (stack.depth > 1) stack.pop(null, StackView.Immediate)
        if (what.item) openFound(what.item, null)
        else searchIn(what.app, what.text)
    }
    Connections {
        target: Finder
        function onOpenRequested(item) { win.openFromPhoneSearch({ item: item }) }
        function onAllRequested(app, text) { win.openFromPhoneSearch({ app: app, text: text }) }
    }

    function showStart() {
        stack.clear()
        stack.push(appsHomePage)
    }

    // Long-press Select (or Menu / C on a keyboard) on any item.
    // `context` is "details" when already on that item's detail page.
    function showActions(item, context) {
        if (!item || !item.itemId) return
        const actions = []
        if (item.playable) {
            if (item.resumeSeconds > 5) {
                actions.push({ label: qsTr("Resume from %1").arg(Theme.fmtTime(item.resumeSeconds)),
                               run: () => play(item, false) })
                actions.push({ label: qsTr("Play from Beginning"), run: () => play(item, true) })
            } else {
                actions.push({ label: qsTr("Play"), run: () => play(item, true) })
            }
        }
        if (context !== "details") {
            if (item.type === "Episode" && item.seriesId)
                actions.push({ label: qsTr("Go to Series"), run: () => showDetails(item.seriesId, null) })
            else if (item.type === "Movie" || item.type === "Series")
                actions.push({ label: qsTr("Show Details"), run: () => showDetails(item.itemId, item) })
        }
        if (["Movie", "Series", "Season", "Episode", "Video"].indexOf(item.type) >= 0) {
            actions.push(item.played
                ? { label: qsTr("Mark as Unwatched"), run: () => Library.setPlayed(item.itemId, false) }
                : { label: qsTr("Mark as Watched"), run: () => Library.setPlayed(item.itemId, true) })
            if (Library.canFavorite)
                actions.push(item.favorite
                    ? { label: qsTr("Remove from Favorites"), run: () => Library.setFavorite(item.itemId, false) }
                    : { label: qsTr("Add to Favorites"), run: () => Library.setFavorite(item.itemId, true) })
        }
        if (actions.length > 0)
            actionMenu.open(item.type === "Episode" ? item.subtitle : item.name, actions)
    }

    Connections {
        target: Gamepads
        function onConnected(name, hint) {
            win.lastActivity = Date.now()
            toast.show(qsTr("%1 connected. %2.").arg(name).arg(hint))
        }
        function onDisconnected(name) { toast.show(qsTr("%1 disconnected").arg(name)) }
        function onUnreadable() { toast.show(qsTr("reely isn't allowed to read the controller. Restart the box, then try again.")) }
    }
    function showControllers() {
        const names = Gamepads.names
        actionMenu.open(names.length === 0
            ? qsTr("No controller connected. Plug one in with a USB cable. Some cables only charge: if nothing happens, try another one.")
            : qsTr("In reely a controller works as the remote. In a game, hold its middle button (PS, Xbox or Home) to leave."),
            names.length === 0 ? [{ label: qsTr("OK"), run: () => {} }] : names.map(n => ({ label: n, detail: qsTr("Connected"), run: () => {} })))
    }
    // The box itself: connect a phone, the settings, sleep, off.
    // On the TV tile, and on Apps (which can't be removed).
    function boxActions() {
        const items = [{ label: qsTr("Connect a phone"), run: () => stack.push(connectPage) },
                       { label: qsTr("Settings"), run: () => stack.push(settingsPage) }]
        if (!Updater.supported) return items
        items.push({ label: win.sleepLabel(), run: () => win.chooseSleep(false) })
        if (Standby.possible && Standby.works)
            items.push({ label: qsTr("Switch off"), detail: qsTr("Standby or shut down"), run: () => win.chooseOff() })
        else items.push({ label: qsTr("Shut down"), run: () => win.askShutDown() })
        return items
    }
    // Hold OK on a tile.
    function showTileMenu(key, name) {
        if (key === "install" || key === "update" || key === "settings") return
        const place = [
            { label: qsTr("Move"), detail: qsTr("Use the arrows to move it, then press OK"), run: () => stack.currentItem.startMove(key) },
        ].concat(removeActions(key, name))
        if (key === "apps") actionMenu.open(Updater.current ? qsTr("Apps · reely %1").arg(Updater.current) : name, boxActions())
        else if (key === "tv") actionMenu.open(Updater.current ? qsTr("TV · reely %1").arg(Updater.current) : name, boxActions().concat(place))
        else if (key === "games" && Games.available && Games.setupState !== "working") showGamesMenu(place)
        else actionMenu.open(name, place.concat([{ label: qsTr("All apps"), run: () => stack.push(appsPage) }]))
    }
    // Removing an app: the ones that aren't reely's own can go completely.
    function appInfo(key) { return Shelf.all.find(a => a.key === key) || ({}) }
    function hasSaved(kept) { return !!kept && !!(kept.channels || kept.later || kept.started) }
    function removeActions(key, name) {
        const kept = appInfo(key).kept
        const remove = { label: qsTr("Remove from the home screen"), run: () => win.removeApp(key, name),
                         detail: hasSaved(kept) ? qsTr("Keeps everything you saved in it") : qsTr("You can add it back at any time") }
        return kept ? [remove, eraseAction(key, name)] : [remove]
    }
    function listed(parts) {
        return parts.length < 2 ? parts.join("") : parts.slice(0, -1).join(", ") + qsTr(" and ") + parts[parts.length - 1]
    }
    function eraseAction(key, name) {
        const kept = appInfo(key).kept
        return { label: qsTr("Remove completely"),
                 detail: hasSaved(kept) ? qsTr("Also deletes everything you saved in it") : qsTr("Also deletes the app's own data"),
                 run: () => win.hasSaved(kept) ? win.askErase(key, name, kept) : win.eraseApp(key, name) }
    }
    function askErase(key, name, kept) {
        const parts = []
        if (kept.channels) parts.push(kept.channels === 1 ? qsTr("the channel you follow") : qsTr("the %1 channels you follow").arg(kept.channels))
        if (kept.later) parts.push(kept.later === 1 ? qsTr("the video in Watch later") : qsTr("the %1 videos in Watch later").arg(kept.later))
        if (kept.started) parts.push(kept.started === 1 ? qsTr("where you left off in 1 video") : qsTr("where you left off in %1 videos").arg(kept.started))
        actionMenu.open(qsTr("Remove %1 completely?").arg(name), [
            { label: qsTr("Keep it"), run: () => {} },
            { label: qsTr("Remove completely"), run: () => win.eraseApp(key, name) },
        ], qsTr("This also deletes %1. It can’t be undone.").arg(listed(parts)))
    }
    function eraseApp(key, name) {
        if (Shelf.erase(key)) toast.show(qsTr("%1 and everything you saved in it have been removed").arg(name))
    }
    function removeApp(key, name) {
        Shelf.setOn(key, false)
        toast.show(qsTr("%1 has been removed from the home screen. You can add it back in Apps.").arg(name))
    }
    // The sleep timer: its line says what's set.
    function sleepLabel() {
        if (Power.sleepMode === "end") return qsTr("Sleep timer · when this ends")
        if (Power.sleepMode === "timer") return qsTr("Sleep timer · %1 min left").arg(Power.sleepMinutesLeft)
        return qsTr("Sleep timer")
    }
    function chooseSleep(playing) {
        const pick = (label, run) => ({ label: label, run: () => { run(); toast.show(win.sleepLabel()) } })
        const items = [
            pick(qsTr("Off"), () => Power.clearSleep()),
            pick(qsTr("30 minutes"), () => Power.setSleepMinutes(30)),
            pick(qsTr("1 hour"), () => Power.setSleepMinutes(60)),
            pick(qsTr("1½ hours"), () => Power.setSleepMinutes(90)),
            pick(qsTr("2 hours"), () => Power.setSleepMinutes(120)),
        ]
        if (playing) items.push(pick(qsTr("When this ends"), () => Power.setSleepAtEnd()))
        actionMenu.open(win.sleepLabel(), items)
    }
    // Watching, playing a game or updating isn't "nothing happening".
    Binding {
        target: Power
        property: "busy"
        value: (player.showing && !player.paused) || Music.playing || Games.running || Installer.state === "working"
               || Updater.state === "working"
    }
    // The last minute: any button keeps the box on.
    Rectangle {
        z: 1001
        visible: Power.warning && !win.shuttingDown && !Standby.asleep
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 90 * Theme.s }
        width: warnColumn.implicitWidth + 96 * Theme.s
        height: warnColumn.implicitHeight + 52 * Theme.s
        radius: 28 * Theme.s
        color: "#f2202329"
        Column {
            id: warnColumn
            anchors.centerIn: parent
            spacing: 8 * Theme.s
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: (Standby.on ? qsTr("Going to standby in %1") : qsTr("Shutting down in %1")).arg("0:" + String(Power.warningSeconds).padStart(2, "0"))
                color: Theme.text
                font.pixelSize: 40 * Theme.s
                font.weight: Font.DemiBold
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: (Power.warningReason === "idle" ? qsTr("You haven't used reely for a while. ") : qsTr("The sleep timer has finished. "))
                      + qsTr("Press any button to keep it on.")
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
            }
        }
    }

    // ---- Standby
    function chooseOff() {
        const hours = Power.idleHours
        actionMenu.open(qsTr("Switch off"), [
            { label: qsTr("Standby"), detail: qsTr("Back within seconds, uses a little power"), run: () => win.goStandby() },
            { label: qsTr("Shut down"), detail: qsTr("Uses the least power, but takes longer to start"),
              run: () => { if (!Updater.shutDownBox()) win.busyNote() } },
            { label: hours > 0 ? qsTr("When nothing happens for %1 hours").arg(hours) : qsTr("When nothing happens"),
              detail: hours > 0 ? (Standby.on ? qsTr("The box goes to standby") : qsTr("The box shuts down")) : qsTr("The box stays on"),
              run: () => win.chooseIdle() },
            { label: qsTr("Try the buttons that wake the box"), run: () => win.askButton() },
        ])
    }
    function busyNote() { toast.show(qsTr("Updates are being installed. Try again when that's done.")) }
    function goStandby() { if (!Standby.sleep()) busyNote() }
    function chooseIdle() {
        const pick = (label, hours, standby) => ({
            label: label, ticked: Power.idleHours === hours && (hours === 0 || Standby.on === standby),
            run: () => {
                Power.setIdleHours(hours)
                if (hours > 0) Standby.setOn(standby)
                toast.show(hours === 0 ? qsTr("The box stays on") : standby ? qsTr("The box goes to standby after %1 hours").arg(hours)
                                                                            : qsTr("The box shuts down after %1 hours").arg(hours))
            } })
        actionMenu.open(qsTr("When nothing plays and nobody presses a button"), [pick(qsTr("Stay on"), 0, false)].concat(
            Standby.possible && Standby.works ? [pick(qsTr("Go to standby after 2 hours"), 2, true), pick(qsTr("Go to standby after 4 hours"), 4, true)] : [],
            [pick(qsTr("Shut down after 2 hours"), 2, false), pick(qsTr("Shut down after 4 hours"), 4, false)]))
    }
    // Trying it, step by step.
    function askStandby() {
        actionMenu.open(qsTr("Shall we try standby?"), [
            { label: qsTr("Try it now"), run: () => { if (!Standby.tryIt()) win.busyNote() } },
            { label: qsTr("Not now"), run: () => {} },
        ], qsTr("The box goes to sleep and wakes up by itself after 20 seconds. The TV may say that there is no signal, and that is normal.\n\nIf the box doesn't come back within a minute, hold its power button until it switches off, and then start it again. Nothing has changed in that case."))
    }
    function askSound() {
        actionMenu.open(qsTr("The box woke up"), [
            { label: qsTr("Yes, picture and sound are fine"), run: () => { Standby.setWorks(true); win.askButton() } },
            { label: qsTr("I don't hear anything"), run: () => win.noSound() },
            { label: qsTr("Play the sound again"), run: () => { Standby.playSound(); win.askSound() } },
        ], qsTr("You can see this, so the picture works. Did you hear the short sound as well?"))
    }
    function noSound() {
        Standby.setWorks(false)
        actionMenu.open(qsTr("Standby isn't a good idea on this box"), [
            { label: qsTr("OK"), run: () => {} },
        ], qsTr("The sound doesn't come back after standby. If you don't hear anything in films either, restart the box and the sound will be back. reely keeps shutting down as before."))
    }
    function askButton() {
        actionMenu.open(qsTr("What can wake the box?"), [
            { label: qsTr("Go to sleep now"), run: () => { if (!Standby.tryButton()) win.busyNote() } },
            { label: qsTr("Skip this"), run: () => win.standbyWorks("") },
        ], qsTr("The box goes to sleep once more. Wait ten seconds, and then press a button on your remote or keyboard, the PS button on a controller that is paired over Bluetooth, or \"Turn on\" in the phone app.\n\nIf nothing happens, the box wakes up by itself after a minute."))
    }
    function standbyWorks(result) {
        const seen = []
        if (Standby.wakers.includes("usb")) seen.push(qsTr("your remote or keyboard"))
        if (Standby.wakers.includes("bluetooth")) seen.push(qsTr("your Bluetooth device"))
        if (Standby.wakers.includes("network")) seen.push(qsTr("the phone app"))
        const known = seen.length > (result ? 1 : 0) ? qsTr("So far, %1 woke the box.").arg(listed(seen)) : ""
        actionMenu.open(qsTr("Standby works on this box"), [
            { label: qsTr("Use standby from now on"), detail: qsTr("Also for the sleep timer"), run: () => {
                Standby.setOn(true)
                toast.show(qsTr("To go to standby, hold OK on the TV tile and choose Switch off"))
            } },
            { label: qsTr("Try another button"), run: () => win.askButton() },
            { label: qsTr("Keep shutting down"), run: () => Standby.setOn(false) },
        ], [result, known, qsTr("The power button on the box nearly always works too.")].filter(t => t).join("\n\n"))
    }
    Connections {
        target: Standby
        function onAboutToSleep() {
            actionMenu.close()
            addSheet.close()
            if (screensaver.active) screensaver.stop()
            if (player.showing) player.stop()
            Music.stop()
        }
        function onWoke(what, seconds, by) {
            win.lastActivity = Date.now()
            win.wokeAt = Date.now()
            ahead.restart()
            if (what === "try") { win.askSound(); hearIt.restart() }
            else if (what === "button")
                win.standbyWorks(by === "clock" ? qsTr("That button didn't wake the box: it woke up by itself after a minute.")
                    : seconds < 8 ? qsTr("The box woke up again after %1 seconds. If you didn't press anything by then, something else is waking it.").arg(Math.max(1, seconds))
                    : by === "network" ? qsTr("The phone app woke the box.")
                    : by === "button" ? qsTr("The box's power button woke it.") : qsTr("Your button woke the box."))
        }
        function onFailed(message) { toast.show(qsTr("Standby didn't work: %1").arg(message)) }
    }
    // The picture first; the TV needs a moment before it plays sound again.
    Timer { id: hearIt; interval: 3000; onTriggered: Standby.playSound() }
    // The network is back a few seconds after the box.
    Timer { id: ahead; interval: 6000; onTriggered: { Weather.refresh(); Videos.lookAhead() } }
    Timer {
        interval: 4000
        running: Standby.lost
        onTriggered: {
            Standby.dismissLost()
            actionMenu.open(qsTr("The box didn't come back from standby"), [{ label: qsTr("OK"), run: () => {} }],
                            qsTr("That happens with some boxes, and nothing is broken. reely keeps shutting down as before."))
        }
    }

    // Shut down asks first (Cancel is where the focus starts).
    function askShutDown() {
        actionMenu.open(qsTr("Shut down the box? You can start it again with its power button."), [
            { label: qsTr("Cancel"), run: () => {} },
            { label: qsTr("Shut down"), run: () => {
                if (!Updater.shutDownBox()) toast.show(qsTr("Updates are being installed. Try again when that's done."))
            } },
        ])
    }
    function askRestart() {
        actionMenu.open(qsTr("Restart the box? It takes about a minute."), [
            { label: qsTr("Cancel"), run: () => {} },
            { label: qsTr("Restart"), run: () => { if (!Updater.restartBox()) win.busyNote() } },
        ])
    }
    // From the settings.
    function doSetting(what) {
        if (what === "connect") stack.push(connectPage)
        else if (what === "addServer") stack.push(addServerPage)
        else if (what === "controllers") showControllers()
        else if (what === "standby") goStandby()
        else if (what === "shutdown") askShutDown()
        else if (what === "restart") askRestart()
        else if (what === "sleep") chooseSleep(false)
        else if (what === "idle") chooseIdle()
        else if (what === "tryStandby") askStandby()
        else if (what === "tryButton") askButton()
        else if (what === "update") checkForUpdates()
        else if (what === "saver") screensaver.start()
    }
    Connections {
        target: Prefs
        function onChanged(key) {
            if (!key.startsWith("audio/")) return
            player.audioOptionsChanged()
            Library.readPlayback()
        }
    }
    property bool checkingForUpdates: false
    function checkForUpdates() {
        if (Updater.state === "working" || Updater.any || Updater.reboot) {   // already known: show it
            stack.push(updatePage)
            return
        }
        if (Updater.check()) {
            checkingForUpdates = true
            toast.show(qsTr("Checking for updates…"))
        } else {
            toast.show(qsTr("The updater is busy: try again in a minute."))
        }
    }
    // Shutting down (from here, the phone or the web page): stop what plays
    // (its place is saved), and say so.
    property bool shuttingDown: false
    Connections {
        target: Updater
        function onAboutToShutDown() {
            win.shuttingDown = true
            if (player.showing) player.stop()
            Music.stop()
        }
        function onShutDownFailed() {
            win.shuttingDown = false
            toast.show(qsTr("Couldn't shut down. Try again in a minute."))
        }
    }
    Rectangle {
        anchors.fill: parent
        z: 1000
        visible: win.shuttingDown || Standby.asleep
        color: "black"
        // The button that wakes the box does nothing else. Afterwards the
        // focus goes to what's in charge now: what had it before may have
        // closed meanwhile (the menu standby was chosen from, the screensaver).
        onVisibleChanged: {
            if (visible) forceActiveFocus()
            else win.restoreFocus()
        }
        Keys.onPressed: event => event.accepted = true
        Keys.onReleased: event => event.accepted = true
        Text {
            anchors.centerIn: parent
            text: win.shuttingDown ? qsTr("Shutting down…") : qsTr("Standby")
            color: "#9a9ca3"
            font.pixelSize: 40 * Theme.s
        }
        MouseArea { anchors.fill: parent }   // nothing behind it reacts any more
    }
    Connections {
        target: Updater
        function onChanged() {
            if (!win.checkingForUpdates || Updater.state === "checking") return
            win.checkingForUpdates = false
            if (Updater.any || Updater.reboot) stack.push(updatePage)
            else if (Updater.state === "failed") toast.show(qsTr("Couldn't check for updates: %1").arg(Updater.message))
            else toast.show(qsTr("reely %1 is up to date").arg(Updater.current))
        }
    }

    // Long-press on the Games tile.
    function showGamesMenu(more) {
        const installed = Games.consoles.filter(c => c.installed)
        let roms = 0
        for (const c of installed) roms += c.romCount
        actionMenu.open("Games · " + Theme.count(installed.length, qsTr("console"), qsTr("consoles"))
                        + " · " + Theme.count(roms, qsTr("game"), qsTr("games")), [
            { label: qsTr("Add or remove consoles"), run: () => stack.push(gamesSetupPage) },
            { label: qsTr("Add games from your phone"), run: () => stack.push(gamesSetupPage, { phase: "ready" }) },
            { label: qsTr("Uninstall Games"), run: () => actionMenu.open(
                  qsTr("Uninstall Games? Your game files and saves stay on the box."), [
                      { label: qsTr("Uninstall"), run: () => {
                          if (Games.setUp([])) stack.push(gamesSetupPage, { job: "remove" })
                      } },
                      { label: qsTr("Cancel"), run: () => {} },
                  ]) },
        ].concat(more))
    }

    StackView {
        id: stack
        anchors.fill: parent
        focus: true
        Component.onCompleted: win.showStart()

        // Short, soft crossfades: the Apple TV way, not sliding panels.
        pushEnter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal } }
        pushExit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.normal } }
        popEnter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal } }
        popExit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.normal } }

        // Keys no page handled.
        Keys.onPressed: event => {
            if (Music.active && win.musicKey(event.key)) {
                event.accepted = true
            } else if (event.key === Qt.Key_Search) {
                win.searchHere()
                event.accepted = true
            } else if (Theme.isHome(event.key)) {
                win.goHome()
                event.accepted = true
            } else if (Theme.isBack(event.key) && stack.depth > 1) {
                // On the sign-in page's later steps Back returns to its first
                // step (the text fields keep Backspace for typing); from the
                // first step, back to the apps.
                const page = stack.currentItem
                if (page && page.objectName === "login" && page.stage > 0)
                    page.goTo(0)
                else
                    stack.pop()
                event.accepted = true
            }
        }
    }

    Component { id: loginPage; LoginView { objectName: "login" } }
    // Sign-in pages are all named "login": once signed in they go together.
    Component {
        id: addServerPage
        AddServerView {
            objectName: "login"
            onJellyfinChosen: stack.push(loginPage)
            onPlexChosen: stack.push(plexPage)
        }
    }
    Component { id: plexPage; PlexSignInView { objectName: "login" } }
    Component {
        id: homePage
        HomeView {
            objectName: "home"
            onServersRequested: serverPicker.open()
            onSearchRequested: stack.push(searchPage)
            onOpenItem: (item, playDirect) => win.open(item, playDirect)
            onPlayItem: item => win.play(item, false)
            onActionsRequested: item => win.showActions(item, "")
        }
    }
    Component {
        id: searchPage
        SearchView {
            onOpenItem: item => win.open(item, false)
            onActionsRequested: item => win.showActions(item, "")
        }
    }
    Component {
        id: gridPage
        GridPage {
            onOpenItem: item => win.open(item, false)
            onPlayItem: item => win.play(item, false)
            onActionsRequested: item => win.showActions(item, "")
        }
    }
    Component {
        id: appsHomePage
        AppsHome {
            objectName: "apps"
            // At once: the next letters typed on the phone land there.
            onSearchRequested: text => stack.push(findPage, { text: text }, text ? StackView.Immediate : StackView.PushTransition)
            onOpenTv: stack.push(Library.loggedIn ? homePage : addServerPage)
            onOpenGames: stack.push(gamesPage)
            onOpenGamesSetup: stack.push(gamesSetupPage)
            onOpenApps: stack.push(appsPage)
            onOpenSettings: stack.push(settingsPage)
            onOpenInstall: stack.push(installPage)
            onMenuRequested: (key, name) => win.showTileMenu(key, name)
            onOpenUpdate: stack.push(updatePage)
            onOpenVideos: app => {
                if (win.appInfo(app).pulled) addSheet.open(win.appInfo(app), "pulled")
                else stack.push(Videos.about(app).key && !Videos.about(app).follow ? outsidePage : videosPage, { app: app })
            }
            onOpenMusic: stack.push(musicPage)
            onOpenWeather: stack.push(weatherPage)
            onOpenMoments: stack.push(momentsPage)
        }
    }
    Component {
        id: appsPage
        AppsView {
            onMenuRequested: app => actionMenu.open(app.name, (app.update ? [
                { label: qsTr("Look at the update"), detail: qsTr("It wants to connect to more websites"), run: () => addSheet.open(app, "update") },
            ] : []).concat([
                { label: qsTr("Move"), detail: qsTr("Use the arrows to move it, then press OK"), run: () => stack.currentItem.startMove(app.key) },
            ], win.removeActions(app.key, app.name), [{ label: qsTr("Open"), run: () => win.openFromPhone(app.key) }]))
            // Off the home screen, but it left something behind.
            onLeftMenuRequested: app => actionMenu.open(app.name, [
                { label: qsTr("Add"), run: () => stack.currentItem.add(app) },
                win.eraseAction(app.key, app.name),
            ])
            onAdded: app => toast.show(qsTr("%1 is on the home screen").arg(app.name))
            onAsked: app => addSheet.open(app)
            onPulledChosen: app => addSheet.open(app, "pulled")
        }
    }
    Component {
        id: gamesPage
        GamesView {
            onSearchRequested: stack.push(gamesSearchPage)
            onAllRequested: (title, roms) => stack.push(gamesGridPage, { title: title, roms: roms })
        }
    }
    Component { id: gamesGridPage; GamesGridView { } }
    Component { id: gamesSearchPage; GamesSearchView { } }
    Component {
        id: findPage
        FindView {
            onChosen: (item, row) => win.openFound(item, row)
            onActionsRequested: item => win.showFoundActions(item)
            onAllRequested: (app, text) => win.searchIn(app, text)
        }
    }
    Component {
        id: gamesSetupPage
        GamesSetupView {
            onOpenGames: stack.replace(gamesPage)
            onFinished: message => {
                if (stack.currentItem && stack.currentItem.objectName === "gamesSetup") stack.pop()
                toast.show(message)
            }
        }
    }
    Component {
        id: updatePage
        UpdateView { }
    }
    Component {
        id: settingsPage
        SettingsView {
            facts: ({ sleep: Power.sleepMode === "timer" ? qsTr("%1 minutes left").arg(Power.sleepMinutesLeft) : Power.sleepMode === "end" ? qsTr("When this ends") : qsTr("Off") })
            onRequested: what => win.doSetting(what)
            onMenuRequested: (title, actions, note) => actionMenu.open(title, actions, note)
            onSaid: message => toast.show(message)
        }
    }
    Component {
        id: connectPage
        ConnectView { }
    }
    Component {
        id: installPage
        InstallView { }
    }
    // The video apps (YouTube, ...): one set of pages for all of them.
    Component {
        id: videosPage
        VideosView {
            onPlayRequested: video => win.playVideo(video, false)
            onActionsRequested: video => win.showVideoActions(video)
            onSearchRequested: stack.push(videoSearchPage, { app: app })
            onPageRequested: page => stack.push(videosPage, { app: app, page: page })
        }
    }
    // The same for an app from outside reely.
    Component {
        id: outsidePage
        OutsideView {
            onChosen: video => win.openVideo(video)
            onActionsRequested: video => win.showVideoActions(video)
            onSearchRequested: stack.push(videoSearchPage, { app: app })
            onLaterRequested: stack.push(outsidePage, { app: app, page: "later" })
            onSettingsRequested: stack.push(appSettingsPage, { app: app })
        }
    }
    Component {
        id: appSettingsPage
        AppSettingsView {}
    }
    Component { id: momentsPage; MomentsView { onOpenList: (kind, key) => stack.push(momentsListPage, { kind: kind, key: key })
                                                onOpenSettings: stack.push(momentsSettingsPage) } }
    Component { id: momentsListPage; MomentsList { onShow: (items, index) => stack.push(momentsViewerPage, { items: items, index: index }) } }
    Component { id: momentsViewerPage; MomentsViewer { onPlayVideo: (url, title) => player.playMoment(url, Moments.authHeader(), title) } }
    Component { id: momentsSettingsPage; MomentsSettings {} }
    Component {
        id: screenPage
        ScreenView { onSaid: text => toast.show(text) }
    }
    Component {
        id: videoPage
        OutsidePageView {
            onPlayRequested: (video, fromStart) => win.playVideo(video, fromStart)
            onChosen: video => win.openVideo(video)
            onActionsRequested: video => win.showVideoActions(video)
        }
    }
    Component {
        id: weatherPage
        WeatherView {
            onMenuRequested: win.showWeatherMenu()
            onPlaceWanted: stack.push(weatherPlacePage)
        }
    }
    Component { id: weatherPlacePage; WeatherPlaceView { onChosen: stack.pop() } }
    Component {
        id: musicPage
        MusicView {
            onPageRequested: (page, item) => stack.push(musicPage, { page: page, item: item })
            onNowRequested: win.openMusicNow()
            onServerRequested: win.chooseMusicServer()
            onActionsRequested: (item, list, index) => win.showMusicActions(item, list, index)
        }
    }
    Component {
        id: musicNowPage
        MusicNowView {
            onQueueRequested: stack.push(musicPage, { page: "queue" })
            onActionsRequested: item => win.showMusicActions(item, null, 0)
        }
    }
    Component {
        id: videoSearchPage
        VideoSearchView {
            onPlayRequested: video => win.openVideo(video)
            onActionsRequested: video => win.showVideoActions(video)
        }
    }
    Component {
        id: detailPage
        DetailView {
            onOpenItem: item => win.open(item, false)
            onPlayItem: (item, fromStart) => win.play(item, fromStart)
            onActionsRequested: (item, context) => win.showActions(item, context)
        }
    }

    Connections {
        target: Library
        function onSessionChanged() {
            // Just signed in on the TV's login page: on to the library (back
            // to the home it was opened from, when adding a server there).
            // Switched servers on the home: it reloads itself.
            // Signed out (or the server dropped the session): back to the apps.
            const page = stack.currentItem
            if (Library.loggedIn && page && page.objectName === "login") {
                // Every sign-in page in a row goes (Add a server, Plex...).
                let first = stack.depth - 1
                while (first > 1 && stack.get(first - 1).objectName === "login") first--
                const below = first > 0 ? stack.get(first - 1) : null
                if (below && (below.objectName === "home" || below.objectName === "settings")) stack.pop(below)
                else stack.replace(stack.get(first), homePage)
            } else if (Library.loggedIn && page && (page.objectName === "home" || page.objectName === "settings")) {
                // HomeView reloads
            } else if (!page || page.objectName !== "settings") {   // removed the last server there: stay
                win.showStart()
            }
        }
        function onErrorOccurred(message) { toast.show(message) }
        // Chosen on the phone (its search results): open it here.
        function onOpenRequested(itemId) {
            if (player.showing) return
            win.showDetails(itemId, null)
        }
        // Play pressed in the phone app's library: play it here, now. What
        // plays already stops first (its place is saved as usual).
        function onPlayRequested(item, fromStart) {
            win.lastActivity = Date.now()
            Power.activity()
            if (screensaver.active) screensaver.stop()
            if (player.showing) {
                win.pendingPlay = { item: item, fromStart: fromStart }
                player.stop()
            } else {
                win.play(item, fromStart)
            }
        }
    }

    Connections {
        target: Highlights
        function onStreamResolveFailed(watchUrl, message) { toast.show(message) }
    }

    Connections {
        target: Videos
        function onStreamResolveFailed(watchUrl, message) { toast.show(message) }
        function onSoundReady(key, track) {
            if (key !== win.listening) return
            win.listening = ""
            const t = Object.assign({}, track)
            if (!t.live) t.start = Videos.position(key)
            Music.play([t])
            win.openMusicNow()
        }
        function onSoundFailed(key, message) {
            if (key !== win.listening) return
            win.listening = ""
            toast.show(message)
        }
        // Play pressed on the phone page: here, now (what plays stops first).
        function onPlayRequested(video) {
            win.lastActivity = Date.now()
            Power.activity()
            if (screensaver.active) screensaver.stop()
            if (player.showing) {
                win.pendingPlay = { video: video }
                player.stop()
            } else {
                win.playVideo(video, false)
            }
        }
    }

    // What plays, small in the corner while browsing.
    Rectangle {
        id: miniBar
        readonly property var page: stack.currentItem
        readonly property bool wanted: Music.active && !player.showing && page && page.objectName !== "musicNow"
                                       && page.objectName !== "weather"   // full to the edge
        anchors { right: parent.right; bottom: parent.bottom; margins: 40 * Theme.s }
        width: 500 * Theme.s
        height: 100 * Theme.s
        radius: 22 * Theme.s
        color: "#f2202329"
        z: 40
        opacity: wanted ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        MusicCover {
            id: miniCover
            x: 12 * Theme.s
            anchors.verticalCenter: parent.verticalCenter
            width: 76 * Theme.s; height: width; radius: 12 * Theme.s
            pixels: 160
            item: miniBar.visible ? Music.track : null
        }
        Column {
            anchors { left: miniCover.right; leftMargin: 20 * Theme.s; right: miniIcon.left; rightMargin: 16 * Theme.s; verticalCenter: parent.verticalCenter }
            Text {
                width: parent.width
                text: Music.track.title || ""
                textFormat: Text.PlainText
                color: Theme.text; elide: Text.ElideRight
                font.pixelSize: 26 * Theme.s; font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                text: Music.track.artist || ""
                textFormat: Text.PlainText
                color: Theme.textDim; elide: Text.ElideRight
                font.pixelSize: 21 * Theme.s
            }
        }
        MusicIcon {
            id: miniIcon
            anchors { right: parent.right; rightMargin: 24 * Theme.s; verticalCenter: parent.verticalCenter }
            width: Math.round(30 * Theme.s); height: width
            kind: Music.paused ? "pause" : "note"
            color: Theme.accent
        }
        Rectangle {
            anchors { left: miniCover.right; leftMargin: 20 * Theme.s; bottom: parent.bottom; bottomMargin: 9 * Theme.s }
            width: (parent.width - miniCover.width - 56 * Theme.s) * (Music.duration > 0 ? Math.min(1, Music.position / Music.duration) : 0)
            height: 3 * Theme.s
            color: Theme.accent
        }
    }

    PlayerView {
        onWatched: (item, reachedEnd) => {
            const home = stack.find(page => page.objectName === "home")
            if (home) home.follow(item, reachedEnd)
        }
        id: player
        onFailed: message => toast.show(message)
        onVoiceNote: text => toast.show(text)
        onVideoPosition: (video, position, duration) => Videos.savePosition(video, position, duration)
        objectName: "player"
        anchors.fill: parent
        onClosed: goHome => {
            if (win.pendingPlay) {
                const next = win.pendingPlay
                win.pendingPlay = null
                if (next.app) { win.openFromPhone(next.app); return }
                if (next.found) { win.openFromPhoneSearch(next.found); return }
                if (next.voice) {
                    if (next.voice.show) win.doVoice("show", next.voice.show, "", 0)
                    else if (next.voice.answer) win.followAnswer(next.voice.app, next.voice.answer)
                    else win.doVoice("search", next.voice.search, "", 0)
                    return
                }
                if (next.video) win.playVideo(next.video, false)
                else win.play(next.item, next.fromStart)
                return
            }
            Power.playbackEnded()   // "sleep at the end of this": now
            if (goHome) win.goHome()
            if (stack.currentItem) stack.currentItem.forceActiveFocus()
        }
    }

    ServerPicker {
        id: serverPicker
        anchors.fill: parent
        z: 50
        onClosed: win.restoreFocus()
        // "" = which kind (Add a server); a server found on the network: its sign-in.
        onAddRequested: (kind, address) => {
            if (kind === "plex") stack.push(plexPage)
            else if (kind === "jellyfin") stack.push(loginPage, { presetServer: address })
            else stack.push(addServerPage)
        }
    }

    AddAppSheet {
        id: addSheet
        anchors.fill: parent
        z: 50
        onClosed: win.restoreFocus()
        onAdded: app => Shelf.setOn(app.key, true)       // Store.added says so
        onAllowed: app => { if (Shelf.allow(app.key)) toast.show(qsTr("%1 is being updated").arg(app.name)) }
        onRemoveRequested: app => win.eraseAction(app.key, app.name).run()
    }
    ActionMenu {
        id: actionMenu
        anchors.fill: parent
        z: 50
        onClosed: win.restoreFocus()
    }

    Screensaver {
        id: screensaver
        objectName: "saver"
        anchors.fill: parent
        z: 200
        onStopped: {
            win.userActivity()
            win.restoreFocus()
        }
    }

    // The screensaver may start while browsing, or with a video paused, but
    // never while something plays. Time spent watching doesn't count as idle.
    Timer {
        interval: 1000
        repeat: true
        running: win.screensaverSeconds > 0
        onTriggered: {
            // Not over the sign-in page: its Quick Connect code must stay readable.
            const eligible = !screensaver.active && (!player.showing || player.paused)
                             && Installer.state !== "working"   // installing: the progress stays in view
                             && !Games.running
                             && !(stack.currentItem && stack.currentItem.objectName === "login")
            if (!eligible) win.lastActivity = Date.now()
            else if (Date.now() - win.lastActivity > win.screensaverSeconds * 1000) screensaver.start()
        }
    }

    VoicePill { id: voicePill; z: 210 }
    VolumeBadge { z: 212 }

    // Short messages from apps, over whatever is on (not over the screensaver).
    NoteBanner { id: noteBanner }
    Connections {
        target: Videos
        function onNote(app, note) { if (!screensaver.active) noteBanner.show(note) }
    }

    // Small, unobtrusive error toast.
    Rectangle {
        id: toast
        function show(msg) { label.text = msg; opacity = 1; hideTimer.restart() }
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: (voicePill.visible ? 90 * Theme.s + voicePill.height : 0) + 60 * Theme.s }
        width: label.implicitWidth + 64 * Theme.s
        height: label.implicitHeight + 32 * Theme.s
        radius: height / 2
        color: "#e6202329"
        opacity: 0
        z: 211
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        Text { id: label; anchors.centerIn: parent; color: Theme.text; font.pixelSize: 24 * Theme.s }
        Timer { id: hideTimer; interval: 4000; onTriggered: toast.opacity = 0 }
    }

    // The start-up animation, over everything until it's done (Intro.qml).
    Loader {
        id: intro
        anchors.fill: parent
        z: 1000
        active: Box.introEnabled()
        sourceComponent: Intro {
            // reely's first page takes the focus as it opens: the intro keeps
            // it, so a key skips the intro instead of acting behind it.
            onActiveFocusChanged: if (!activeFocus && !finishing) Qt.callLater(forceActiveFocus)
            onDone: {
                intro.active = false
                win.lastActivity = Date.now()
                if (stack.currentItem)
                    stack.currentItem.forceActiveFocus()
            }
        }
    }
}
