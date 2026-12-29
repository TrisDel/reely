import QtQuick
import QtQuick.Effects
import Reely

// A game's card: its box, or a name tile; focus lifts it.
Item {
    id: card

    property var rom: null
    property bool focused: false
    property bool showConsole: false
    property bool alwaysShowCaption: false   // else only the focused one's
    property real captionWidth: width * 1.6

    // Each console's colour: the name tiles' stripe, and the backdrop
    // behind a box that doesn't fill the card (US SNES boxes are wide).
    readonly property var tints: ({ nes: "#b0473a", snes: "#6b5ca5", gb: "#5b7f3a", gba: "#8a4fa0", genesis: "#2d4a7a" })
    // Its picture may come later, without the shelf being built anew.
    property string art: ""
    property string snapUrl: ""
    onRomChanged: {
        art = rom ? Games.artOf(rom.system, rom.name) : ""
        snapUrl = rom && art === "" ? Games.snapOf(rom.system, rom.name) : ""
    }
    Connections {
        target: Games
        function onArtFound(system, name, url) {
            if (card.rom && card.rom.system === system && card.rom.name === name) card.art = url
        }
        function onSnapFound(system, name, url) {
            if (card.rom && card.rom.system === system && card.rom.name === name && card.art === "") card.snapUrl = url
        }
    }
    readonly property bool hasArt: art !== "" && cover.status !== Image.Error
    readonly property color tint: (rom && card.tints[rom.system]) || Theme.surface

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

            // The card is always full. A box about the card's shape fills it
            // (a little is cut at most); one of another shape sits whole on
            // its own colours, blurred: the same picture, read at a few
            // pixels and stretched, which costs a slow box nothing.
            readonly property real artShape: card.rom && card.rom.shape > 0 ? card.rom.shape
                                           : cover.implicitHeight > 0 ? cover.implicitWidth / cover.implicitHeight : 0
            readonly property bool fills: artShape > 0 && Math.abs(artShape / (card.width / card.height) - 1) < 0.18
            Image {
                anchors.fill: parent
                visible: card.hasArt && !face.fills
                source: visible ? card.art : ""
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 12
                smooth: true
                asynchronous: true
            }
            Rectangle {
                anchors.fill: parent
                visible: card.hasArt && !face.fills
                color: "#73000000"
            }
            Image {
                id: cover
                anchors.fill: parent
                visible: card.hasArt
                source: card.art
                fillMode: face.fills ? Image.PreserveAspectCrop : Image.PreserveAspectFit
                sourceSize.width: 600
                asynchronous: true
                smooth: true
                mipmap: true
            }
            // No box, but a picture from the game: that, filling the card,
            // with the name on it.
            Image {
                id: snap
                anchors.fill: parent
                visible: !card.hasArt && card.snapUrl !== "" && status !== Image.Error
                source: !card.hasArt ? card.snapUrl : ""
                fillMode: Image.PreserveAspectCrop
                smooth: false              // pixel art stays sharp
                asynchronous: true
            }
            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: parent.height * 0.55
                visible: snap.visible
                gradient: Gradient {
                    GradientStop { position: 0; color: "#00000000" }
                    GradientStop { position: 1; color: "#e6000000" }
                }
                Text {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 * Theme.s }
                    text: card.rom ? card.rom.title : ""
                    color: Theme.text
                    font.pixelSize: 22 * Theme.s
                    font.weight: Font.DemiBold
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }

            // No picture: the name, on a tile striped in its console's colour.
            Item {
                anchors.fill: parent
                visible: !card.hasArt && !snap.visible
                Rectangle { anchors.fill: parent; color: Qt.darker(card.tint, 2.6) }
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
        width: card.captionWidth
        spacing: 4 * Theme.s
        opacity: card.focused || card.alwaysShowCaption ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        Text {
            width: parent.width
            text: card.rom ? card.rom.title : ""
            color: card.focused ? Theme.text : "#9a9ea8"
            font.pixelSize: (card.alwaysShowCaption && !card.focused ? 21 : 24) * Theme.s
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
