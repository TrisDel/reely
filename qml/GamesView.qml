import QtQuick
import QtQuick.Controls
import Reely

// The games app, as a media library: the game you're on large at the top
// (a picture from inside it, its name, year, console, genre, players and
// maker), and rows below. Along the top: For you (Continue playing, Play
// together, then a row for each kind of game), Genres (every kind), Consoles
// (a row each), and All games (every game, A to Z, on a page of its own).
// Each card is as wide as its box, so the box fills it; every row ends in
// "See all", the row on a page of its own. Select plays a game in
// RetroArch; quitting the emulator lands right back here.
FocusScope {
    id: root
    objectName: "games"

    signal searchRequested()
    signal allRequested(string title, var roms)

    // ---- what the rows are ------------------------------------------------
    property int view: 0                                 // 0 For you, 1 Genres, 2 Consoles
    readonly property var views: [qsTr("For you"), qsTr("Genres"), qsTr("Consoles"), qsTr("All games")]

    readonly property var allRoms: {
        const out = []
        for (const s of Games.systems)
            for (const r of s.roms) out.push(r)
        return out
    }
    function byTitle(a, b) { return a.title.localeCompare(b.title) }
    readonly property var kinds: {
        const groups = {}
        for (const r of allRoms) {
            if (!r.kind) continue
            if (!groups[r.kind]) groups[r.kind] = []
            groups[r.kind].push(r)
        }
        return Object.keys(groups).map(k => ({ id: "kind:" + k, name: k, roms: groups[k].sort(byTitle) }))
    }
    readonly property var consoleRows: Games.systems.map(s => ({ id: s.id, name: s.name, roms: s.roms }))
    readonly property var shelfList: {
        const out = []
        if (view === 0) {
            if (Games.recent.length > 0)
                out.push({ id: "recent", name: qsTr("Continue playing"), roms: Games.recent })
            const together = allRoms.filter(r => r.players >= 2).sort(byTitle)
            if (together.length >= 3)
                out.push({ id: "together", name: qsTr("Play together"), roms: together })
            // The kinds with a few games, the most first; the rest in one row.
            const big = kinds.filter(k => k.roms.length >= 3).sort((a, b) => b.roms.length - a.roms.length)
            if (big.length === 0)
                return out.concat(consoleRows)       // nothing known about the games (yet)
            const shown = new Set()
            for (const k of big) { out.push(k); for (const r of k.roms) shown.add(r) }
            const rest = allRoms.filter(r => !shown.has(r)).sort(byTitle)
            if (rest.length > 0)
                out.push({ id: "rest", name: qsTr("More games"), roms: rest })
            return out
        }
        if (view === 1)
            return kinds.length > 0 ? kinds.slice().sort((a, b) => a.name.localeCompare(b.name)) : consoleRows
        return consoleRows
    }

    // ---- the game you're on ----------------------------------------------
    property var current: null
    property string currentSnap: ""
    property string currentArt: ""
    onCurrentChanged: {
        currentSnap = current ? Games.snapOf(current.system, current.name) : ""
        currentArt = current ? Games.artOf(current.system, current.name) : ""
    }
    Connections {
        target: Games
        function onSnapFound(system, name, url) {
            if (root.current && root.current.system === system && root.current.name === name) root.currentSnap = url
        }
        function onArtFound(system, name, url) {
            if (root.current && root.current.system === system && root.current.name === name) root.currentArt = url
        }
    }
    function playersText(n) {
        return n >= 2 ? qsTr("1 to %1 players").arg(n) : n === 1 ? qsTr("1 player") : ""
    }
    function playedText(when) {
        if (!when) return ""
        const days = Math.floor((Date.now() / 1000 - when) / 86400)
        return days < 1 ? qsTr("Played today") : days < 2 ? qsTr("Played yesterday")
             : days < 30 ? qsTr("Played %1 days ago").arg(days)
             : qsTr("Played in %1").arg(new Date(when * 1000).toLocaleDateString(Qt.locale(), "MMMM yyyy"))
    }

    // Where the focus was: kept across a refresh (a picture arriving, a
    // game added from the phone), which rebuilds the shelves.
    property string keepShelf: ""
    property string keepRom: ""
    onShelfListChanged: Qt.callLater(restoreFocus)
    function restoreFocus() {
        for (let i = 0; i < shelfList.length; ++i) {
            if (shelfList[i].id !== keepShelf)
                continue
            shelves.positionViewAtIndex(i, ListView.Beginning)
            shelves.currentIndex = i
            const item = shelves.itemAtIndex(i)
            if (item)
                item.select(keepRom)
            return
        }
        shelves.currentIndex = 0
    }

    StackView.onActivated: {
        if (!tabs.activeFocus && !searchButton.activeFocus) shelves.forceActiveFocus()
        Games.refresh()
        Qt.callLater(remember)
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the big picture, top right, fading into the page ---------------
    Item {
        id: backdrop
        anchors { right: parent.right; top: parent.top }
        width: parent.width * 0.66
        height: parent.height * 0.66
        visible: Games.systems.length > 0
        // a picture from the game, crisp; else its box, blurred
        Image {
            id: shot
            anchors.fill: parent
            source: root.currentSnap
            fillMode: Image.PreserveAspectCrop
            smooth: false
            asynchronous: true
            opacity: status === Image.Ready ? 0.62 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        }
        Image {
            anchors.fill: parent
            visible: root.currentSnap === ""
            source: visible ? root.currentArt : ""
            sourceSize.width: 16
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: 0.55
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.background }
                GradientStop { position: 0.35; color: "#cc0b0c0f" }
                GradientStop { position: 1; color: "#330b0c0f" }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#660b0c0f" }
                GradientStop { position: 0.3; color: "#000b0c0f" }
                GradientStop { position: 0.62; color: "#000b0c0f" }
                GradientStop { position: 1; color: Theme.background }
            }
        }
    }

    // ---- along the top ---------------------------------------------------
    Row {
        id: tabs
        x: Theme.margin
        y: 52 * Theme.s
        spacing: 14 * Theme.s
        visible: Games.systems.length > 0
        property int at: 0
        Keys.onLeftPressed: at = Math.max(0, at - 1)
        Keys.onRightPressed: event => {
            if (at < root.views.length - 1) at++
            else if (searchButton.visible) searchButton.forceActiveFocus()
        }
        Keys.onDownPressed: shelves.forceActiveFocus()
        Keys.onPressed: event => {
            if (!Theme.isSelect(event.key)) return
            event.accepted = true
            if (at === 3) root.allRequested(qsTr("All games"), root.allRoms.slice().sort(root.byTitle))
            else { root.view = at; shelves.currentIndex = 0; shelves.positionViewAtBeginning() }
        }
        onActiveFocusChanged: if (activeFocus) at = Math.min(root.view, 3)
        Repeater {
            model: root.views
            Rectangle {
                required property string modelData
                required property int index
                readonly property bool on: index === root.view
                readonly property bool here: tabs.activeFocus && tabs.at === index
                width: label.width + 56 * Theme.s
                height: 60 * Theme.s
                radius: height / 2
                color: here ? Theme.text : on ? "#33ffffff" : "transparent"
                border.width: here || on ? 0 : 2 * Theme.s
                border.color: "#3a3d46"
                scale: here ? 1.06 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: parent.modelData
                    color: parent.here ? Theme.background : parent.on ? Theme.text : Theme.textDim
                    font.pixelSize: 25 * Theme.s
                    font.weight: Font.DemiBold
                }
            }
        }
    }

    SearchButton {
        id: searchButton
        anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: tabs.verticalCenter }
        visible: Games.systems.length > 0
        onVisibleChanged: if (!visible && activeFocus) shelves.forceActiveFocus()
        onChosen: root.searchRequested()
        Keys.onLeftPressed: tabs.forceActiveFocus()
        Keys.onDownPressed: shelves.forceActiveFocus()
    }

    // ---- the game you're on, in words -----------------------------------
    Column {
        id: about
        x: Theme.margin
        y: 170 * Theme.s
        width: parent.width * 0.5
        spacing: 12 * Theme.s
        visible: root.current !== null && Games.systems.length > 0
        Text {
            width: parent.width
            text: root.current ? root.current.title : ""
            color: Theme.text
            font.pixelSize: 58 * Theme.s
            font.weight: Font.Bold
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
            lineHeight: 0.95
        }
        Text {
            width: parent.width
            text: root.current ? [root.current.year, root.current.console, root.current.genre, root.playersText(root.current.players)]
                                     .filter(x => x).join("  ·  ") : ""
            color: "#d6d7db"
            font.pixelSize: 25 * Theme.s
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: root.current && root.current.maker ? root.current.maker : ""
            color: Theme.textDim
            font.pixelSize: 22 * Theme.s
            elide: Text.ElideRight
        }
        Text {
            topPadding: 6 * Theme.s
            text: root.current ? (root.playedText(root.current.played) || qsTr("Press OK to play")) : ""
            color: Theme.textDim
            font.pixelSize: 21 * Theme.s
        }
    }

    // ---- the rows ----------------------------------------------------------
    ListView {
        id: shelves
        Keys.onUpPressed: event => {
            if (currentIndex > 0) event.accepted = false
            else tabs.forceActiveFocus()
        }
        anchors {
            left: parent.left; right: parent.right
            top: parent.top; topMargin: parent.height * 0.5
            bottom: parent.bottom
        }
        model: root.shelfList    // [{id, name, roms: [{name, system, title, console, art, shape, kind, ...}]}]
        focus: true
        spacing: 26 * Theme.s
        clip: true

        // the focused row sits at the top
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds
        onCurrentIndexChanged: Qt.callLater(root.follow)
        onActiveFocusChanged: if (activeFocus) Qt.callLater(root.follow)

        delegate: FocusScope {
            id: shelf
            required property var modelData
            required property int index
            focus: ListView.isCurrentItem
            width: shelves.width
            height: shelfHeader.height + 22 * Theme.s + cardHeight + 70 * Theme.s

            readonly property real cardHeight: 232 * Theme.s
            // A card as wide as its box: the box fills it. A console's usual
            // shape until the box is known.
            function widthOf(rom) {
                const usual = { nes: 0.72, snes: 1.38, gb: 0.98, gba: 1.0, genesis: 0.72 }
                const shape = rom.shape > 0 ? rom.shape : rom.art ? (usual[rom.system] || 0.75) : 0.75
                return cardHeight * Math.max(0.66, Math.min(1.5, shape))
            }
            readonly property bool seeAll: modelData.id !== "recent" && modelData.roms.length > 4

            function currentRom() {
                const r = modelData.roms[roms.currentIndex]
                return r ? r.name : ""
            }
            function currentGame() { return modelData.roms[roms.currentIndex] || null }
            function select(name) {
                for (let i = 0; i < modelData.roms.length; ++i)
                    if (modelData.roms[i].name === name) {
                        roms.positionViewAtIndex(i, ListView.Beginning)
                        roms.currentIndex = i
                        return
                    }
            }

            Text {
                id: shelfHeader
                x: Theme.margin
                text: shelf.modelData.name
                color: shelf.activeFocus ? Theme.text : Theme.textDim
                font.pixelSize: 27 * Theme.s
                font.weight: Font.DemiBold
                Behavior on color { ColorAnimation { duration: Theme.fast } }
            }
            Text {
                anchors { left: shelfHeader.right; leftMargin: 14 * Theme.s; baseline: shelfHeader.baseline }
                text: shelf.modelData.roms.length
                color: "#6c707a"
                font.pixelSize: 21 * Theme.s
                visible: shelf.modelData.id !== "recent"
            }

            ListView {
                id: roms
                anchors { top: shelfHeader.bottom; topMargin: 22 * Theme.s; left: parent.left; right: parent.right }
                leftMargin: Theme.margin
                rightMargin: Theme.margin
                height: shelf.cardHeight + 70 * Theme.s
                orientation: ListView.Horizontal
                spacing: 28 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                keyNavigationWraps: false

                // the selection stays at the left edge; the row scrolls under it
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: Theme.margin
                preferredHighlightEnd: Theme.margin + 1
                highlightMoveDuration: Theme.normal
                highlightMoveVelocity: -1
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 1400 * Theme.s
                onCurrentIndexChanged: Qt.callLater(root.follow)

                model: shelf.modelData.roms.length + (shelf.seeAll ? 1 : 0)

                delegate: Item {
                    id: slot
                    required property int index
                    readonly property var rom: index < shelf.modelData.roms.length ? shelf.modelData.roms[index] : null
                    readonly property bool focused: roms.activeFocus && ListView.isCurrentItem
                    width: rom ? shelf.widthOf(rom) : shelf.cardHeight * 0.75
                    height: shelf.cardHeight
                    z: focused ? 2 : 0
                    RomCard {
                        anchors.fill: parent
                        visible: slot.rom !== null
                        rom: slot.rom
                        focused: slot.focused
                        alwaysShowCaption: true
                        showConsole: false
                        captionWidth: Math.max(width, 170 * Theme.s)
                    }
                    // the row on a page of its own
                    Rectangle {
                        anchors.fill: parent
                        visible: slot.rom === null
                        radius: 14 * Theme.s
                        color: slot.focused ? Theme.text : Theme.surface
                        scale: slot.focused ? 1.08 : 1
                        transformOrigin: Item.Bottom
                        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                        Column {
                            anchors.centerIn: parent
                            spacing: 8 * Theme.s
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("See all")
                                color: slot.focused ? Theme.background : Theme.text
                                font.pixelSize: 25 * Theme.s
                                font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: qsTr("%n games", "", shelf.modelData.roms.length)
                                color: slot.focused ? "#40434b" : Theme.textDim
                                font.pixelSize: 20 * Theme.s
                            }
                        }
                    }
                }

                Keys.onPressed: event => {
                    if (!Theme.isSelect(event.key)) return
                    event.accepted = true
                    const r = shelf.modelData.roms[currentIndex]
                    if (r) Games.play(r.system, r.name)
                    else root.allRequested(shelf.modelData.name, shelf.modelData.roms)
                }
            }
        }
    }

    // The game in the big area follows the focus (not the "See all" card).
    function follow() {
        const shelf = shelves.currentItem
        if (!shelf) return
        const r = shelf.currentGame()
        if (r) current = r
        else if (!current && shelf.modelData.roms.length) current = shelf.modelData.roms[0]
    }

    // Recorded after each key press only: a rebuild moves the lists around
    // by itself, and must not count as the user's choice.
    function remember() {
        const shelf = shelves.currentItem
        if (!shelf)
            return
        keepShelf = shelf.modelData.id
        keepRom = shelf.currentRom()
    }
    Keys.onReleased: remember()

    Text {
        anchors.centerIn: parent
        visible: Games.systems.length === 0
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("No games yet\n\nAdd them from your phone: hold OK on the Games tile\nand choose Add games from your phone")
        color: Theme.textDim
        font.pixelSize: 28 * Theme.s
    }
}
