import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Reely

// The app launcher, Apple TV style: full-bleed app icons in a row near the
// top. Focus enlarges the icon and lifts it with a soft shadow (the artwork
// keeps its colors; no white fill), and the app's name and status appear
// underneath. A tile whose source isn't configured sits there dimmed and
// inert.
FocusScope {
    id: root

    signal openTv()
    signal openHighlights(string sport)
    signal openGames()
    signal openGamesSetup()
    signal gamesMenuRequested()
    signal openInstall()
    signal openUpdate()
    signal connectRequested()      // hold OK on the TV tile: phone sign-in

    readonly property string nbaStatus: statusFor("nba")
    readonly property string mlbStatus: statusFor("mlb")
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
    // time the highlights refreshed on returning here).
    function subFor(key) {
        return key === "tv" ? (Updater.supported && !Installer.live ? qsTr("Movies & Shows · hold OK for more")
                                                                     : qsTr("Movies & Shows · hold OK to connect a phone")) : key === "nba" ? nbaStatus
             : key === "mlb" ? mlbStatus : key === "install" ? installStatus
             : key === "update" ? updateStatus : gamesStatus
    }
    function enabledFor(key) {
        return key === "tv" || key === "install" || key === "update" ? true : key === "nba" ? Highlights.nbaEnabled
             : key === "mlb" ? Highlights.mlbEnabled
             : Games.available || Games.canSetUp || gamesWorking
    }

    function statusFor(sport) {
        const enabled = sport === "nba" ? Highlights.nbaEnabled : Highlights.mlbEnabled
        if (!enabled) return ""
        if (!Highlights.available) return qsTr("yt-dlp not installed")
        const m = sport === "nba" ? Highlights.nba : Highlights.mlb
        if (m.loading) return qsTr("Loading\u2026")
        return m.count > 0 ? qsTr("%1 games in the last days").arg(m.count)
                           : qsTr("No games in the last days")
    }

    // Animations only once the page has settled: everything pops in static
    // when the launcher appears, and only your key presses animate after.
    property bool entered: false

    // The window can gain focus several hundred ms after the page first
    // paints (compositor activation, mpv startup), and the focused tile's
    // scale must land instantly when it does: keep animations off until
    // well past that. Key presses in the first moments simply jump.
    Timer {
        id: settle
        interval: 1500
        onTriggered: root.entered = true
    }

    StackView.onActivated: {
        entered = false
        settle.restart()
        apps.forceActiveFocus()
        if (Highlights.available)
            Highlights.refresh()
        Games.refresh()
        if (Games.setupState === "done") Games.clearSetup()   // seen: the tile says so
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    ListView {
        id: apps
        // dead center, both axes; the labels hang below the focused icon
        anchors.centerIn: parent
        width: contentWidth
        height: 430 * Theme.s
        orientation: ListView.Horizontal
        // narrower gaps when five tiles would run off a narrow screen
        spacing: Math.max(24 * Theme.s, Math.min(72 * Theme.s, (root.width - count * 300 * Theme.s - 120 * Theme.s) / Math.max(1, count - 1)))
        focus: true
        interactive: false
        keyNavigationEnabled: true
        keyNavigationWraps: true
        model: [
            { key: "tv", name: "TV" },
            { key: "nba", name: "NBA" },
            { key: "mlb", name: "MLB" },
            { key: "games", name: "Games" },
        ].concat(Installer.live ? [{ key: "install", name: qsTr("Install") }] : [])
         .concat(root.showUpdate ? [{ key: "update", name: qsTr("Update") }] : [])

        delegate: Item {
            required property var modelData
            readonly property string sub: root.subFor(modelData.key)
            readonly property bool appEnabled: root.enabledFor(modelData.key)
            readonly property bool tileFocused: apps.activeFocus && ListView.isCurrentItem
            width: 300 * Theme.s
            height: apps.height

            // soft shadow under the focused icon (the PosterCard pattern)
            Rectangle {
                id: shadowSource
                anchors.fill: iconBox
                radius: iconBox.radius
                color: "black"
                layer.enabled: shadow.visible
                visible: false
            }
            MultiEffect {
                id: shadow
                anchors.fill: shadowSource
                source: shadowSource
                shadowEnabled: true
                shadowBlur: 0.8
                shadowVerticalOffset: 24 * Theme.s
                shadowColor: "#cc000000"
                opacity: tileFocused ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    enabled: root.entered
                    NumberAnimation { duration: Theme.fast }
                }
            }

            Rectangle {
                id: iconBox
                anchors.horizontalCenter: parent.horizontalCenter
                width: 280 * Theme.s
                height: width
                radius: width * 0.225
                color: "transparent" // artwork carries its own background; corners may be transparent
                clip: true
                scale: tileFocused ? 1.09 : 1
                opacity: appEnabled ? 1 : 0.45
                Behavior on scale {
                    enabled: root.entered
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }
                AppIcon {
                    anchors.fill: parent
                    kind: modelData.key
                }
            }

            // Games not set up yet: a small "+" on its icon.
            Rectangle {
                visible: modelData.key === "games" && root.gamesNotSetUp
                x: iconBox.x + iconBox.width - width * 0.75
                y: iconBox.y - height * 0.25
                width: 64 * Theme.s; height: width; radius: width / 2
                color: Theme.accent
                scale: iconBox.scale
                border.width: 5 * Theme.s
                border.color: Theme.background
                Rectangle { anchors.centerIn: parent; width: parent.width * 0.42; height: 6 * Theme.s; radius: height / 2; color: Theme.background }
                Rectangle { anchors.centerIn: parent; width: 6 * Theme.s; height: parent.width * 0.42; radius: width / 2; color: Theme.background }
            }

            Column {
                anchors {
                    top: iconBox.bottom
                    topMargin: 26 * Theme.s
                    horizontalCenter: parent.horizontalCenter
                }
                spacing: 4 * Theme.s
                opacity: tileFocused ? 1 : 0
                Behavior on opacity {
                    enabled: root.entered
                    NumberAnimation { duration: Theme.fast }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: modelData.name
                    color: Theme.text
                    font.pixelSize: 30 * Theme.s
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: sub.length > 0
                    text: sub
                    color: Theme.textDim
                    font.pixelSize: 20 * Theme.s
                }
            }
        }

        Keys.onPressed: event => {
            const app = model[currentIndex]
            if (Theme.isSelect(event.key) && root.enabledFor(app.key)) {
                if (app.key === "tv") root.openTv()
                else if (app.key === "install") root.openInstall()
                else if (app.key === "update") root.openUpdate()
                else if (app.key === "games") {
                    if (Games.available && !root.gamesWorking && Games.setupState !== "failed") root.openGames()
                    else root.openGamesSetup()
                }
                else root.openHighlights(app.key)
            } else if (Theme.isMenu(event.key) && app.key === "tv") {
                root.connectRequested()
            } else if (Theme.isMenu(event.key) && app.key === "games" && Games.available && !root.gamesWorking) {
                root.gamesMenuRequested()
            } else return
            event.accepted = true
        }
    }

    // Just updated (reely restarted after installing): said once, briefly.
    Rectangle {
        id: updatedNote
        anchors.horizontalCenter: parent.horizontalCenter
        y: 70 * Theme.s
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
