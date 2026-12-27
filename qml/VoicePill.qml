import QtQuick
import Reely

// Voice control, at the bottom of whatever is on the TV: that it listens,
// what it heard, and what came of it.
Rectangle {
    id: root

    readonly property string phase: Voice.phase
    // Stays readable while it fades out.
    property string kind: ""
    property string title: ""
    property string more: ""
    onPhaseChanged: take()
    function take() {
        if (phase === "") return
        kind = phase
        title = phase === "awake" ? qsTr("Yes?") : phase === "listening" || phase === "thinking" ? qsTr("Listening…")
              : phase === "done" ? Voice.did : Voice.heard ? qsTr("I heard \"%1\"").arg(Voice.heard) : Voice.did
        more = phase === "lost" && Voice.heard ? Voice.did : ""
    }

    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 90 * Theme.s }
    width: Math.min(row.implicitWidth + 120 * Theme.s, parent.width - 200 * Theme.s)
    // An app's answer may take two lines.
    height: Math.max((more ? 158 : 124) * Theme.s, words.implicitHeight + 56 * Theme.s)
    radius: Math.min(height / 2, 62 * Theme.s)
    color: "#f2202329"
    border { width: 2 * Theme.s; color: "#34373f" }
    opacity: phase !== "" ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 32 * Theme.s
        // A microphone.
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: 44 * Theme.s; height: 66 * Theme.s
            readonly property color tint: root.kind === "lost" ? Theme.textDim : Theme.accent
            Rectangle { x: 12 * Theme.s; width: 20 * Theme.s; height: 38 * Theme.s; radius: width / 2; color: parent.tint }
            Item {                          // the bow under it: the lower half of a ring
                y: 24 * Theme.s; width: parent.width; height: 24 * Theme.s
                clip: true
                Rectangle {
                    y: -22 * Theme.s; width: parent.width; height: 44 * Theme.s; radius: height / 2
                    color: "transparent"; border { width: 5 * Theme.s; color: parent.parent.tint }
                }
            }
            Rectangle { x: 19.5 * Theme.s; y: 44 * Theme.s; width: 5 * Theme.s; height: 16 * Theme.s; color: parent.tint }
            Rectangle { x: 10 * Theme.s; y: 59 * Theme.s; width: 24 * Theme.s; height: 5 * Theme.s; radius: height / 2; color: parent.tint }
        }
        Column {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6 * Theme.s
            Text {
                text: root.title
                textFormat: Text.PlainText
                width: Math.min(implicitWidth, root.parent.width - 500 * Theme.s)
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: Theme.text
                font.pixelSize: 44 * Theme.s
                font.weight: Font.Bold
            }
            Text {
                visible: text.length > 0
                text: root.more
                textFormat: Text.PlainText
                color: Theme.textDim
                font.pixelSize: 31 * Theme.s
            }
        }
        // Moving bars while it listens.
        Row {
            visible: root.kind === "listening" || root.kind === "thinking"
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8 * Theme.s
            Repeater {
                model: 7
                Rectangle {
                    id: bar
                    required property int index
                    anchors.verticalCenter: parent.verticalCenter
                    width: 7 * Theme.s; radius: width / 2
                    height: 14 * Theme.s
                    color: Theme.accent
                    opacity: root.kind === "thinking" ? 0.5 : 1
                    SequentialAnimation on height {
                        running: root.visible && root.phase === "listening"
                        loops: Animation.Infinite
                        NumberAnimation { to: (30 + (bar.index * 17) % 34) * Theme.s; duration: 260 + bar.index * 40; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 14 * Theme.s; duration: 300 + (6 - bar.index) * 35; easing.type: Easing.InOutSine }
                    }
                }
            }
        }
    }
}
