import QtQuick
import QtQuick.Controls
import Reely

// The games app: "Recently played" on top, then one shelf per console
// (NES, SNES, Game Boy, GBA, Mega Drive), each a horizontally scrolling
// row of box-art cards, Apple TV style: the same shelf/card/focus language
// as the library's posters. A game without a picture is a name tile with
// its console's colour. Select plays it in RetroArch; quitting the
// emulator lands right back here.
FocusScope {
    id: root
    objectName: "games"

    signal searchRequested()

    readonly property var shelfList: {
        const out = []
        if (Games.recent.length > 0)
            out.push({ id: "recent", name: qsTr("Recently played"), roms: Games.recent })
        for (const s of Games.systems)
            out.push(s)
        return out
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
    }

    StackView.onActivated: {
        if (!searchButton.activeFocus) shelves.forceActiveFocus()
        Games.refresh()
        Qt.callLater(remember)
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: qsTr("Games")
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }

    SearchButton {
        id: searchButton
        anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: heading.verticalCenter }
        visible: Games.systems.length > 0
        onVisibleChanged: if (!visible && activeFocus) shelves.forceActiveFocus()
        onChosen: root.searchRequested()
        Keys.onDownPressed: shelves.forceActiveFocus()
    }

    ListView {
        id: shelves
        Keys.onUpPressed: event => {
            if (currentIndex > 0 || !searchButton.visible) event.accepted = false
            else searchButton.forceActiveFocus()
        }
        anchors {
            left: parent.left; right: parent.right
            top: heading.bottom; topMargin: 36 * Theme.s
            bottom: parent.bottom
            leftMargin: Theme.margin; rightMargin: Theme.margin
        }
        model: root.shelfList    // [{id, name, roms: [{name, system, title, console, art}]}]
        focus: true
        spacing: 36 * Theme.s
        clip: true

        // the focused shelf sits at the top, Apple TV style
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds

        delegate: FocusScope {
            id: shelf
            required property var modelData
            required property int index
            focus: ListView.isCurrentItem
            width: shelves.width
            height: shelfHeader.height + 34 * Theme.s + cardHeight + 96 * Theme.s

            readonly property real cardWidth: 220 * Theme.s
            readonly property real cardHeight: 293 * Theme.s

            function currentRom() {
                const r = modelData.roms[roms.currentIndex]
                return r ? r.name : ""
            }
            function select(name) {
                for (let i = 0; i < roms.count; ++i)
                    if (modelData.roms[i].name === name) {
                        roms.positionViewAtIndex(i, ListView.Beginning)
                        roms.currentIndex = i
                        return
                    }
            }

            Text {
                id: shelfHeader
                text: shelf.modelData.name
                color: shelf.activeFocus ? Theme.text : Theme.textDim
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
                Behavior on color { ColorAnimation { duration: Theme.fast } }
            }

            ListView {
                id: roms
                anchors { top: shelfHeader.bottom; topMargin: 34 * Theme.s; left: parent.left; right: parent.right }
                height: shelf.cardHeight + 96 * Theme.s
                orientation: ListView.Horizontal
                spacing: 34 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                keyNavigationWraps: true

                // the selection stays at the left edge; the row scrolls under it
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: 0
                preferredHighlightEnd: shelf.cardWidth
                highlightMoveDuration: Theme.normal
                highlightMoveVelocity: -1
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 1600 * Theme.s

                model: shelf.modelData.roms

                delegate: RomCard {
                    rom: modelData
                    width: shelf.cardWidth
                    height: shelf.cardHeight
                    showConsole: shelf.modelData.id === "recent"
                    focused: roms.activeFocus && ListView.isCurrentItem
                }

                Keys.onPressed: event => {
                    const r = model[currentIndex]
                    if (Theme.isSelect(event.key) && r) {
                        Games.play(r.system, r.name)
                    } else return
                    event.accepted = true
                }
            }
        }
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
