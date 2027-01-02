import QtQuick
import Reely

// A titled horizontal row of cards. Focus stays at the left edge and the
// row scrolls under it, so your eye never has to chase the selection.
FocusScope {
    id: row

    property alias items: list.model
    property string title
    property bool landscape: false

    signal itemFocused(var item)
    signal itemActivated(var item)
    signal itemPlay(var item)
    signal itemMenu(var item)
    // Its items were loaded again (after watching something).
    signal refreshed()

    function select(index) {
        if (index < 0 || index >= list.count) return
        list.currentIndex = index
        list.positionViewAtIndex(index, ListView.Beginning)
        if (list.activeFocus) row.itemFocused(row.current())
    }

    readonly property real cardHeight: landscape ? Theme.landscapeHeight : Theme.posterHeight
    height: header.height + 20 * Theme.s + cardHeight + 70 * Theme.s

    function current() { return list.model ? list.model.get(list.currentIndex) : null }

    Text {
        id: header
        x: Theme.margin
        text: row.title
        color: row.activeFocus ? Theme.text : Theme.textDim
        font.pixelSize: 30 * Theme.s
        font.weight: Font.DemiBold
        Behavior on color { ColorAnimation { duration: Theme.fast } }
    }

    ListView {
        id: list
        y: header.height + 20 * Theme.s
        width: parent.width
        height: row.cardHeight + 70 * Theme.s
        orientation: ListView.Horizontal
        focus: true
        spacing: 32 * Theme.s
        cacheBuffer: 1600 * Theme.s

        // Selection pinned near the left margin.
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: Theme.margin
        preferredHighlightEnd: Theme.margin + (row.landscape ? Theme.landscapeWidth : Theme.posterWidth)
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds

        delegate: PosterCard {
            landscape: row.landscape
            focused: list.activeFocus && ListView.isCurrentItem
            imageUrl: row.landscape ? model.thumbUrl : model.posterUrl
            title: model.name
            caption: row.landscape && model.subtitle ? model.subtitle : model.name
            progress: model.progress
            played: model.played
        }

        onCurrentIndexChanged: if (activeFocus) row.itemFocused(row.current())
        onActiveFocusChanged: if (activeFocus) row.itemFocused(row.current())

        Keys.onPressed: event => {
            const it = row.current()
            if (Theme.isSelect(event.key)) row.itemActivated(it)
            else if (Theme.isMenu(event.key)) row.itemMenu(it)
            else if (Theme.isPlayPause(event.key)) row.itemPlay(it)
            else return
            event.accepted = true
        }

        // A refresh that changes the list (e.g. an item finished and left
        // Continue Watching) resets the model: stay on the same item if it's
        // still there, otherwise at the same position.
        property string keepId: ""
        property int keepIndex: 0
        Connections {
            target: list.model
            function onModelAboutToBeReset() {
                const it = row.current()
                list.keepId = it ? (it.itemId || "") : ""
                list.keepIndex = list.currentIndex
            }
            function onModelReset() {
                const i = list.keepId ? list.model.indexOf(list.keepId) : -1
                list.currentIndex = i >= 0 ? i : Math.min(list.keepIndex, list.count - 1)
                list.positionViewAtIndex(list.currentIndex, ListView.Beginning)
                if (list.activeFocus) row.itemFocused(row.current())
                row.refreshed()
            }
        }
    }
}
