import QtQuick
import QtQuick.Controls
import Reely

// Moments' first page: on this day, trips and days out, people, albums, and
// every month. Without Immich yet: how to connect it.
FocusScope {
    id: root
    signal openList(string kind, string key)
    signal openSettings()

    readonly property var rows: {
        const out = []
        if (Moments.onThisDay.length) out.push({ title: qsTr("On this day"), big: true, kind: "ids", items: Moments.onThisDay })
        if (Moments.trips.length) out.push({ title: qsTr("Trips and days out"), kind: "trip", items: Moments.trips.slice(0, 40) })
        if (Moments.people.length) out.push({ title: qsTr("People"), round: true, kind: "person", items: Moments.people.map(p => Object.assign({ key: p.id }, p)) })
        if (Moments.albums.length) out.push({ title: qsTr("Albums"), kind: "album", items: Moments.albums.map(a => Object.assign({ key: a.id }, a)) })
        // The months by year: one row a year.
        const years = {}
        for (const m of Moments.months) {
            const y = m.key.slice(0, 4)
            if (!years[y]) { years[y] = []; out.push({ title: y, kind: "month", items: years[y] }) }
            years[y].push(Object.assign({}, m, { title: m.title.split(" ")[0] }))
        }
        return out
    }
    readonly property var buttons: Moments.ready
        ? [{ key: "refresh", label: Moments.busy ? qsTr("Looking for new ones…") : qsTr("Look for new ones") }, { key: "settings", label: qsTr("Settings") }]
        : [{ key: "settings", label: qsTr("Connect your photos") }]

    StackView.onActivated: (list.count > 0 ? list : bar).forceActiveFocus()

    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: qsTr("Moments")
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        anchors { left: heading.right; leftMargin: 30 * Theme.s; baseline: heading.baseline }
        visible: Moments.ready
        text: Moments.error || qsTr("%1 photos and videos").arg(Moments.count.toLocaleString(Qt.locale("en_GB"), "f", 0))
        color: Moments.error ? "#e5534b" : Theme.textDim
        font.pixelSize: 26 * Theme.s
    }
    ListView {
        id: bar
        anchors { left: parent.left; leftMargin: Theme.margin; right: parent.right; top: heading.bottom; topMargin: 26 * Theme.s }
        height: 68 * Theme.s
        orientation: ListView.Horizontal
        spacing: 20 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        focus: true
        model: root.buttons
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: bar.activeFocus && ListView.isCurrentItem
            width: name.implicitWidth + 64 * Theme.s
            height: bar.height
            radius: height / 2
            color: on ? Theme.text : Theme.surface
            Text { id: name; anchors.centerIn: parent; text: parent.modelData.label; color: parent.on ? Theme.background : Theme.text; font.pixelSize: 28 * Theme.s; font.weight: Font.DemiBold }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down && list.count > 0) { list.currentIndex = 0; list.forceActiveFocus() }
            else if (Theme.isSelect(event.key)) {
                if (root.buttons[currentIndex].key === "refresh") { Moments.refresh(); Moments.readFolder() }
                else root.openSettings()
            } else return
            event.accepted = true
        }
    }

    // Not connected yet.
    Column {
        visible: !Moments.ready
        anchors.centerIn: parent
        width: 1100 * Theme.s
        spacing: 20 * Theme.s
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
            text: qsTr("Your photos and videos, together on the TV")
            color: Theme.text; font.pixelSize: 40 * Theme.s; font.weight: Font.Bold
        }
        Text {
            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
            text: qsTr("Moments shows the photos and videos in your Immich, in a shared folder on your NAS, or both: days, trips, people and albums, each photo once. Choose Connect your photos to start.")
            color: Theme.textDim; font.pixelSize: 30 * Theme.s; lineHeight: 1.3
        }
    }
    Text {
        visible: Moments.ready && list.count === 0
        anchors.centerIn: parent
        text: Moments.busy ? qsTr("Reading your timeline. The first time takes a minute…") : Moments.folderProgress || qsTr("Nothing here yet")
        color: Theme.text; font.pixelSize: 34 * Theme.s; font.weight: Font.DemiBold
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 34 * Theme.s; bottom: parent.bottom }
        clip: true
        model: root.rows
        spacing: 30 * Theme.s
        keyNavigationEnabled: false
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: height * 0.5
        highlightMoveDuration: Theme.normal
        cacheBuffer: 800 * Theme.s
        delegate: FocusScope {
            id: line
            required property var modelData
            required property int index
            readonly property real w: modelData.big ? 560 * Theme.s : modelData.kind === "month" ? 300 * Theme.s : modelData.round ? 200 * Theme.s : 400 * Theme.s
            readonly property real h: modelData.big ? 315 * Theme.s : modelData.kind === "month" ? 200 * Theme.s : modelData.round ? 200 * Theme.s : 225 * Theme.s
            focus: ListView.isCurrentItem
            width: list.width
            height: title.height + 18 * Theme.s + h + (modelData.round || modelData.kind === "month" ? 60 * Theme.s : 20 * Theme.s)
            Text {
                id: title
                x: Theme.margin
                text: line.modelData.title
                color: line.activeFocus ? Theme.text : Theme.textDim
                font.pixelSize: 30 * Theme.s
                font.weight: Font.DemiBold
            }
            ListView {
                id: cards
                anchors { top: title.bottom; topMargin: 18 * Theme.s; left: parent.left; right: parent.right }
                height: parent.height - title.height
                orientation: ListView.Horizontal
                spacing: 26 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: Theme.margin
                preferredHighlightEnd: Theme.margin + line.w
                highlightMoveDuration: Theme.normal
                cacheBuffer: 1600 * Theme.s
                model: line.modelData.items
                delegate: Item {
                    id: cell
                    required property var modelData
                    readonly property bool on: cards.activeFocus && ListView.isCurrentItem
                    width: line.w
                    height: cards.height
                    z: on ? 2 : 0
                    scale: on ? 1.05 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.fast } }
                    Rectangle {
                        id: pic
                        width: line.w
                        height: line.h
                        radius: 16 * Theme.s
                        color: Theme.surface
                        clip: true
                        border.width: cell.on ? 5 * Theme.s : 0
                        border.color: Theme.accent
                        Image {
                            anchors.fill: parent
                            anchors.margins: parent.border.width
                            source: cell.modelData.cover || ""
                            sourceSize.width: line.w > 450 * Theme.s ? 1000 : 500
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                        // The words on the picture, for the big ones.
                        Rectangle {
                            visible: !line.modelData.round && line.modelData.kind !== "month"
                            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                            height: parent.height * 0.55
                            gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: "#d0000000" } }
                            Column {
                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 20 * Theme.s }
                                spacing: 4 * Theme.s
                                Text { width: parent.width; text: cell.modelData.title || ""; color: "white"; font.pixelSize: (line.modelData.big ? 34 : 30) * Theme.s; font.weight: Font.Bold; elide: Text.ElideRight; textFormat: Text.PlainText }
                                Text { width: parent.width; text: cell.modelData.sub || ""; color: "#d8dbe0"; font.pixelSize: 22 * Theme.s; elide: Text.ElideRight; textFormat: Text.PlainText }
                            }
                        }
                    }
                    Column {
                        visible: line.modelData.round || line.modelData.kind === "month"
                        anchors { top: pic.bottom; topMargin: 12 * Theme.s }
                        width: line.w
                        Text { width: parent.width; horizontalAlignment: line.modelData.round ? Text.AlignHCenter : Text.AlignLeft; text: cell.modelData.title || ""; color: Theme.text; font.pixelSize: 26 * Theme.s; font.weight: Font.DemiBold; elide: Text.ElideRight; textFormat: Text.PlainText }
                        Text { visible: line.modelData.kind === "month"; text: cell.modelData.sub || ""; color: Theme.textDim; font.pixelSize: 20 * Theme.s; textFormat: Text.PlainText }
                    }
                }
                Keys.onPressed: event => {
                    const it = line.modelData.items[currentIndex]
                    if (it && Theme.isSelect(event.key)) { root.openList(line.modelData.kind, it.key); event.accepted = true }
                }
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Up && currentIndex <= 0) bar.forceActiveFocus()
            else if (event.key === Qt.Key_Up) currentIndex--
            else if (event.key === Qt.Key_Down && currentIndex < count - 1) currentIndex++
            else return
            event.accepted = true
        }
    }
}
