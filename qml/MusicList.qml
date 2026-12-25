import QtQuick
import Reely

// Albums, artists and playlists as rows of covers, songs as lines, in
// sections with a title. One list, so it stays quick with thousands.
FocusScope {
    id: root

    property var sections: []       // [{title, items}]
    property bool numbers: false    // an album: the song's number instead of a cover
    property int columns: 6
    property int playingRow: -1     // the queue: this one plays
    readonly property bool empty: lines.length === 0

    signal chosen(var item, var list, int index)
    signal actionsRequested(var item, var list, int index)
    signal topReached()
    signal leftReached()

    readonly property var lines: {
        const out = []
        for (let s = 0; s < sections.length; ++s) {
            const items = sections[s].items
            for (let i = 0; i < items.length;) {
                const track = items[i].kind === "track", n = track ? 1 : columns
                out.push({ section: s, at: i, head: i === 0 ? sections[s].title || "" : "", track: track, count: Math.min(n, items.length - i) })
                i += n
            }
        }
        return out
    }
    property int column: 0
    onLinesChanged: { column = 0; list.currentIndex = 0; list.positionViewAtBeginning() }
    function goToRow(i) { if (i >= 0 && i < lines.length) { list.currentIndex = i; list.positionViewAtIndex(i, ListView.Center) } }

    readonly property real cardGap: 36 * Theme.s
    readonly property real card: (width - 2 * Theme.margin - (columns - 1) * cardGap) / columns

    ListView {
        id: list
        anchors.fill: parent
        focus: true
        clip: true
        interactive: false
        keyNavigationEnabled: false
        model: root.lines
        // Covers: the row you're on is on top, with its title, so nothing is
        // cut off above it. Songs scroll like a page.
        readonly property bool onCovers: root.lines[currentIndex] ? !root.lines[currentIndex].track : true
        highlightRangeMode: onCovers ? ListView.StrictlyEnforceRange : ListView.ApplyRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: onCovers ? 1 : height * 0.72
        highlightMoveDuration: Theme.fast
        highlightMoveVelocity: -1
        cacheBuffer: 600 * Theme.s
        delegate: Item {
            id: line
            required property var modelData
            required property int index
            readonly property bool current: ListView.isCurrentItem && list.activeFocus
            readonly property var items: root.sections[modelData.section] ? root.sections[modelData.section].items : []
            width: list.width
            height: (modelData.head ? 66 * Theme.s : 0) + (modelData.track ? 84 * Theme.s : root.card + 116 * Theme.s)

            Text {
                x: Theme.margin
                y: 8 * Theme.s
                visible: line.modelData.head.length > 0
                text: line.modelData.head
                color: Theme.text
                font.pixelSize: 30 * Theme.s
                font.weight: Font.DemiBold
            }
            Loader {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: Theme.margin; rightMargin: Theme.margin }
                height: line.modelData.track ? 80 * Theme.s : root.card + 110 * Theme.s
                sourceComponent: line.modelData.track ? song : covers
            }
            Component {
                id: covers
                Row {
                    spacing: root.cardGap
                    Repeater {
                        model: line.modelData.count
                        Item {
                            id: tile
                            required property int index
                            readonly property var item: line.items[line.modelData.at + index]
                            readonly property bool on: line.current && root.column === index
                            width: root.card
                            height: root.card + 100 * Theme.s
                            scale: on ? 1.05 : 1
                            z: on ? 1 : 0
                            Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                            MusicCover { id: art; width: root.card; height: width; item: tile.item }
                            Rectangle {
                                anchors.fill: art
                                anchors.margins: -5 * Theme.s
                                radius: art.radius + 5 * Theme.s
                                color: "transparent"
                                border.width: 4 * Theme.s
                                border.color: Theme.accent
                                visible: tile.on
                            }
                            Column {
                                anchors { top: art.bottom; topMargin: 14 * Theme.s; left: art.left; right: art.right }
                                Text {
                                    width: parent.width
                                    text: tile.item ? tile.item.title : ""
                                    textFormat: Text.PlainText
                                    color: tile.on ? Theme.text : "#d3d5da"
                                    font.pixelSize: 24 * Theme.s
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: !tile.item ? "" : tile.item.kind === "album" ? tile.item.artist || (tile.item.year > 0 ? tile.item.year : "")
                                        : tile.item.count > 0 && tile.item.kind === "playlist" ? Theme.count(tile.item.count, qsTr("song"), qsTr("songs")) : ""
                                    textFormat: Text.PlainText
                                    color: Theme.textDim
                                    font.pixelSize: 20 * Theme.s
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
            Component {
                id: song
                Rectangle {
                    id: row
                    readonly property var item: line.items[line.modelData.at] || ({})
                    readonly property bool plays: root.playingRow >= 0 ? root.playingRow === line.index
                                                  : Music.active && Music.track.id === item.id
                    radius: 14 * Theme.s
                    color: line.current ? Theme.text : "transparent"
                    Item {
                        id: front
                        x: 14 * Theme.s
                        width: 60 * Theme.s
                        height: parent.height
                        Text {
                            anchors.centerIn: parent
                            visible: root.numbers && !row.plays
                            text: row.item.index > 0 ? row.item.index : ""
                            color: line.current ? "#55585f" : Theme.textDim
                            font.pixelSize: 26 * Theme.s
                        }
                        MusicCover {
                            anchors.centerIn: parent
                            visible: !root.numbers && !row.plays
                            width: 58 * Theme.s; height: width; radius: 8 * Theme.s
                            item: root.numbers ? null : row.item
                            pixels: 120
                        }
                        MusicIcon {
                            anchors.centerIn: parent
                            visible: row.plays
                            width: Math.round(34 * Theme.s); height: width
                            kind: Music.paused ? "pause" : "note"
                            color: line.current ? "#b5680a" : Theme.accent
                        }
                    }
                    Text {
                        id: name
                        anchors { left: front.right; leftMargin: 26 * Theme.s; verticalCenter: parent.verticalCenter }
                        width: parent.width * 0.46
                        text: row.item.title || ""
                        textFormat: Text.PlainText
                        color: line.current ? Theme.background : row.plays ? Theme.accent : Theme.text
                        font.pixelSize: 28 * Theme.s
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        anchors { left: name.right; leftMargin: 26 * Theme.s; right: length.left; rightMargin: 26 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: root.numbers ? (row.item.artist !== row.item.albumArtist ? row.item.artist || "" : "")
                            : [row.item.artist, row.item.album].filter(t => t).join(" · ")
                        textFormat: Text.PlainText
                        color: line.current ? "#55585f" : Theme.textDim
                        font.pixelSize: 24 * Theme.s
                        elide: Text.ElideRight
                    }
                    Text {
                        id: length
                        anchors { right: parent.right; rightMargin: 24 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: row.item.durationSec > 0 ? Theme.fmtTime(row.item.durationSec) : ""
                        color: line.current ? "#55585f" : Theme.textDim
                        font.pixelSize: 24 * Theme.s
                    }
                }
            }
        }

        Keys.onPressed: event => {
            const l = root.lines[currentIndex]
            if (!l) return
            const at = l.at + (l.track ? 0 : Math.min(root.column, l.count - 1)), items = root.sections[l.section].items
            const row = i => { currentIndex = i; const n = root.lines[i]; if (!n.track) root.column = Math.min(root.column, n.count - 1) }
            if (event.key === Qt.Key_Down) { if (currentIndex < count - 1) row(currentIndex + 1) }
            else if (event.key === Qt.Key_Up) { if (currentIndex > 0) row(currentIndex - 1); else root.topReached() }
            else if (event.key === Qt.Key_Right) { if (!l.track && root.column < l.count - 1) root.column++ }
            else if (event.key === Qt.Key_Left) { if (!l.track && root.column > 0) root.column--; else root.leftReached() }
            else if (Theme.isSelect(event.key)) root.chosen(items[at], items, at)
            else if (Theme.isMenu(event.key)) root.actionsRequested(items[at], items, at)
            else return
            event.accepted = true
        }
    }
}
