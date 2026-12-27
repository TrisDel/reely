import QtQuick
import QtQuick.Controls
import Reely

// An app's own screen ("reely": 9): a game, a clock, a board. The app says
// what to draw on a 1920 × 1080 sheet, and gets every key. Back is reely's:
// it closes the screen.
FocusScope {
    id: root

    property string app: ""
    property var video: ({})
    property var scene: ({ background: "#0b0c0f", shapes: [] })
    property bool started: false
    property string problem: ""
    // One question at a time; keys pressed meanwhile wait their turn.
    property bool asking: false
    property var waiting: []
    signal said(string text)

    function ask(what, of) {
        if (asking) {
            if (what === "key" && waiting.length < 4) waiting = waiting.concat([of])
            return
        }
        asking = true
        Videos.screen(app, what, of || "")
    }
    function next() {
        asking = false
        if (waiting.length > 0) {
            const k = waiting[0]
            waiting = waiting.slice(1)
            ask("key", k)
        }
    }
    Connections {
        target: Videos
        function onSceneReady(app, scene) {
            if (app !== root.app) return
            root.scene = scene
            root.started = true
            root.problem = ""
            if (scene.say) root.said(scene.say)
            ticker.interval = scene.after || 0
            if (scene.after > 0) ticker.restart()
            else ticker.stop()
            root.next()
            if (scene.done) root.StackView.view.pop()
        }
        function onSceneFailed(app, message) {
            if (app !== root.app) return
            root.problem = message
            root.next()
        }
    }
    Timer { id: ticker; repeat: false; onTriggered: root.ask("tick") }
    Component.onCompleted: ask("start", video.id)
    StackView.onActivated: forceActiveFocus()
    StackView.onDeactivating: ticker.stop()

    Keys.onPressed: event => {
        const k = event.key
        const name = k === Qt.Key_Up ? "up" : k === Qt.Key_Down ? "down" : k === Qt.Key_Left ? "left" : k === Qt.Key_Right ? "right"
                   : Theme.isSelect(k) ? "ok" : Theme.isMenu(k) ? "menu" : Theme.isPlayPause(k) ? "play"
                   : k === Qt.Key_MediaPrevious ? "previous" : k === Qt.Key_MediaNext ? "next" : ""
        if (!name) return
        event.accepted = true
        // Held down: only the arrows go on.
        if (!event.isAutoRepeat || ["up", "down", "left", "right"].includes(name)) ask("key", name)
    }

    Rectangle { anchors.fill: parent; color: root.scene.background || "#0b0c0f" }

    // The sheet: 1920 × 1080, as big as fits, in the middle.
    Item {
        id: sheet
        width: 1920
        height: 1080
        readonly property real fit: Math.min(root.width / 1920, root.height / 1080)
        scale: fit
        transformOrigin: Item.TopLeft
        x: (root.width - 1920 * fit) / 2
        y: (root.height - 1080 * fit) / 2
        clip: true

        Repeater {
            model: root.scene.shapes || []
            delegate: Loader {
                required property var modelData
                readonly property var s: modelData
                sourceComponent: s.kind === "box" ? boxShape : s.kind === "circle" ? circleShape : s.kind === "line" ? lineShape
                               : s.kind === "text" ? textShape : s.kind === "picture" ? pictureShape : null
            }
        }
    }

    Component {
        id: boxShape
        Rectangle {
            readonly property var s: parent.s
            x: s.x; y: s.y; width: s.w; height: s.h; radius: s.radius; opacity: s.opacity
            color: s.color
            border.width: s.border; border.color: s.borderColor
            antialiasing: true
        }
    }
    Component {
        id: circleShape
        Rectangle {
            readonly property var s: parent.s
            x: s.x - s.r; y: s.y - s.r; width: 2 * s.r; height: width; radius: s.r; opacity: s.opacity
            color: s.color
            border.width: s.border; border.color: s.borderColor
            antialiasing: true
        }
    }
    Component {
        id: lineShape
        Rectangle {
            readonly property var s: parent.s
            readonly property real dx: s.x2 - s.x
            readonly property real dy: s.y2 - s.y
            x: s.x; y: s.y - s.width / 2
            width: Math.sqrt(dx * dx + dy * dy); height: s.width; radius: s.width / 2; opacity: s.opacity
            color: s.color
            transformOrigin: Item.Left
            rotation: Math.atan2(dy, dx) * 180 / Math.PI
            antialiasing: true
        }
    }
    Component {
        id: textShape
        Text {
            readonly property var s: parent.s
            x: s.align === "center" && s.w > 0 ? s.x - s.w / 2 : s.align === "right" && s.w > 0 ? s.x - s.w : s.x
            y: s.y
            width: s.w > 0 ? s.w : implicitWidth
            opacity: s.opacity
            text: s.text
            color: s.color
            font.pixelSize: s.size
            font.weight: s.bold ? Font.Bold : Font.Normal
            horizontalAlignment: s.align === "center" ? Text.AlignHCenter : s.align === "right" ? Text.AlignRight : Text.AlignLeft
            wrapMode: s.w > 0 ? Text.WordWrap : Text.NoWrap
            textFormat: Text.PlainText
        }
    }
    Component {
        id: pictureShape
        Rectangle {
            readonly property var s: parent.s
            x: s.x; y: s.y; width: s.w; height: s.h; radius: s.radius; opacity: s.opacity
            color: "transparent"
            clip: s.radius > 0
            Image { anchors.fill: parent; source: parent.s.url; fillMode: Image.PreserveAspectCrop; asynchronous: true }
        }
    }

    // Before the first scene, or when the app didn't answer.
    Text {
        anchors.centerIn: parent
        visible: !root.started || root.problem !== ""
        width: 1100 * Theme.s
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        text: root.problem || qsTr("Starting %1…").arg(Videos.appName(root.app))
        color: Theme.text
        font.pixelSize: 34 * Theme.s
        font.weight: Font.DemiBold
    }
}
