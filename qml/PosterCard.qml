import QtQuick
import QtQuick.Effects
import Reely

// One piece of artwork. Grows and lifts when focused; shows a progress bar
// for partially watched items and a check for watched ones.
Item {
    id: card

    property bool focused: false
    property bool landscape: false
    property string imageUrl
    property string title
    property string caption
    property real progress: 0
    property bool played: false
    property bool alwaysShowCaption: false

    width: landscape ? Theme.landscapeWidth : Theme.posterWidth
    height: landscape ? Theme.landscapeHeight : Theme.posterHeight
    z: focused ? 2 : 0
    scale: focused ? Theme.focusScale : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

    // Soft shadow under the focused card (only rendered while visible).
    Rectangle {
        id: shadowSource
        anchors.fill: parent
        radius: Theme.radius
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
        shadowVerticalOffset: 16 * Theme.s
        shadowColor: "#cc000000"
        opacity: card.focused ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: Theme.radius
        color: Theme.surface

        // Fallback when there is no artwork.
        Text {
            anchors.fill: parent
            anchors.margins: 16 * Theme.s
            visible: art.status !== Image.Ready
            text: card.title
            color: Theme.textDim
            font.pixelSize: 24 * Theme.s
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }

        Image {
            id: art
            anchors.fill: parent
            source: card.imageUrl
            sourceSize.width: width
            sourceSize.height: height
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            cache: true
            visible: false // drawn through the rounded mask below
        }

        MultiEffect {
            anchors.fill: art
            source: art
            visible: art.status === Image.Ready
            maskEnabled: true
            maskSource: mask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
            opacity: art.status === Image.Ready ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        }

        Item {
            id: mask
            anchors.fill: parent
            layer.enabled: true
            visible: false
            Rectangle { anchors.fill: parent; radius: Theme.radius }
        }

        // Watched progress.
        Rectangle {
            visible: card.progress > 0.01 && card.progress < 0.98
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 * Theme.s }
            height: 6 * Theme.s
            radius: height / 2
            color: "#66000000"
            Rectangle {
                width: parent.width * card.progress
                height: parent.height
                radius: parent.radius
                color: Theme.accent
            }
        }

        // Watched check.
        Rectangle {
            visible: card.played
            anchors { top: parent.top; right: parent.right; margins: 10 * Theme.s }
            width: 34 * Theme.s; height: width; radius: width / 2
            color: "#cc000000"
            Text { anchors.centerIn: parent; text: "✓"; color: Theme.accent; font.pixelSize: 20 * Theme.s; font.bold: true }
        }

        // Focus ring.
        Rectangle {
            anchors.fill: parent
            radius: Theme.radius
            color: "transparent"
            border.width: 3 * Theme.s
            border.color: "#e6ffffff"
            opacity: card.focused ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
    }

    // Caption under the focused card only, Apple TV style.
    Text {
        anchors { top: frame.bottom; topMargin: 14 * Theme.s; left: frame.left; right: frame.right }
        text: card.caption.length > 0 ? card.caption : card.title
        color: card.focused ? Theme.text : Theme.textDim
        font.pixelSize: 22 * Theme.s
        elide: Text.ElideRight
        horizontalAlignment: card.alwaysShowCaption ? Text.AlignLeft : Text.AlignHCenter
        opacity: card.focused || card.alwaysShowCaption ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
}
