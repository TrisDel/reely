import QtQuick
import Reely

// A short message from an app, at the top right, over whatever is on: a
// film, music, the home screen. It goes away by itself; more wait their turn.
Item {
    id: root
    property var queue: []
    property var current: null
    readonly property bool showing: current !== null

    function show(note) {
        queue = queue.concat([note])
        if (!current) next()
    }
    function next() {
        if (queue.length === 0) { current = null; return }
        current = queue[0]
        queue = queue.slice(1)
        stay.restart()
    }
    Timer { id: stay; interval: 9000; onTriggered: root.next() }

    width: 760 * Theme.s
    height: card.height
    anchors { top: parent.top; right: parent.right; topMargin: 50 * Theme.s; rightMargin: 50 * Theme.s }
    z: 1000

    Rectangle {
        id: card
        width: parent.width
        height: Math.max(art.height, words.implicitHeight) + 44 * Theme.s
        radius: 22 * Theme.s
        color: "#ee16181d"
        border.width: 1
        border.color: "#30ffffff"
        opacity: root.showing ? 1 : 0
        x: root.showing ? 0 : 60 * Theme.s
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Rectangle {
            id: art
            x: 22 * Theme.s
            y: 22 * Theme.s
            width: 132 * Theme.s
            height: 82 * Theme.s
            radius: 12 * Theme.s
            color: Theme.surface
            clip: true
            Image {
                anchors.fill: parent
                source: root.current ? (root.current.art || root.current.icon || "") : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize.width: 300
            }
        }
        Column {
            id: words
            anchors { left: art.right; leftMargin: 24 * Theme.s; right: parent.right; rightMargin: 26 * Theme.s; top: art.top; topMargin: -2 * Theme.s }
            spacing: 4 * Theme.s
            Text {
                text: root.current ? root.current.name || "" : ""
                color: Theme.accent
                font.pixelSize: 22 * Theme.s
                font.weight: Font.Bold
                textFormat: Text.PlainText
            }
            Text {
                width: parent.width
                text: root.current ? root.current.text || "" : ""
                color: Theme.text
                font.pixelSize: 30 * Theme.s
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.current ? root.current.sub || "" : ""
                color: Theme.textDim
                font.pixelSize: 24 * Theme.s
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }
    }
}
