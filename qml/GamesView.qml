import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Reely

// The games app: "Recently played" on top, then one shelf per console
// (NES, SNES, Game Boy, GBA, Mega Drive), each a horizontally scrolling
// row of box-art cards, Apple TV style: the same shelf/card/focus language
// as the library's posters. A game without a picture is a name tile with
// its console's colour. Select plays it in RetroArch; quitting the
// emulator lands right back here.
FocusScope {
    id: root

    // Each console's colour: the name tiles' stripe, and the backdrop
    // behind a box that doesn't fill the card (US SNES boxes are wide).
    readonly property var tints: ({ nes: "#b0473a", snes: "#6b5ca5", gb: "#5b7f3a", gba: "#8a4fa0", genesis: "#2d4a7a" })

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
        shelves.forceActiveFocus()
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

    ListView {
        id: shelves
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

    // ---- A game's card: its box, or a name tile; focus lifts it ---------

    component RomCard: Item {
        id: card

        property var rom: null
        property bool focused: false
        property bool showConsole: false
        readonly property bool hasArt: !!(rom && rom.art) && cover.status !== Image.Error
        readonly property color tint: (rom && root.tints[rom.system]) || Theme.surface

        z: focused ? 2 : 0

        Item {
            id: lifted
            width: parent.width
            height: parent.height
            scale: card.focused ? 1.08 : 1
            transformOrigin: Item.Bottom
            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

            Rectangle {
                id: shadowSource
                anchors.fill: face
                radius: face.radius
                color: "black"
                layer.enabled: shadow.visible
                visible: false
            }
            MultiEffect {
                id: shadow
                anchors.fill: shadowSource
                source: shadowSource
                shadowEnabled: true
                shadowBlur: 1.0
                shadowVerticalOffset: 18 * Theme.s
                shadowColor: "#cc000000"
                opacity: card.focused ? 1 : 0
                visible: opacity > 0
                Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            }

            Rectangle {
                id: face
                anchors.fill: parent
                radius: 14 * Theme.s
                color: Theme.surface
                clip: true

                // Box art: whole, never cropped; a box that doesn't fill the
                // card sits on a dark wash of its console's colour.
                Rectangle {
                    anchors.fill: parent
                    visible: card.hasArt
                    gradient: Gradient {
                        GradientStop { position: 0; color: Qt.darker(card.tint, 2.2) }
                        GradientStop { position: 1; color: "#101116" }
                    }
                }
                Image {
                    id: cover
                    anchors.fill: parent
                    visible: card.hasArt
                    source: card.rom && card.rom.art ? card.rom.art : ""
                    fillMode: Image.PreserveAspectFit
                    sourceSize.width: 600
                    asynchronous: true
                    smooth: true
                    mipmap: true
                }

                // No picture: the name, on a tile striped in its console's colour.
                Item {
                    anchors.fill: parent
                    visible: !card.hasArt
                    Rectangle { width: parent.width; height: 9 * Theme.s; color: card.tint }
                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 36 * Theme.s
                        spacing: 12 * Theme.s
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: card.rom ? card.rom.console.toUpperCase() : ""
                            color: Theme.textDim
                            font.pixelSize: 17 * Theme.s
                            font.weight: Font.DemiBold
                            font.letterSpacing: 2 * Theme.s
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: card.rom ? card.rom.title : ""
                            color: card.focused ? Theme.text : "#d6d7db"
                            font.pixelSize: 25 * Theme.s
                            font.weight: Font.DemiBold
                            wrapMode: Text.WordWrap
                            maximumLineCount: 4
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }

        // the focused game's name (and console, on Recently played)
        Column {
            anchors { top: lifted.bottom; topMargin: 22 * Theme.s; left: parent.left }
            width: parent.width * 1.6
            spacing: 4 * Theme.s
            opacity: card.focused ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
            Text {
                width: parent.width
                text: card.rom ? card.rom.title : ""
                color: Theme.text
                font.pixelSize: 24 * Theme.s
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                visible: card.showConsole
                text: card.rom ? card.rom.console : ""
                color: Theme.textDim
                font.pixelSize: 19 * Theme.s
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: Games.systems.length === 0
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("No games yet\n\nAdd them from your phone: hold OK on the Games tile\nand choose Add games from your phone")
        color: Theme.textDim
        font.pixelSize: 28 * Theme.s
    }
}
