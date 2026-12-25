import QtQuick
import QtQuick.Effects
import Reely

// Something the big search found: a poster, a video's picture, a cover or a
// game's box, with its name below it (always: they come from everywhere).
// Without an item: "See all", in the app `allIn`.
Item {
    id: card

    property var item: null
    property string shape: "poster"
    property string allIn: ""
    property bool focused: false
    readonly property bool wide: shape === "wide"
    readonly property bool game: !!item && item.kind === "game"
    readonly property bool song: !!item && (item.kind === "artist" || item.kind === "album" || item.kind === "track")

    width: (wide ? 260 : 196) * Theme.s
    height: picHeight + 70 * Theme.s
    readonly property real picHeight: (shape === "poster" ? 284 : wide ? 146 : 196) * Theme.s
    z: focused ? 2 : 0

    Loader {
        active: card.game
        width: card.width; height: card.picHeight
        sourceComponent: RomCard {
            anchors.fill: parent
            rom: card.item.data
            focused: card.focused
            showConsole: true
            alwaysShowCaption: true
            captionWidth: width + 20 * Theme.s
        }
    }

    Item {
        id: art
        visible: !card.game
        width: parent.width
        height: card.picHeight
        scale: card.focused ? 1.07 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

        Rectangle {
            id: back
            anchors.fill: parent
            radius: 16 * Theme.s
            color: card.item ? "#25272e" : Theme.surface
            Text {      // no picture (yet): what it is
                anchors { fill: parent; margins: 14 * Theme.s }
                visible: !card.item || (!card.song && picture.status !== Image.Ready)
                text: card.item ? card.item.title : "›"
                textFormat: Text.PlainText
                color: Theme.textDim
                font.pixelSize: (card.item ? 21 : 56) * Theme.s
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 4
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
        Item {
            id: inside
            anchors.fill: parent
            visible: false
            layer.enabled: true
            Image {
                id: picture
                anchors.fill: parent
                source: card.item && !card.game && !card.song ? card.item.art : ""
                sourceSize.width: 500
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
            }
            Loader {
                anchors.fill: parent
                active: card.song
                sourceComponent: MusicCover { item: card.item.data; radius: 0 }
            }
        }
        Rectangle { id: mask; anchors.fill: parent; radius: back.radius; visible: false; layer.enabled: true }
        MultiEffect {
            anchors.fill: parent
            source: inside
            visible: !!card.item && (card.song || picture.status === Image.Ready)
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
        Rectangle {     // a video's length
            readonly property int sec: card.item && card.item.kind === "video" ? card.item.data.durationSec || 0 : 0
            visible: sec > 0
            anchors { right: parent.right; bottom: parent.bottom; margins: 9 * Theme.s }
            width: length.implicitWidth + 14 * Theme.s
            height: 27 * Theme.s
            radius: 6 * Theme.s
            color: "#cc0b0c0f"
            Text {
                id: length
                anchors.centerIn: parent
                text: Theme.fmtTime(parent.sec)
                color: Theme.text
                font.pixelSize: 17 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Rectangle {
            anchors { fill: parent; margins: -4 * Theme.s }
            radius: back.radius + 4 * Theme.s
            color: "transparent"
            border.width: 4 * Theme.s
            border.color: Theme.text
            visible: card.focused
        }
    }
    Column {
        visible: !card.game
        anchors { top: art.bottom; topMargin: 16 * Theme.s; left: art.left }
        width: card.width + 14 * Theme.s
        spacing: 2 * Theme.s
        Text {
            width: parent.width
            text: card.item ? card.item.title : qsTr("See all")
            textFormat: Text.PlainText
            color: card.focused ? Theme.text : "#d0d2d8"
            font.pixelSize: 23 * Theme.s
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: card.item ? card.item.sub : qsTr("in %1").arg(card.allIn)
            textFormat: Text.PlainText
            color: Theme.textDim
            font.pixelSize: 19 * Theme.s
            elide: Text.ElideRight
        }
    }
}
