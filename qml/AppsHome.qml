import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Reely

// The app launcher, Apple TV style: wide tiles, six to a row, filling up
// from the left. Focus enlarges the tile and lifts it with a soft shadow
// (the artwork keeps its colors), and the app's name and status appear
// underneath. A tile whose source isn't configured sits there dimmed and
// inert.
FocusScope {
    id: root

    signal openTv()
    signal openGames()
    signal openGamesSetup()
    signal openApps()
    signal openSettings()
    signal openInstall()
    signal openUpdate()
    signal openVideos(string app)  // YouTube, ...
    signal openMusic()
    signal openWeather()
    signal openMoments()
    signal searchRequested(string text)   // everything at once
    signal menuRequested(string key, string name)   // hold OK on a tile

    readonly property bool gamesWorking: Games.setupState === "working"
    readonly property bool gamesNotSetUp: !Games.available && Games.canSetUp && !gamesWorking
    readonly property string gamesStatus: {
        if (gamesWorking)
            return Games.setupStep === "removing" && !Games.available ? qsTr("Removing…")
                 : qsTr("Setting up · %1%").arg(Games.setupPercent)
        if (Games.setupState === "failed") return qsTr("Setting up didn't work · Press OK")
        if (!Games.available)
            return Games.canSetUp ? qsTr("Not set up · Press OK to set up") : qsTr("RetroArch not installed")
        let count = 0
        for (const system of Games.systems) count += system.romCount
        return count > 0 ? Theme.count(count, qsTr("game"), qsTr("games")) : qsTr("No games yet")
    }

    // On the live USB stick: the Install tile, and how far installing is.
    readonly property string installStatus: Installer.state === "working" ? qsTr("Installing · %1%").arg(Installer.percent)
        : Installer.state === "done" ? qsTr("Installed · take the stick out and restart")
        : Installer.state === "failed" ? qsTr("Installing didn't work · Press OK")
        : qsTr("Running from the USB stick · Press OK to install")

    // The Update tile: while there's something new, or updating, or a
    // restart to finish it (never on the stick: installing comes first).
    readonly property bool showUpdate: Updater.supported && !Installer.live
        && (Updater.any || Updater.reboot || Updater.state === "working" || Updater.state === "failed")
    readonly property string updateStatus: Updater.state === "working" ? qsTr("Updating · %1%").arg(Updater.percent)
        : Updater.state === "failed" ? qsTr("Updating didn't work · Press OK")
        : Updater.available ? qsTr("reely %1 is available · Press OK").arg(Updater.available)
        : Updater.others > 0 ? qsTr("%1 updates available · Press OK").arg(Updater.others)
        : qsTr("Restart the box to finish updating")

    // The tiles themselves never change: a model rebuilt whenever a status
    // line changes would put the focus back on the first tile (it did, each
    // time something refreshed on returning here).
    function subFor(key) {
        return key === "tv" ? qsTr("Movies & Shows · hold OK for more")
             : key === "settings" ? qsTr("Everything about the box")
             : key === "install" ? installStatus
             : key === "music" ? (Music.active ? Music.title : qsTr("Your albums and playlists"))
             : key === "apps" ? (Shelf.all.some(a => a.on && (a.update || a.pulled)) ? qsTr("One of your apps needs your attention") : qsTr("Add, remove or move apps"))
             : key === "weather" ? (Weather.forecast.temp !== undefined
                   ? Weather.places[Weather.index].name + " · " + Weather.forecast.temp + "°" : qsTr("Now and the coming days"))
             : key === "moments" ? (Moments.ready ? qsTr("%1 photos and videos").arg(Moments.count.toLocaleString(Qt.locale("en_GB"), "f", 0)) : qsTr("Your own photos and videos"))
             : key === "update" ? updateStatus : key === "games" ? gamesStatus
             : appNote(key) || Videos.about(key).about || qsTr("Search and see what's new")
    }
    function appNote(key) {
        const app = Shelf.all.find(a => a.key === key)
        return app && app.pulled ? qsTr("No longer available") : ""
    }
    function enabledFor(key) {
        return key === "tv" || key === "apps" || key === "settings" || key === "music" || key === "weather" || key === "moments" || key === "install" || key === "update" ? true
             : key !== "games" || Games.available || Games.canSetUp || gamesWorking
    }

    // Animations only once the page has settled: everything pops in static
    // when the launcher appears, and only your key presses animate after.
    property bool entered: false
    property int cameFrom: 0             // the last move: -1 or 1 (see tiles.go)
    property bool cameUpOrDown: false
    // The window can gain focus several hundred ms after the page first
    // paints (compositor activation, mpv startup), and the focused tile's
    // scale must land instantly when it does: keep animations off until
    // well past that. Key presses in the first moments simply jump.
    Timer {
        id: settle
        interval: 1500
        onTriggered: root.entered = true
    }

    // The store's apps look for something new while this page shows, so their
    // own pages are there at once. Not right away: opening one comes first.
    Timer {
        id: ahead
        interval: 4000
        onTriggered: Videos.lookAhead()
    }
    Timer {
        interval: 60 * 60 * 1000
        repeat: true
        running: root.StackView.status === StackView.Active
        onTriggered: Videos.lookAhead()
    }
    // One that was just added, too.
    Connections { target: Videos; function onAppsChanged() { ahead.restart() } }

    StackView.onActivated: {
        entered = false
        moving = false
        settle.restart()
        if (!searchButton.activeFocus) tiles.forceActiveFocus()
        ahead.restart()
        Games.refresh()
        Weather.refresh()
        if (Games.setupState === "done") Games.clearSetup()   // seen: the tile says so
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // Those on the home screen, in the order they were put in (Shelf), then
    // Apps, and what comes and goes.
    readonly property var apps: Shelf.all.filter(a => a.on)
        .map(a => ({ key: a.key, name: a.name, video: Videos.apps.some(v => v.id === a.key) }))
        .concat([{ key: "apps", name: qsTr("Apps") }, { key: "settings", name: qsTr("Settings") }])
        .concat(Installer.live ? [{ key: "install", name: qsTr("Install") }] : [])
        .concat(root.showUpdate ? [{ key: "update", name: qsTr("Update") }] : [])
    // A tile coming or going (Update, an app removed on the phone) leaves the
    // focus on the tile it was on; the list only gets what changed, so the
    // others stay as they are.
    property string currentKey: ""
    onAppsChanged: sync()
    Component.onCompleted: sync()
    ListModel { id: tileModel }
    function sync() {
        for (let i = 0; i < apps.length; ++i) {
            let at = i
            while (at < tileModel.count && tileModel.get(at).key !== apps[i].key) at++
            if (at === tileModel.count) tileModel.insert(i, { key: apps[i].key, name: apps[i].name })
            else if (at !== i) tileModel.move(at, i, 1)
        }
        if (tileModel.count > apps.length) tileModel.remove(apps.length, tileModel.count - apps.length)
        tiles.show()
    }
    // Moving a tile: the arrows take it along, OK or Back leaves it there.
    property bool moving: false
    function startMove(key) {
        const i = apps.findIndex(a => a.key === key)
        if (i < 0) return
        tiles.go(i)
        tiles.forceActiveFocus()
        moving = true
    }
    // The phone shows the same tiles; one tapped there opens here.
    Binding {
        target: Shelf
        property: "apps"
        value: root.apps.map(a => ({ key: a.key, name: a.name, sub: root.subFor(a.key), enabled: root.enabledFor(a.key) }))
    }
    function openKey(key) {
        const i = apps.findIndex(a => a.key === key)
        if (i < 0 || !enabledFor(key)) return
        tiles.go(i)
        tiles.forceActiveFocus()
        openApp(apps[i])
    }
    function openApp(app) {
        if (app.video) openVideos(app.key)
        else if (app.key === "tv") openTv()
        else if (app.key === "music") openMusic()
        else if (app.key === "weather") openWeather()
        else if (app.key === "moments") openMoments()
        else if (app.key === "apps") openApps()
        else if (app.key === "settings") openSettings()
        else if (app.key === "install") openInstall()
        else if (app.key === "update") openUpdate()
        else if (app.key === "games") {
            if (Games.available && !gamesWorking && Games.setupState !== "failed") openGames()
            else openGamesSetup()
        }
    }

    // Typing on the phone here searches everything, from the first letter.
    // (Its letters come without a key code: see RemoteControl::type.)
    Keys.onPressed: event => {
        if (event.key !== Qt.Key_unknown || event.text.trim().length !== 1) return
        root.searchRequested(event.text.toLowerCase())
        event.accepted = true
    }

    SearchButton {
        id: searchButton
        anchors.horizontalCenter: parent.horizontalCenter
        y: 46 * Theme.s
        onChosen: root.searchRequested("")
        Keys.onDownPressed: tiles.forceActiveFocus()
    }

    GridView {
        id: tiles
        readonly property real gap: 44 * Theme.s
        readonly property int columns: Math.max(2, Math.min(6, Math.floor((root.width + gap - 100 * Theme.s) / cellWidth)))
        x: Math.round((root.width - columns * cellWidth) / 2)   // each cell has half a gap on both sides
        y: 160 * Theme.s
        width: columns * cellWidth
        height: root.height - y
        cellWidth: 260 * Theme.s + gap
        cellHeight: 280 * Theme.s
        focus: true
        interactive: false
        keyNavigationEnabled: false      // see Keys below
        highlightFollowsCurrentItem: true
        model: tileModel
        move: Transition { NumberAnimation { properties: "x,y"; duration: Theme.fast; easing.type: Easing.OutCubic } }
        moveDisplaced: Transition { NumberAnimation { properties: "x,y"; duration: Theme.fast; easing.type: Easing.OutCubic } }
        function show() {
            const i = root.apps.findIndex(a => a.key === root.currentKey)
            currentIndex = i >= 0 ? i : root.currentKey === "" ? 0 : Math.min(Math.max(currentIndex, 0), root.apps.length - 1)
        }
        function go(i) {
            // Which way focus went: the new tile leans in from there.
            const across = Math.floor(i / columns) === Math.floor(currentIndex / columns)
            root.cameUpOrDown = !across
            root.cameFrom = across ? (i > currentIndex ? -1 : 1) : (i > currentIndex ? 1 : -1)
            currentIndex = i
            root.currentKey = root.apps[i].key
        }

        delegate: Item {
            id: cell
            required property string key
            required property string name
            readonly property bool tileFocused: tiles.activeFocus && GridView.isCurrentItem
            readonly property bool held: root.moving && tileFocused
            readonly property string sub: held ? qsTr("Use the arrows, then OK") : root.subFor(key)
            readonly property bool appEnabled: root.enabledFor(key)
            width: tiles.cellWidth
            height: tiles.cellHeight
            z: tileFocused ? 1 : 0

            // Every tile floats a little on a soft shadow; the focused one grows
            // up from its foot, rises higher on a deeper shadow, catches a sweep
            // of light and leans a moment the way you came, like a TV's app icons.
            // The shadow is one picture for all, so a small box stays smooth.
            Image {
                id: shadow
                source: "../icons/tile-shadow.png"
                // The picture has room around the tile: 200 of 1440 on each side.
                readonly property real pad: iconBox.width * 200 / 1040
                width: iconBox.width + 2 * pad
                height: iconBox.height + 2 * pad
                x: iconBox.x - pad
                y: iconBox.y - pad + (tileFocused ? 30 : 10) * Theme.s
                opacity: tileFocused ? 0.95 : 0.5
                scale: tileFocused ? iconBox.scale * 0.98 : 0.94
                transformOrigin: Item.Bottom
                smooth: true
                Behavior on opacity { enabled: root.entered; NumberAnimation { duration: Theme.fast } }
                Behavior on y { enabled: root.entered; NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                Behavior on scale { enabled: root.entered; NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
            }

            Rectangle {
                id: iconBox
                anchors.horizontalCenter: parent.horizontalCenter
                width: 260 * Theme.s
                height: 160 * Theme.s
                radius: 33 * Theme.s
                color: "transparent" // the artwork carries its own background
                clip: true
                // Growing upwards: from its foot, so it rises rather than spreads.
                transformOrigin: Item.Bottom
                scale: held ? 1.2 : tileFocused ? 1.15 : 1
                opacity: root.moving && !held ? 0.4 : appEnabled ? 1 : 0.45
                Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                Behavior on scale {
                    enabled: root.entered
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }
                AppIcon {
                    anchors.fill: parent
                    kind: cell.key
                    own: Videos.about(cell.key).icon || ""
                    wide: true
                }
                // A sweep of light across it when it gets the focus, kept inside
                // its round corners (only while it runs, so it costs nothing after).
                Rectangle {
                    id: glareMask
                    anchors.fill: parent
                    radius: iconBox.radius
                    visible: false
                    layer.enabled: sweepGo.running
                }
                Item {
                    anchors.fill: parent
                    visible: sweepGo.running
                    layer.enabled: sweepGo.running
                    layer.effect: MultiEffect { maskEnabled: true; maskSource: glareMask }
                Rectangle {
                    id: sweep
                    width: parent.width * 0.55
                    height: parent.height * 2
                    y: -parent.height / 2
                    x: -width
                    rotation: 18
                    opacity: 0
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: "#00ffffff" }
                        GradientStop { position: 0.5; color: "#38ffffff" }
                        GradientStop { position: 1; color: "#00ffffff" }
                    }
                    ParallelAnimation {
                        id: sweepGo
                        NumberAnimation { target: sweep; property: "x"; from: -sweep.width; to: iconBox.width; duration: 650; easing.type: Easing.InOutQuad }
                        SequentialAnimation {
                            NumberAnimation { target: sweep; property: "opacity"; to: 1; duration: 120 }
                            PauseAnimation { duration: 380 }
                            NumberAnimation { target: sweep; property: "opacity"; to: 0; duration: 150 }
                        }
                    }
                }
                }
                // Leaning the way you came, then settling.
                transform: Rotation {
                    id: lean
                    origin.x: iconBox.width / 2
                    origin.y: iconBox.height
                    axis { x: root.cameUpOrDown ? 1 : 0; y: root.cameUpOrDown ? 0 : 1; z: 0 }
                    angle: 0
                }
                NumberAnimation { id: settle; target: lean; property: "angle"; to: 0; duration: 420; easing.type: Easing.OutBack }
            }
            onTileFocusedChanged: {
                if (!tileFocused || !root.entered || root.moving) return
                lean.angle = root.cameFrom * 7
                settle.restart()
                sweepGo.restart()
            }



            // Being moved: arrows on both sides.
            Repeater {
                model: cell.held ? ["‹", "›"] : []
                Text {
                    required property string modelData
                    required property int index
                    x: index === 0 ? iconBox.x - 50 * Theme.s : iconBox.x + iconBox.width + 30 * Theme.s
                    y: iconBox.y + (iconBox.height - height) / 2 - 6 * Theme.s
                    text: modelData
                    color: Theme.text
                    font.pixelSize: 64 * Theme.s
                }
            }

            // Games not set up yet: a small "+" on its icon.
            Rectangle {
                visible: cell.key === "games" && root.gamesNotSetUp
                x: iconBox.x + iconBox.width - width * 0.75
                y: iconBox.y - height * 0.25
                width: 48 * Theme.s; height: width; radius: width / 2
                color: Theme.accent
                scale: iconBox.scale
                border.width: 4 * Theme.s
                border.color: Theme.background
                Rectangle { anchors.centerIn: parent; width: parent.width * 0.42; height: 5 * Theme.s; radius: height / 2; color: Theme.background }
                Rectangle { anchors.centerIn: parent; width: 5 * Theme.s; height: parent.width * 0.42; radius: width / 2; color: Theme.background }
            }

            Column {
                anchors {
                    top: iconBox.bottom
                    topMargin: 20 * Theme.s
                    horizontalCenter: parent.horizontalCenter
                }
                width: 392 * Theme.s     // as far as the outer tiles leave room
                spacing: 4 * Theme.s
                opacity: appEnabled || tileFocused ? 1 : 0.5
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: cell.name        // under every tile; brighter where you are
                    color: tileFocused ? Theme.text : "#9a9ea8"
                    font.pixelSize: 28 * Theme.s
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: sub.length > 0
                    opacity: tileFocused ? 1 : 0
                    text: sub
                    color: Theme.textDim
                    font.pixelSize: 20 * Theme.s
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }
        }

        Keys.onPressed: event => {
            const app = root.apps[currentIndex]
            if (root.moving) {
                const step = event.key === Qt.Key_Right ? 1 : event.key === Qt.Key_Left ? -1
                           : event.key === Qt.Key_Down ? columns : event.key === Qt.Key_Up ? -columns : 0
                const to = currentIndex + step
                if (Theme.isSelect(event.key) || Theme.isBack(event.key) || Theme.isMenu(event.key) || Theme.isHome(event.key)) root.moving = false
                else if (step !== 0 && to >= 0 && Shelf.all[Math.min(to, Shelf.all.length - 1)].on) Shelf.move(app.key, to)
                event.accepted = true
                return
            }
            const last = count - 1, row = Math.floor(currentIndex / columns)
            if (event.key === Qt.Key_Right) {
                go(currentIndex === last ? 0 : currentIndex + 1)
            } else if (event.key === Qt.Key_Left) {
                go(currentIndex === 0 ? last : currentIndex - 1)
            } else if (event.key === Qt.Key_Down) {      // a shorter row below: its last tile
                if (row < Math.floor(last / columns)) go(Math.min(currentIndex + columns, last))
            } else if (event.key === Qt.Key_Up) {
                if (row > 0) go(currentIndex - columns)
                else searchButton.forceActiveFocus()
            } else if (Theme.isSelect(event.key) && root.enabledFor(app.key)) {
                root.openApp(app)
            } else if (Theme.isMenu(event.key)) {
                root.menuRequested(app.key, app.name)
            } else return
            event.accepted = true
        }
    }

    // Just updated (reely restarted after installing): said once, briefly.
    Rectangle {
        id: updatedNote
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 60 * Theme.s }
        width: noteText.implicitWidth + 64 * Theme.s
        height: 72 * Theme.s
        radius: height / 2
        color: Theme.surface
        opacity: Updater.justUpdated ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 400 } }
        Text {
            id: noteText
            anchors.centerIn: parent
            text: qsTr("Updated to reely %1").arg(Updater.justUpdated)
            color: Theme.text
            font.pixelSize: 28 * Theme.s
            font.weight: Font.DemiBold
        }
        Timer {
            running: Updater.justUpdated.length > 0
            interval: 8000
            onTriggered: Updater.dismissJustUpdated()
        }
    }
}
