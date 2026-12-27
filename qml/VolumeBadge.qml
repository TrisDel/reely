import QtQuick
import Reely

// The volume, at the top right of whatever is on the TV, for two seconds
// after it changes: from the phone, a remote's volume keys or a controller.
// Muted, it stays small in the corner until the sound is back.
Rectangle {
    id: root

    property bool fresh: false            // just changed
    readonly property bool muted: Volume.muted
    Connections {
        target: Volume
        function onShown() { root.fresh = true; hide.restart() }
    }
    Timer { id: hide; interval: 2000; onTriggered: root.fresh = false }

    anchors { right: parent.right; top: parent.top; rightMargin: 60 * Theme.s; topMargin: 50 * Theme.s }
    height: 76 * Theme.s
    width: row.implicitWidth + 56 * Theme.s
    radius: height / 2
    color: "#eb1e2026"
    border { width: 2 * Theme.s; color: "#34373f" }
    opacity: fresh || muted ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: 250 } }
    Behavior on width { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 20 * Theme.s

        // A speaker: with sound waves by how loud it is, or crossed out.
        Canvas {
            id: speaker
            width: 44 * Theme.s; height: 44 * Theme.s
            anchors.verticalCenter: parent.verticalCenter
            readonly property int waves: root.muted ? -1 : Volume.volume === 0 ? 0 : Volume.volume < 40 ? 1 : 2
            onWavesChanged: requestPaint()
            Component.onCompleted: requestPaint()
            onPaint: {
                const c = getContext("2d"), w = width, h = height
                c.reset()
                c.fillStyle = c.strokeStyle = root.muted ? "#f0b27a" : "#f3f3f3"
                c.lineWidth = w * 0.08
                c.lineCap = "round"
                c.beginPath()
                c.moveTo(w * 0.08, h * 0.37); c.lineTo(w * 0.26, h * 0.37); c.lineTo(w * 0.48, h * 0.16)
                c.lineTo(w * 0.48, h * 0.84); c.lineTo(w * 0.26, h * 0.63); c.lineTo(w * 0.08, h * 0.63)
                c.closePath(); c.fill()
                if (waves < 0) {
                    c.beginPath(); c.moveTo(w * 0.64, h * 0.36); c.lineTo(w * 0.92, h * 0.64)
                    c.moveTo(w * 0.92, h * 0.36); c.lineTo(w * 0.64, h * 0.64); c.stroke()
                }
                for (let i = 1; i <= waves; ++i) {
                    c.beginPath(); c.arc(w * 0.48, h * 0.5, w * (0.16 + 0.16 * i), -0.75, 0.75); c.stroke()
                }
            }
        }
        // The bar and the number, or "Muted".
        Rectangle {
            visible: !root.muted
            anchors.verticalCenter: parent.verticalCenter
            width: 200 * Theme.s; height: 10 * Theme.s; radius: height / 2
            color: "#3a3d47"
            Rectangle {
                width: parent.width * Volume.volume / 100; height: parent.height; radius: parent.radius
                color: "#f3f3f3"
                Behavior on width { NumberAnimation { duration: 120 } }
            }
        }
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: root.muted ? label.implicitWidth : 52 * Theme.s
            height: label.implicitHeight
            Text {
                id: label
                anchors.right: parent.right
                text: root.muted ? qsTr("Muted") : Volume.volume
                color: root.muted ? "#f0b27a" : "#f3f3f3"
                font.pixelSize: 30 * Theme.s
                font.weight: Font.DemiBold
            }
        }
    }
}
