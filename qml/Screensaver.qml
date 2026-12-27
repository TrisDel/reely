import QtQuick
import QtQuick.Effects
import Reely
import "segments.js" as Segments

// Shown after a while without remote input; any button wakes it, and that
// press does nothing else.
//
// Two modes:
//  * Videos: clips kept on the box (ScreensaverClips: Apple TV aerials from the
//    web page, or your own uploads) and, if the server (Plex or Jellyfin)
//    has a library, collection or playlist named "Screensaver", its clips
//    too, all shuffled together and played silently, round after round.
//    Long videos play a few minutes at a time from a random scene.
//  * Backdrops: otherwise, artwork from your library drifts slowly in
//    changing directions, with the title's logo fading in and out.
// The time sits quietly in the corner in both.
FocusScope {
    id: root

    property bool active: false
    property var photos: null      // ItemListModel: random items with backdrops
    property var videos: null      // ItemListModel: clips from "Screensaver"
    property var localClips: []    // clips on the box: [{url, name, seconds, onBox}]
    property bool videosFailed: false // every clip failed to play: show backdrops
    readonly property bool serverVideos: videos !== null && !videos.loading && videos.count > 0
    // Music plays: its cover and the equalizer instead.
    readonly property bool musicMode: Music.playing
    readonly property bool videoMode: (localClips.length > 0 || serverVideos) && !videosFailed && !musicMode
    // Known whether there are videos (or the server took too long to say):
    // until then only black and the clock, so no backdrop flashes first.
    property bool videosTimedOut: false
    readonly property bool decided: localClips.length > 0 || (videos !== null && !videos.loading) || videosTimedOut
    // Shuffled play orders, used up one by one and reshuffled each round.
    property var videoOrder: []
    property var photoOrder: []
    property int lastVideo: -1
    property int lastPhoto: -1
    function take(model, isVideo) {
        let order = isVideo ? videoOrder : photoOrder
        if (order.length === 0)
            order = Segments.shuffle(model.count, isVideo ? lastVideo : lastPhoto, Math.random)
        const i = order.shift()
        if (isVideo) { videoOrder = order; lastVideo = i } else { photoOrder = order; lastPhoto = i }
        return model.get(Math.min(i, model.count - 1))
    }
    // All the clips as one list: the box's first, then the server's (once
    // it has answered; the next round's shuffle takes them in).
    function poolCount() { return localClips.length + (serverVideos ? videos.count : 0) }
    function poolAt(i) { return i < localClips.length ? localClips[i] : videos.get(i - localClips.length) }
    readonly property var pool: ({ get: i => poolAt(i), get count() { return poolCount() } })

    signal stopped()

    function start() {
        if (active) return
        // Fresh random selections each time. Without a Jellyfin session there
        // is no server content: skip the requests and go black+clock straight
        // away (videosTimedOut = decided).
        photos = Library.loggedIn ? Library.screensaverItems() : null
        videos = Library.loggedIn ? Library.screensaverVideos() : null
        localClips = ScreensaverClips.clips()
        videosFailed = false
        videosTimedOut = !Library.loggedIn
        // Your own photos from Moments, when chosen: those and nothing else.
        if (Moments.onScreensaver) {
            const own = Moments.screensaverItems()
            if (own.length > 0) {
                photos = { count: own.length, loading: false, get: i => own[i] }
                videos = null
                localClips = []
                videosTimedOut = true
            }
        }
        decideTimer.restart()
        a.shown = false // nothing left over from last time
        b.shown = false
        videoOrder = []; photoOrder = []; lastVideo = -1; lastPhoto = -1
        active = true
        forceActiveFocus()
    }

    Timer { id: decideTimer; interval: 5000; onTriggered: root.videosTimedOut = true }

    function stop() {
        if (!active) return
        active = false
        stopped() // Main gives focus back to whatever is in charge now
    }

    // Visible as soon as it's active, not once the fade-in has started:
    // an invisible item can't take keyboard focus.
    visible: active || opacity > 0
    enabled: active
    opacity: active ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: 1200; easing.type: Easing.InOutQuad } }

    Keys.onPressed: event => { stop(); event.accepted = true }
    Keys.onReleased: event => { event.accepted = true }

    Rectangle { anchors.fill: parent; color: "black" }

    // ---- Backdrops ---------------------------------------------------------

    // One slide: the image slightly enlarged inside a clipped frame, panning
    // from one side to the other over its time on screen.
    component Slide: Item {
        id: slide
        property var entry: null      // item from the model
        property bool shown: false
        anchors.fill: parent
        clip: true
        opacity: shown && img.status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 2500; easing.type: Easing.InOutQuad } }

        Image {
            id: img
            width: parent.width * 1.16
            height: parent.height * 1.16
            source: slide.entry ? slide.entry.backdropUrl : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: 2560
        }

        // Pans: left→right, right→left, up, down, or a slow push-in.
        function begin() {
            const dx = width * 0.16, dy = height * 0.16
            const moves = [
                [0, -dy / 2, -dx, -dy / 2], [-dx, -dy / 2, 0, -dy / 2],
                [-dx / 2, 0, -dx / 2, -dy], [-dx / 2, -dy, -dx / 2, 0],
                [-dx / 2, -dy / 2, -dx / 2, -dy / 2],
            ]
            const m = moves[Math.floor(Math.random() * moves.length)]
            img.x = m[0]; img.y = m[1]
            panX.to = m[2]; panY.to = m[3]
            pan.restart()
        }
        ParallelAnimation {
            id: pan
            NumberAnimation { id: panX; target: img; property: "x"; duration: 22000; easing.type: Easing.InOutSine }
            NumberAnimation { id: panY; target: img; property: "y"; duration: 22000; easing.type: Easing.InOutSine }
        }
        onShownChanged: if (shown) begin()
    }

    // Hidden in video mode, so the fades between segments go to black.
    Slide { id: a; visible: !root.videoMode }
    Slide { id: b; visible: !root.videoMode }
    property Item front: a

    function showNext() {
        if (!photos || photos.count === 0) return
        const entry = take(photos, false)
        const back = front === a ? b : a
        back.entry = entry
        back.shown = true
        front.shown = false
        front = back
        title.show(entry)
    }

    Timer {
        interval: 18000
        repeat: true
        triggeredOnStart: true
        running: root.active && root.decided && !root.videoMode && !root.musicMode
                 && root.photos !== null && root.photos.count > 0
        onTriggered: root.showNext()
    }

    // Logo (or name) of what's on screen: fades in after the image settles,
    // and out well before the next one.
    Item {
        id: title
        visible: !root.videoMode
        x: Theme.margin
        anchors { bottom: parent.bottom; bottomMargin: Theme.margin * 0.8 }
        width: parent.width * 0.4
        height: 130 * Theme.s
        opacity: 0
        property var entry: null
        function show(e) { fadeIn.stop(); opacity = 0; entry = e; fadeIn.restart() }
        SequentialAnimation {
            id: fadeIn
            PauseAnimation { duration: 2500 }
            NumberAnimation { target: title; property: "opacity"; to: 0.9; duration: 1500 }
            PauseAnimation { duration: 9000 }
            NumberAnimation { target: title; property: "opacity"; to: 0; duration: 2000 }
        }
        Image {
            id: logo
            anchors { left: parent.left; bottom: parent.bottom }
            height: parent.height
            width: Math.min(parent.width, implicitWidth)
            fillMode: Image.PreserveAspectFit
            horizontalAlignment: Image.AlignLeft
            verticalAlignment: Image.AlignBottom
            source: title.entry ? (title.entry.logoUrl || "") : ""
            asynchronous: true
        }
        Text {
            anchors { left: parent.left; bottom: parent.bottom }
            visible: logo.status !== Image.Ready
            text: title.entry ? title.entry.name : ""
            color: Theme.text
            font.pixelSize: 44 * Theme.s
            font.weight: Font.DemiBold
        }
    }

    // ---- Videos ------------------------------------------------------------

    // Each clip plays as a "virtual segment" of about three minutes (see
    // segments.js): a long compilation starts at a random scene each time,
    // fading to black between segments. Clips go through PlaybackInfo like
    // any film, so one the TV can't decode is converted by the server.
    Loader {
        id: videoLoader
        anchors.fill: parent
        active: root.active && root.videoMode
        sourceComponent: MpvPlayer {
            id: clip
            muted: true
            opacity: 0
            Behavior on opacity { NumberAnimation { duration: clip.fadeMs; easing.type: Easing.InOutQuad } }

            readonly property int fadeMs: 1500
            property var entry: null     // the clip being prepared / played
            property var info: null      // its PlaybackInfo result
            property real endAt: 0       // segment end in seconds; 0 = end of file
            property bool leaving: false // fading out towards the next segment
            property bool playing: false // the current segment has started
            property int failures: 0     // in a row; all failing -> backdrops
            property bool planned: true  // false: a clip on the box whose length isn't known yet

            function next() {
                finishTranscode()
                if (!root.active || root.poolCount() === 0) return
                entry = root.take(root.pool, true)
                leaving = false
                playing = false
                opacity = 0
                watchdog.restart()
                if (entry.onBox) {
                    // On the box: straight to the file. Its length is known
                    // for the ready-made set; for your own videos the plan
                    // waits until the file is open (planNow).
                    info = { method: "DirectPlay" }
                    planned = entry.seconds > 0
                    const p = Segments.plan(entry.seconds, [], Math.random)
                    endAt = p.end
                    console.info("reely: screensaver clip", entry.name, "(on the box) from", p.start, "to", p.end || "end")
                    clip.play(entry.url, "", p.start, [])
                } else {
                    planned = true
                    Library.prepareScreensaverClip(entry.itemId)
                }
            }
            // A long video of your own: a random few minutes of it, like
            // the server's; the jump happens before the fade-in.
            function planNow() {
                if (planned) return
                planned = true
                if (duration > Segments.SHORT) {
                    const p = Segments.plan(duration, [], Math.random)
                    endAt = p.end
                    if (p.start > 0) seekTo(p.start)
                }
                if (playing) opacity = 1
            }
            onDurationChanged: if (!planned && duration > 0) planNow()
            Timer { id: planTimer; interval: 1200; onTriggered: clip.planNow() }
            function finishTranscode() {
                if (info && info.method === "Transcode" && info.playSessionId)
                    Library.stopTranscode(info.playSessionId)
                info = null
            }
            function failed(why) {
                console.warn("reely: screensaver clip failed:", why)
                failures++
                if (failures >= Math.min(3, root.poolCount())) {
                    root.videosFailed = true // the Loader goes; backdrops take over
                    return
                }
                next()
            }
            function leave() {
                if (leaving) return
                leaving = true
                opacity = 0
                leaveTimer.restart()
            }

            Connections {
                target: Library
                function onScreensaverClipReady(itemId, i) {
                    if (!clip.entry || itemId !== clip.entry.itemId || clip.info) return
                    clip.info = i
                    const p = Segments.plan(clip.entry.runtimeSeconds, clip.entry.chapters || [], Math.random)
                    clip.endAt = p.end
                    console.info("reely: screensaver clip", clip.entry.name, i.method,
                                 "from", p.start, "to", p.end || "end")
                    clip.play(i.url, Library.authHeader(), p.start, [])
                }
            }

            // Fade out just before the segment (or the file) ends.
            onPositionChanged: {
                if (playing) watchdog.restart()
                const until = endAt > 0 ? endAt : duration
                if (!leaving && until > 0 && position >= until - fadeMs / 1000)
                    leave()
            }
            onStarted: {
                playing = true; failures = 0; watchdog.restart()
                if (planned) opacity = 1
                else planTimer.restart() // the length should be known by now; if not, play it as it is
            }
            // Ends we caused (stopping for the next segment, or a file that
            // reaches its end while we already fade out) are ignored.
            onEnded: (lastPosition, reachedEnd) => {
                if (reachedEnd && playing && !leaving && root.active) next()
            }
            onErrorOccurred: message => failed(message)

            Timer { id: leaveTimer; interval: clip.fadeMs; onTriggered: clip.next() }
            // No picture, or a picture that stopped moving, for this long: skip.
            Timer {
                id: watchdog
                interval: 25000
                onTriggered: clip.failed(clip.playing ? "stalled" : "no picture after 25 s")
            }

            Component.onCompleted: next()
            Component.onDestruction: { finishTranscode(); stop() }
        }
    }

    // ---- Always: readability and the time ------------------------------------

    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: parent.height * 0.35
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 1.0; color: "#80000000" }
        }
    }

    // Where this was filmed, when it's known (Apple's videos on the box): at the
    // start, and again when the camera gets somewhere else. Not all the time.
    Item {
        id: place
        readonly property Item clip: videoLoader.item
        readonly property var places: clip && clip.entry && clip.entry.places ? clip.entry.places : []
        readonly property string now: {
            if (!root.videoMode || !clip || !clip.playing || clip.leaving) return ""
            let at = ""
            for (const p of places) if (p[0] <= clip.position + 0.5) at = p[1]
            return at
        }
        property string text: ""
        onNowChanged: {
            placeShow.stop()
            if (now !== "") placeShow.restart()
            else opacity = 0
        }
        Behavior on opacity { enabled: !placeShow.running; NumberAnimation { duration: 1200 } }
        x: Theme.margin * 0.8
        anchors { bottom: parent.bottom; bottomMargin: Theme.margin * 0.7 }
        width: parent.width * 0.7
        height: placeText.height
        opacity: 0
        visible: opacity > 0
        SequentialAnimation {
            id: placeShow
            NumberAnimation { target: place; property: "opacity"; to: 0; duration: 600 }
            ScriptAction { script: place.text = place.now }
            PauseAnimation { duration: 1800 }
            NumberAnimation { target: place; property: "opacity"; to: 0.92; duration: 1500; easing.type: Easing.InOutQuad }
            PauseAnimation { duration: 12000 }
            NumberAnimation { target: place; property: "opacity"; to: 0; duration: 2000; easing.type: Easing.InOutQuad }
        }
        // A pin on a map: a ring with a point under it.
        Item {
            id: pin
            width: 28 * Theme.s; height: 40 * Theme.s
            y: 8 * Theme.s
            Rectangle { x: 6 * Theme.s; y: 12 * Theme.s; width: 16 * Theme.s; height: width; rotation: 45; color: Theme.text }
            Rectangle { width: 28 * Theme.s; height: width; y: -2 * Theme.s; radius: width / 2; color: Theme.text }
            Rectangle { x: 9 * Theme.s; y: 7 * Theme.s; width: 10 * Theme.s; height: width; radius: width / 2; color: "#1a1c22" }
        }
        Text {
            id: placeText
            anchors { left: pin.right; leftMargin: 18 * Theme.s; right: parent.right }
            text: place.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            color: Theme.text
            style: Text.Outline
            styleColor: "#40000000"
            font.pixelSize: 40 * Theme.s
            font.weight: Font.DemiBold
        }
    }

    // ---- Music ---------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: root.musicMode ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 1200 } }
        Item {
            id: drift       // never long in one place (kind to OLED screens)
            width: parent.width; height: parent.height
            property int step: 0
            x: [0, 70, 20, -50][step] * Theme.s
            y: [0, -50, 60, 20][step] * Theme.s
            Behavior on x { NumberAnimation { duration: 20000; easing.type: Easing.InOutSine } }
            Behavior on y { NumberAnimation { duration: 20000; easing.type: Easing.InOutSine } }
            Timer { interval: 25000; repeat: true; running: root.active && root.musicMode; onTriggered: drift.step = (drift.step + 1) % 4 }
            MusicCover {
                id: art
                x: 190 * Theme.s
                y: 300 * Theme.s
                width: 480 * Theme.s; height: width
                radius: 18 * Theme.s
                item: root.active && root.musicMode ? Music.track : null
                opacity: 0.85
            }
            Text {
                id: song
                x: art.x + art.width + 80 * Theme.s
                y: art.y + 10 * Theme.s
                width: parent.width - x - 200 * Theme.s
                text: Music.track.title || ""
                textFormat: Text.PlainText
                color: "#dedfe3"
                elide: Text.ElideRight
                font.pixelSize: 48 * Theme.s
                font.weight: Font.DemiBold
            }
            Text {
                anchors { left: song.left; right: song.right; top: song.bottom; topMargin: 6 * Theme.s }
                text: Music.track.artist || ""
                textFormat: Text.PlainText
                color: Theme.textDim
                elide: Text.ElideRight
                font.pixelSize: 32 * Theme.s
            }
            Equalizer {
                x: song.x
                width: song.width
                height: 250 * Theme.s
                y: art.y + art.height - height
                opacity: 0.8
            }
        }
    }

    // The time, top right: large light numerals with a softer colon and the
    // date underneath. A soft shadow keeps it readable on bright images,
    // and it drifts a few pixels every minute so an OLED TV never burns it in.
    Item {
        id: clockBox
        anchors { right: parent.right; top: parent.top; rightMargin: Theme.margin * 0.8; topMargin: Theme.margin * 0.6 }
        width: clockCol.width
        height: clockCol.height
        property real driftX: 0
        property real driftY: 0
        transform: Translate { x: clockBox.driftX; y: clockBox.driftY }
        Behavior on driftX { NumberAnimation { duration: 4000; easing.type: Easing.InOutSine } }
        Behavior on driftY { NumberAnimation { duration: 4000; easing.type: Easing.InOutSine } }

        Column {
            id: clockCol
            spacing: 2 * Theme.s
            visible: false // drawn with its shadow below
            Text {
                id: time
                anchors.right: parent.right
                textFormat: Text.StyledText
                color: Theme.text
                font.pixelSize: 112 * Theme.s
                font.weight: Font.Light
                font.letterSpacing: -2 * Theme.s
            }
            Text {
                id: date
                anchors.right: parent.right
                anchors.rightMargin: 6 * Theme.s
                color: Theme.text
                opacity: 0.7
                font.pixelSize: 24 * Theme.s
                font.weight: Font.DemiBold
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 3 * Theme.s
            }
        }

        // A soft shadow around the letters keeps them readable on any image.
        MultiEffect {
            anchors.fill: clockCol
            source: clockCol
            autoPaddingEnabled: true
            shadowEnabled: true
            shadowBlur: 1.0
            shadowColor: "#b3000000"
            shadowVerticalOffset: 2 * Theme.s
        }

        function refresh() {
            const now = new Date()
            const hm = Qt.formatTime(now, "HH:mm").split(":")
            time.text = hm[0] + "<font color='#99f2f2f4'>:</font>" + hm[1]
            date.text = now.toLocaleDateString(Qt.locale(), "dddd d MMMM")
        }
        Timer {
            interval: 1000; repeat: true; running: root.active; triggeredOnStart: true
            property int lastMinute: -1
            onTriggered: {
                clockBox.refresh()
                const m = new Date().getMinutes()
                if (m !== lastMinute) {
                    lastMinute = m
                    clockBox.driftX = (Math.random() - 0.5) * 24 * Theme.s
                    clockBox.driftY = (Math.random() - 0.5) * 16 * Theme.s
                }
            }
        }
    }

    // The weather, small under the clock (it moves along with it).
    Timer { interval: 600000; repeat: true; triggeredOnStart: true; running: root.active && Weather.onScreensaver && Shelf.removed.indexOf("weather") < 0; onTriggered: Weather.refresh() }
    Row {
        anchors { right: clockBox.right; rightMargin: 6 * Theme.s; top: clockBox.bottom; topMargin: 14 * Theme.s }
        transform: Translate { x: clockBox.driftX; y: clockBox.driftY }
        visible: root.active && Weather.onScreensaver && Shelf.removed.indexOf("weather") < 0 && Weather.forecast.temp !== undefined
        spacing: 12 * Theme.s
        opacity: 0.85
        WeatherIcon { width: Math.round(56 * Theme.s); height: width; kind: Weather.forecast.icon || "" }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: Weather.forecast.temp !== undefined ? Weather.forecast.temp + "°" : ""
            color: Theme.text
            style: Text.Outline
            styleColor: "#40000000"
            font.pixelSize: 40 * Theme.s
            font.weight: Font.DemiBold
        }
    }
}
