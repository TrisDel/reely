import QtQuick
import Reely

// Full-screen playback. mpv draws the video; we draw a minimal OSD that
// appears on any key press and fades away on its own.
//
// Remote:  Play/Pause or Select  pause / resume
//          Left / Right          back 10 s / forward 30 s; hold to scrub
//          Down / hold Select    audio & subtitle panel (Up: straight to subtitles)
//          Back                  stop
//          hold Back (Home)      stop and go to the home screen
//          hold Play/Pause       stop
FocusScope {
    id: root

    property var item: null
    property bool highlight: false      // playing a YouTube highlight: no Jellyfin session
    property string highlightTitle: ""
    property string highlightUrl: ""   // the one asked for; any other answer is stale
    property string highlightThumb: ""
    property bool loading: false
    property bool startFromBeginning: false
    property string method: ""         // "DirectPlay" or "Transcode"
    property bool opened: false        // mpv opened the stream
    property bool retried: false       // already fell back to a transcode
    readonly property bool showing: mpv.active || loading
    readonly property bool paused: mpv.paused

    signal closed(bool goHome)
    // A film or episode from the library has stopped: to the end or not.
    signal watched(var item, bool reachedEnd)
    signal failed(string message)          // it never opened
    // A video app's video: how far it got (every 15 s, and when it stops).
    property var video: null
    property real videoLength: 0
    signal videoPosition(var video, real position, real duration)
    property bool goHomeAfter: false

    visible: showing
    enabled: showing

    function playItem(it, fromStart) {
        item = it
        loading = true
        goHomeAfter = false
        startFromBeginning = fromStart
        method = ""
        opened = false
        retried = false
        osd.flash()
        forceActiveFocus()
        // First ask the server about external subtitle files; playback starts
        // in onPlaybackReady (a single quick request).
        Library.preparePlayback(it.itemId)
    }

    // Highlights: resolve the watch page to stream URLs, then play. No
    // Jellyfin session, so no playback reports and no resume point.
    function playHighlight(entry, asVideo) {
        item = null
        highlight = true
        highlightTitle = entry.title
        highlightThumb = entry.thumbUrl || ""
        highlightUrl = entry.watchUrl
        streamsPage = ""
        part = { from: 0, to: 0 }
        video = asVideo || null
        videoLength = 0
        // Not a film: track choices made now mustn't land on the last film's
        // memory, and its remembered tracks don't apply here.
        mpv.memoryKey = ""
        loading = true
        goHomeAfter = false
        opened = false
        retried = false
        mpv.mpvFailed = false
        method = ""
        osd.flash()
        forceActiveFocus()
        findStreams(false)
    }
    // Some video apps find their streams themselves; the rest is yt-dlp's.
    function findStreams(simple) {
        if (!(video && Videos.resolve(video, simple))) Highlights.resolve(highlightUrl, simple)
    }

    // A video of your own, from Moments: straight from Immich, with its sign-in.
    function playMoment(url, headers, title) {
        item = null
        video = null
        highlight = true
        highlightTitle = title
        highlightThumb = ""
        highlightUrl = url
        streamsPage = ""
        part = { from: 0, to: 0 }
        mpv.memoryKey = ""
        loading = true
        goHomeAfter = false
        opened = false
        retried = false
        mpv.mpvFailed = false
        method = "Moments"
        osd.flash()
        forceActiveFocus()
        mpv.play(url, headers, 0, [], "", 0, 0, 0)
    }

    // A video app's video: the same way, from where it was left.
    function playVideo(v, startAt) {
        startVideoAt = startAt
        playHighlight(v, v)
    }
    property int startVideoAt: 0
    // Only a part of it plays (a chapter), and the page its streams come from
    // when an app from the store plays something on YouTube.
    property var part: ({ from: 0, to: 0 })
    property string streamsPage: ""

    // Back pressed before the video even opened.
    // Stop whatever plays (its position is reported as usual); closed() follows.
    function setPaused(on) { mpv.setPaused(on) }
    function seek(seconds) { mpv.seek(seconds) }
    function showInfo() { osd.flash() }
    // By voice. On: the ones chosen before, else the first ones that fit your
    // language, else the first.
    function setSubtitles(on) {
        const all = mpv.subtitleTracks
        if (!on) { mpv.pickSubtitleTrack(0); return }
        if (all.length === 0) { root.voiceNote(qsTr("There are no subtitles for this.")); return }
        if (all.some(t => t.selected)) return
        const mine = (mpv.preferences.subtitleLanguage || mpv.preferences.subLanguage || "").slice(0, 2)
        const fits = mine ? all.find(t => (t.lang || "").slice(0, 2) === mine) : null
        mpv.pickSubtitleTrack((fits || all[0]).id)
    }
    signal voiceNote(string text)
    function audioOptionsChanged() { mpv.audioOptionsChanged() }
    function stop() {
        if (mpv.active) mpv.stop()
        else if (loading || highlight) cancel()
    }

    function cancel() {
        if (highlight)
            Highlights.cancelResolve()
        loading = false
        item = null
        highlight = false
        highlightTitle = ""
        highlightUrl = ""
        mpv.stop()
        Display.restore()
        closed(goHomeAfter)
    }

    Connections {
        target: Library
        function onPlaybackReady(itemId, info) {
            if (!root.loading || !root.item || root.item.itemId !== itemId) return
            root.method = info.method
            // Tracks picked earlier for this film / this series come back.
            mpv.memoryKey = root.item.type === "Episode" && root.item.seriesId
                    ? "series:" + root.item.seriesId : "item:" + root.item.itemId
            mpv.play(info.url, Library.authHeader(),
                     root.startFromBeginning ? 0 : (root.item.resumeSeconds || 0), info.externalSubtitles)
        }
    }

    Connections { target: Highlights; function onStreamResolved(u, s) { root.streamsFound(u, s) } function onStreamResolveFailed(u, m) { root.streamsFailed(u, m) } }
    Connections { target: Videos; function onStreamResolved(u, s) { root.streamsFound(u, s) } function onStreamResolveFailed(u, m) { root.streamsFailed(u, m) } }
    function streamsFound(watchUrl, streams) {
        if (!root.highlight || !root.loading || (watchUrl !== root.highlightUrl && watchUrl !== root.streamsPage)) return
        if (streams.to || streams.from) root.part = { from: streams.from, to: streams.to }
        if (streams.page) {                // it's on YouTube: that's yt-dlp's
            root.streamsPage = streams.page
            Highlights.resolve(streams.page, root.retried)
            return
        }
        root.method = root.video ? Videos.appName(root.video.app) : "YouTube"
        // Only YouTube's own headers (a client's User-Agent): never the
        // Jellyfin token, which play() would otherwise keep from the last film.
        mpv.play(streams.url, streams.headers || "", root.video ? root.startVideoAt : 0, [], streams.audioUrl || "",
                 streams.bitrate || 0, root.part.from, root.part.to)
    }
    function streamsFailed(watchUrl, message) {
        if (!root.highlight || !root.loading || (watchUrl !== root.highlightUrl && watchUrl !== root.streamsPage)) return
        console.warn("reely: resolve failed:", message)
        root.highlight = false
        root.highlightTitle = ""
        root.highlightUrl = ""
        root.loading = false
        root.closed(root.goHomeAfter)
    }

    Rectangle { anchors.fill: parent; color: "black" }

    MpvPlayer {
        id: mpv
        anchors.fill: parent
        // Language choices from the Jellyfin profile pick audio and subtitles.
        preferences: Library.playbackPreferences
        // With frame rate matching, files open paused: the TV switches to
        // the video's rate first (a moment of black), then playback starts.
        startPaused: Display.available
        // Shown on the phone remote.
        title: root.highlight ? root.highlightTitle
             : root.item ? [root.item.name, root.item.subtitle].filter(s => s).join(" · ") : ""
        artwork: root.highlight ? root.highlightThumb
               : root.item ? (root.item.posterUrl || root.item.thumbUrl || "") : ""
        itemId: !root.highlight && root.item ? root.item.itemId : ""
        webPage: !root.highlight ? ""
               : root.streamsPage ? root.streamsPage + (root.part.from > 0 ? "&t=" + Math.floor(root.part.from) + "s" : "")
               : root.highlightUrl.startsWith("https://www.youtube.com/") ? root.highlightUrl : ""

        onStarted: {
            root.loading = false
            root.opened = true
            if (!root.highlight)
                Library.reportStart(root.item.itemId, position)
            if (startPaused) {
                const wait = Display.matchFrameRate(mpv.frameRate())
                if (wait > 0) { settle.interval = wait; settle.restart() }
                else mpv.setPaused(false)
            }
        }
        onEnded: (lastPosition, reachedEnd) => {
            if (root.highlight) {
                // YouTube refused the stream (403...): ask once more for a
                // plain single stream before giving up.
                if (!root.opened && !root.retried && mpv.mpvFailed && !root.goHomeAfter) {
                    root.retried = true
                    mpv.mpvFailed = false
                    console.warn("reely: the highlight's stream didn't open; trying a simpler format")
                    root.findStreams(true)
                    return
                }
                if (!root.opened)
                    root.failed(qsTr("%1 couldn't be opened. Try again, or choose something else.").arg(root.highlightTitle || qsTr("This video")))
                if (root.video && root.opened)
                    root.videoPosition(root.video, reachedEnd ? root.videoLength : lastPosition, root.videoLength)
                root.video = null
                // Not loading any more, or the player stays over everything.
                root.loading = false
                root.highlight = false
                root.highlightTitle = ""
                root.highlightUrl = ""
                Display.restore()
                root.closed(root.goHomeAfter)
                return
            }
            if (!root.item) return // cancelled before it opened; already closed
            // The original file couldn't even be opened: ask the server to
            // transcode it instead, once.
            if (!root.opened && !root.retried && root.method === "DirectPlay" && !root.goHomeAfter
                    && mpv.mpvFailed) {
                root.retried = true
                mpv.mpvFailed = false
                console.warn("reely: direct play failed, asking the server to transcode")
                Library.preparePlayback(root.item.itemId, true)
                return
            }
            root.loading = false
            // At the natural end, report the full runtime so Jellyfin marks it watched.
            const pos = reachedEnd && root.item.runtimeSeconds > 0 ? root.item.runtimeSeconds : lastPosition
            Library.reportStopped(root.item.itemId, pos)
            if (root.opened)
                root.watched(root.item, reachedEnd)
            root.item = null
            Display.restore()
            root.closed(root.goHomeAfter)
        }
        onDurationChanged: if (duration > 0) root.videoLength = duration   // 0 again once it's over
        property bool mpvFailed: false
        onErrorOccurred: message => { mpvFailed = true; console.warn("mpv:", message) }
    }

    // The video surface keeps the last video's final frame: covered until the
    // new video's first picture is drawn (black + spinner until then). A
    // cover, not hiding the video: it must keep drawing to get there.
    Rectangle { anchors.fill: mpv; color: "black"; visible: !mpv.hasFrame }

    // The TV is switching to the video's refresh rate: start when it's back.
    Timer { id: settle; onTriggered: if (mpv.active) mpv.setPaused(false) }

    Timer {
        interval: 10000
        repeat: true
        running: mpv.active && root.item && !root.highlight
        onTriggered: Library.reportProgress(root.item.itemId, mpv.position, mpv.paused)
    }

    Timer {
        interval: 15000
        repeat: true
        running: mpv.active && root.opened && root.video !== null
        onTriggered: root.videoPosition(root.video, mpv.position, root.videoLength)
    }

    // Spinner while opening or buffering.
    Item {
        anchors.centerIn: parent
        width: 72 * Theme.s; height: width
        visible: root.loading || mpv.buffering
        Repeater {
            model: 8
            Rectangle {
                required property int index
                x: parent.width / 2 - width / 2
                width: 8 * Theme.s; height: 22 * Theme.s; radius: width / 2
                color: Theme.text
                opacity: 0.2 + 0.8 * ((index + spin.step) % 8) / 8
                transform: Rotation { origin.x: 4 * Theme.s; origin.y: 36 * Theme.s; angle: index * 45 }
            }
        }
        Timer { id: spin; property int step: 0; interval: 90; repeat: true; running: parent.visible; onTriggered: step = (step + 1) % 8 }
    }

    // On-screen display.
    Item {
        id: osd
        anchors.fill: parent
        opacity: 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }

        function flash() { opacity = 1; hideTimer.restart() }
        Timer { id: hideTimer; interval: 4000; onTriggered: if (!mpv.paused && !tracks.isOpen) osd.opacity = 0 }
        Connections { target: mpv; function onPausedChanged() { if (mpv.paused) osd.opacity = 1; else hideTimer.restart() } }

        Rectangle {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: parent.height * 0.35
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: "#d9000000" }
            }
        }

        Column {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom
                      leftMargin: Theme.margin; rightMargin: Theme.margin; bottomMargin: 80 * Theme.s }
            spacing: 18 * Theme.s

            Text {
                text: root.item ? root.item.name : root.highlightTitle
                color: Theme.text
                font.pixelSize: 40 * Theme.s
                font.weight: Font.Bold
            }
            Text {
                // Note when the server is converting the file, so stutter or
                // softer picture has an explanation.
                text: [root.item ? root.item.subtitle : root.video ? root.video.channel : "",
                       root.method === "Transcode" ? qsTr("Converted by server") : ""].filter(s => s).join("   ·   ")
                visible: text.length > 0
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
            }

            Item {
                width: parent.width
                height: 40 * Theme.s
                Rectangle {
                    id: track
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 6 * Theme.s
                    radius: height / 2
                    color: "#4dffffff"
                    Rectangle {
                        width: mpv.duration > 0 ? parent.width * Math.min(1, mpv.position / mpv.duration) : 0
                        height: parent.height
                        radius: parent.radius
                        color: Theme.text
                    }
                }
            }

            Item {
                width: parent.width
                height: elapsed.height
                Text { id: elapsed; text: Theme.fmtTime(mpv.position); color: Theme.textDim; font.pixelSize: 24 * Theme.s }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: mpv.paused ? "❚❚" : ""
                    color: Theme.text
                    font.pixelSize: 24 * Theme.s
                }
                Text {
                    anchors.right: parent.right
                    text: "−" + Theme.fmtTime(mpv.duration - mpv.position)
                    color: Theme.textDim
                    font.pixelSize: 24 * Theme.s
                }
            }
        }
    }

    TrackPanel {
        id: tracks
        anchors.fill: parent
        player: mpv
        onClosed: {
            root.forceActiveFocus()
            osd.flash()
        }
    }

    Keys.onPressed: event => {
        const k = event.key
        if (root.loading && !mpv.active && (Theme.isBack(k) || Theme.isStop(k) || Theme.isHome(k))) {
            if (Theme.isHome(k)) root.goHomeAfter = true
            root.cancel()
            event.accepted = true
            return
        }
        if (Theme.isPlayPause(k) || Theme.isSelect(k)) mpv.togglePause()
        // Holding an arrow scrubs: each key repeat (~25 per second) moves 15 s.
        else if (k === Qt.Key_Left) mpv.seek(event.isAutoRepeat ? -15 : -10)
        else if (k === Qt.Key_Right) mpv.seek(event.isAutoRepeat ? 15 : 30)
        else if ((k === Qt.Key_Up || k === Qt.Key_Down || Theme.isMenu(k)) && !event.isAutoRepeat) {
            // The panel replaces the OSD rather than drawing over it.
            osd.opacity = 0
            tracks.open(k === Qt.Key_Up ? "subtitles" : "audio")
            event.accepted = true
            return
        }
        else if (Theme.isBack(k) || Theme.isStop(k)) mpv.stop()
        else if (Theme.isHome(k)) { root.goHomeAfter = true; mpv.stop() }
        else return
        osd.flash()
        event.accepted = true
    }
}
