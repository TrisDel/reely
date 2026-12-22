import QtQuick
import Reely

// Full-screen artwork that crossfades when the source changes, with a
// gradient so text and rows stay readable on any image.
Item {
    id: root
    property string source

    // Debounce: don't start loading 1080p art for every card you scroll past.
    onSourceChanged: debounce.restart()
    Timer {
        id: debounce
        interval: 220
        onTriggered: {
            const next = front === a ? b : a
            next.source = root.source
            if (root.source === "") root.swap(next)
        }
    }

    property Image front: a
    function swap(img) {
        front = img
    }

    Image {
        id: a
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize.width: 1920
        opacity: root.front === a && status === Image.Ready ? 1 : 0
        onStatusChanged: if (status === Image.Ready && root.front !== a) root.swap(a)
        Behavior on opacity { NumberAnimation { duration: 500; easing.type: Easing.InOutQuad } }
    }
    Image {
        id: b
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        sourceSize.width: 1920
        opacity: root.front === b && status === Image.Ready ? 1 : 0
        onStatusChanged: if (status === Image.Ready && root.front !== b) root.swap(b)
        Behavior on opacity { NumberAnimation { duration: 500; easing.type: Easing.InOutQuad } }
    }

    // Darken the left (hero text) and bottom (rows).
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "#e60b0c0f" }
            GradientStop { position: 0.55; color: "#400b0c0f" }
            GradientStop { position: 1.0; color: "#000b0c0f" }
        }
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#000b0c0f" }
            GradientStop { position: 0.45; color: "#330b0c0f" }
            GradientStop { position: 1.0; color: Theme.background }
        }
    }
}
