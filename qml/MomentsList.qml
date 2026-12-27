import QtQuick
import QtQuick.Controls
import Reely

// A set of photos and videos: a month, a trip, a person, an album. Day by
// day, in lines of six; OK shows one full screen, and from there the rest.
FocusScope {
    id: root
    property string kind: ""
    property string key: ""
    property var set: ({})
    property bool loading: true
    signal show(var items, int index)

    readonly property int perLine: 6
    readonly property real cell: (width - 2 * Theme.margin - (perLine - 1) * 18 * Theme.s) / perLine
    // [{head: "Monday …", sub}, {items: [asset, …], first: index in all}]
    readonly property var lines: {
        const out = []
        let at = 0
        for (const d of set.days || []) {
            out.push({ head: d.title, sub: d.sub })
            for (let i = 0; i < d.items.length; i += perLine) {
                out.push({ items: d.items.slice(i, i + perLine), first: at + i })
            }
            at += d.items.length
        }
        return out
    }
    property int column: 0
    readonly property var buttons: (set.items || []).length === 0 ? [] : [{ key: "show", label: qsTr("Play as a slideshow") }]
        .concat((set.items || []).some(a => a.video) ? [{ key: "videos", label: qsTr("Only the videos") }] : [])

    Component.onCompleted: Moments.list(kind, key)
    Connections {
        target: Moments
        function onListReady(kind, key, data) {
            if (kind !== root.kind || key !== root.key) return
            root.set = data
            root.loading = false
            list.currentIndex = root.lines.length > 1 ? 1 : 0
        }
    }
    StackView.onActivated: (list.count > 0 ? list : bar).forceActiveFocus()

    function nextLine(from, step) {
        for (let i = from + step; i >= 0 && i < lines.length; i += step)
            if (lines[i].items) return i
        return -1
    }

    Rectangle { anchors.fill: parent; color: Theme.background }
    Column {
        id: header
        x: Theme.margin
        y: 56 * Theme.s
        width: parent.width - 2 * Theme.margin
        spacing: 10 * Theme.s
        Text { text: root.set.title || ""; color: Theme.text; font.pixelSize: 46 * Theme.s; font.weight: Font.Bold; textFormat: Text.PlainText }
        Text { text: root.loading ? qsTr("Loading…") : root.set.sub || ""; color: Theme.textDim; font.pixelSize: 26 * Theme.s; textFormat: Text.PlainText }
    }
    ListView {
        id: bar
        anchors { left: parent.left; leftMargin: Theme.margin; right: parent.right; top: header.bottom; topMargin: 24 * Theme.s }
        height: 64 * Theme.s
        orientation: ListView.Horizontal
        spacing: 20 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        focus: true
        model: root.buttons
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: bar.activeFocus && ListView.isCurrentItem
            width: name.implicitWidth + 60 * Theme.s
            height: bar.height
            radius: height / 2
            color: on ? Theme.text : Theme.surface
            Text { id: name; anchors.centerIn: parent; text: parent.modelData.label; color: parent.on ? Theme.background : Theme.text; font.pixelSize: 26 * Theme.s; font.weight: Font.DemiBold }
        }
        Keys.onPressed: event => {
            const all = root.set.items || []
            if (event.key === Qt.Key_Down && list.count > 0) list.forceActiveFocus()
            else if (Theme.isSelect(event.key) && all.length > 0) {
                if (root.buttons[currentIndex].key === "show") root.show(all.map(a => Object.assign({ slideshow: true }, a)), 0)
                else root.show(all.filter(a => a.video), 0)
            } else return
            event.accepted = true
        }
    }
    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 26 * Theme.s; bottom: parent.bottom }
        clip: true
        model: root.lines
        keyNavigationEnabled: false
        highlightRangeMode: ListView.ApplyRange
        preferredHighlightBegin: height * 0.25
        preferredHighlightEnd: height * 0.75
        highlightMoveDuration: Theme.normal
        cacheBuffer: 1200 * Theme.s
        delegate: Item {
            id: line
            required property var modelData
            required property int index
            readonly property bool here: list.activeFocus && ListView.isCurrentItem
            width: list.width
            height: modelData.head ? 86 * Theme.s : root.cell * 0.75 + 18 * Theme.s
            Row {
                visible: !!line.modelData.head
                x: Theme.margin
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14 * Theme.s
                spacing: 16 * Theme.s
                Text { text: line.modelData.head || ""; color: Theme.text; font.pixelSize: 30 * Theme.s; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                Text { anchors.baseline: parent.children[0].baseline; text: "· " + (line.modelData.sub || ""); color: Theme.textDim; font.pixelSize: 24 * Theme.s; textFormat: Text.PlainText }
            }
            Row {
                visible: !!line.modelData.items
                x: Theme.margin
                spacing: 18 * Theme.s
                Repeater {
                    model: line.modelData.items || []
                    Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool on: line.here && index === Math.min(root.column, line.modelData.items.length - 1)
                        width: root.cell
                        height: root.cell * 0.75
                        radius: 12 * Theme.s
                        color: Theme.surface
                        clip: true
                        z: on ? 2 : 0
                        scale: on ? 1.06 : 1
                        Behavior on scale { NumberAnimation { duration: Theme.fast } }
                        Image {
                            anchors.fill: parent
                            source: parent.modelData.thumb
                            sourceSize.width: 400
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        Rectangle {   // a video, and how long
                            visible: parent.modelData.video
                            anchors { right: parent.right; bottom: parent.bottom; margins: 10 * Theme.s }
                            width: len.implicitWidth + 20 * Theme.s; height: 34 * Theme.s; radius: 8 * Theme.s
                            color: "#cc0b0c0f"
                            Text { id: len; anchors.centerIn: parent; text: "▶ " + (parent.parent.modelData.seconds > 0 ? Theme.fmtTime(parent.parent.modelData.seconds) : ""); color: "white"; font.pixelSize: 20 * Theme.s; font.weight: Font.DemiBold }
                        }
                        Rectangle { anchors.fill: parent; color: "transparent"; radius: parent.radius; border.width: parent.on ? 5 * Theme.s : 0; border.color: Theme.accent }
                    }
                }
            }
        }
        Keys.onPressed: event => {
            const line = root.lines[currentIndex]
            if (event.key === Qt.Key_Up) {
                const i = root.nextLine(currentIndex, -1)
                if (i < 0) bar.forceActiveFocus(); else currentIndex = i
            } else if (event.key === Qt.Key_Down) {
                const i = root.nextLine(currentIndex, 1)
                if (i >= 0) currentIndex = i
            } else if (event.key === Qt.Key_Left && line && line.items) {
                const c = Math.min(root.column, line.items.length - 1)
                if (c > 0) root.column = c - 1
                else { const i = root.nextLine(currentIndex, -1); if (i >= 0) { currentIndex = i; root.column = root.lines[i].items.length - 1 } }
            } else if (event.key === Qt.Key_Right && line && line.items) {
                const c = Math.min(root.column, line.items.length - 1)
                if (c < line.items.length - 1) root.column = c + 1
                else { const i = root.nextLine(currentIndex, 1); if (i >= 0) { currentIndex = i; root.column = 0 } }
            } else if (Theme.isSelect(event.key) && line && line.items) {
                root.show(root.set.items, line.first + Math.min(root.column, line.items.length - 1))
            } else return
            event.accepted = true
        }
    }
}
