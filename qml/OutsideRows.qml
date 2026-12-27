import QtQuick
import Reely

// The rows of an app from outside reely: tall pictures (posters) or wide
// ones (videos), each row what its first card is. rows: [{id, title, videos}].
FocusScope {
    id: root

    property var rows: []
    readonly property int count: rows.length

    signal chosen(var video)
    signal actionsRequested(var video)
    signal leftUp()                        // up from the first row

    // Other rows, or the same with more watched: the focus stays on the same
    // card if it's still there.
    function show(now) {
        if (JSON.stringify(now) === JSON.stringify(rows)) return
        const row = rows[list.currentIndex], at = list.currentItem ? list.currentItem.index : 0
        const keepRow = row ? row.id : "", keepVideo = row && row.videos[at] ? row.videos[at].key : ""
        const wasIn = list.activeFocus
        rows = now
        let r = now.findIndex(x => x.id === keepRow)
        if (r < 0) r = Math.min(Math.max(list.currentIndex, 0), now.length - 1)
        if (r < 0) { if (wasIn) leftUp(); return }
        list.currentIndex = r
        list.positionViewAtIndex(r, ListView.Beginning)
        const v = now[r].videos.findIndex(x => x.key === keepVideo)
        if (list.currentItem) list.currentItem.goTo(v >= 0 ? v : Math.min(at, now[r].videos.length - 1))
    }

    ListView {
        id: list
        anchors.fill: parent
        focus: true
        model: root.rows
        clip: true
        interactive: false
        keyNavigationEnabled: false
        spacing: 26 * Theme.s
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1

        delegate: FocusScope {
            id: shelf
            required property var modelData
            readonly property int index: cards.currentIndex
            readonly property bool tall: modelData.videos[0].shape === "poster"
            readonly property bool square: modelData.videos[0].shape === "square"
            readonly property real cardWidth: tall ? Theme.posterWidth : square ? Theme.squareSize : Theme.landscapeWidth
            readonly property real cardHeight: tall ? Theme.posterHeight + 50 * Theme.s : square ? Theme.squareSize + 84 * Theme.s : Theme.landscapeHeight + 84 * Theme.s
            function goTo(i) { cards.currentIndex = i; cards.positionViewAtIndex(i, ListView.Beginning) }
            focus: ListView.isCurrentItem
            width: list.width
            height: title.height + 22 * Theme.s + cards.height

            Text {
                id: title
                x: Theme.margin
                text: shelf.modelData.title
                color: shelf.activeFocus ? Theme.text : Theme.textDim
                textFormat: Text.PlainText
                font.pixelSize: 30 * Theme.s
                font.weight: Font.DemiBold
            }
            ListView {
                id: cards
                anchors { top: title.bottom; topMargin: 22 * Theme.s; left: parent.left; right: parent.right }
                height: shelf.cardHeight + 34 * Theme.s
                orientation: ListView.Horizontal
                spacing: (shelf.tall ? 28 : 36) * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: Theme.margin
                preferredHighlightEnd: Theme.margin + shelf.cardWidth
                highlightMoveDuration: Theme.normal
                highlightMoveVelocity: -1
                cacheBuffer: 1600 * Theme.s
                model: shelf.modelData.videos
                delegate: Item {
                    id: cell
                    required property var modelData
                    readonly property bool on: cards.activeFocus && ListView.isCurrentItem
                    width: shelf.cardWidth
                    height: cards.height
                    z: on ? 2 : 0
                    Loader {
                        y: (shelf.tall ? 14 : 8) * Theme.s
                        sourceComponent: shelf.tall ? poster : wide
                    }
                    Component {
                        id: poster
                        PosterCard {
                            focused: cell.on
                            imageUrl: cell.modelData.thumbUrl
                            title: cell.modelData.title
                            progress: cell.modelData.progress || 0
                            alwaysShowCaption: true
                        }
                    }
                    Component { id: wide; VideoCard { video: cell.modelData; focused: cell.on } }
                }
                Keys.onPressed: event => {
                    const v = shelf.modelData.videos[currentIndex]
                    if (v && (Theme.isSelect(event.key) || Theme.isPlayPause(event.key))) root.chosen(v)
                    else if (v && Theme.isMenu(event.key)) root.actionsRequested(v)
                    else return
                    event.accepted = true
                }
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Up && currentIndex <= 0) root.leftUp()
            else if (event.key === Qt.Key_Up) currentIndex--
            else if (event.key === Qt.Key_Down && currentIndex < count - 1) currentIndex++
            else return
            event.accepted = true
        }
    }
}
