import QtQuick
import Reely

// A video app's video: the picture with its length, and below it the title
// and channel (always there: a picture alone rarely says what it is).
Item {
    id: card

    property var video: null
    property bool focused: false
    // Square for radio, podcasts and albums.
    readonly property bool square: !!video && video.shape === "square"
    readonly property real pictureHeight: square ? Theme.squareSize : Theme.landscapeHeight

    width: square ? Theme.squareSize : Theme.landscapeWidth
    height: pictureHeight + 84 * Theme.s
    z: focused ? 2 : 0
    transformOrigin: Item.Left
    scale: focused ? 1.06 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

    Rectangle {
        id: art
        width: parent.width
        height: card.pictureHeight
        radius: 14 * Theme.s
        // Without a picture (a page to read, an earthquake): the title itself,
        // on a calm colour of its own, so that cards don't look empty.
        readonly property bool bare: !card.video || !card.video.thumbUrl
        readonly property real hue: {
            const t = card.video ? card.video.title || "" : ""
            let h = 0
            for (let i = 0; i < t.length; ++i) h = (h * 31 + t.charCodeAt(i)) % 360
            return h / 360
        }
        color: bare ? Qt.hsla(hue, 0.32, 0.24, 1) : Theme.surface
        clip: true
        Text {
            visible: art.bare
            anchors { fill: parent; margins: 24 * Theme.s }
            text: card.video ? card.video.title : ""
            color: "#f2f3f5"
            font.pixelSize: 34 * Theme.s
            font.weight: Font.Bold
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }
        Image {
            anchors.fill: parent
            source: card.video ? card.video.thumbUrl : ""
            fillMode: card.video && (card.video.shape === "poster" || card.square) ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: 640
        }
        Rectangle {   // the length, or that it's live
            visible: badge.text.length > 0
            anchors { right: parent.right; bottom: parent.bottom; margins: 12 * Theme.s }
            width: badge.implicitWidth + 18 * Theme.s
            height: 34 * Theme.s
            radius: 8 * Theme.s
            color: card.video && card.video.live ? "#c62828" : "#cc0b0c0f"
            Text {
                id: badge
                anchors.centerIn: parent
                text: !card.video ? "" : card.video.live ? qsTr("Live")
                    : card.video.durationSec > 0 ? Theme.fmtTime(card.video.durationSec) : ""
                color: Theme.text
                font.pixelSize: 20 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Rectangle {   // how far it was watched
            anchors { left: parent.left; bottom: parent.bottom }
            width: parent.width * (card.video ? card.video.progress || 0 : 0)
            height: 6 * Theme.s
            color: Theme.accent
        }
    }
    Rectangle {
        anchors.fill: art
        anchors.margins: -5 * Theme.s
        radius: art.radius + 5 * Theme.s
        color: "transparent"
        border.width: 4 * Theme.s
        border.color: Theme.accent
        visible: card.focused
    }
    Column {
        anchors { top: art.bottom; topMargin: 14 * Theme.s; left: art.left; right: art.right }
        spacing: 2 * Theme.s
        Text {
            visible: !art.bare        // already in the box
            width: parent.width
            text: card.video ? card.video.title : ""
            color: card.focused ? Theme.text : "#d3d5da"
            font.pixelSize: 24 * Theme.s
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: card.video ? card.video.channel : ""
            color: Theme.textDim
            font.pixelSize: 20 * Theme.s
            textFormat: Text.PlainText
            elide: Text.ElideRight
        }
    }
}
