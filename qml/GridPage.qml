import QtQuick
import QtQuick.Controls
import Reely

// A full library, or all episodes of a series, as a grid.
FocusScope {
    id: root

    property string title
    property string backdropUrl
    property bool landscape: false   // landscape cards (no longer used for episodes)
    property var model: null       // ItemListModel, owned by this page

    signal openItem(var item)
    signal playItem(var item)
    signal actionsRequested(var item)

    StackView.onActivated: grid.forceActiveFocus()

    Backdrop {
        anchors.fill: parent
        source: root.backdropUrl
        opacity: 0.6
    }

    Text {
        id: heading
        x: Theme.margin
        y: 70 * Theme.s
        text: root.title
        color: Theme.text
        font.pixelSize: 52 * Theme.s
        font.weight: Font.Bold
    }

    Text {
        id: focusedCaption
        anchors { left: heading.left; top: heading.bottom; topMargin: 8 * Theme.s }
        text: {
            const n = root.model ? root.model.count : 0 // re-evaluate when items arrive
            // get() returns {} while nothing is selected yet (currentIndex -1).
            const it = n > 0 && grid.currentIndex >= 0 ? root.model.get(grid.currentIndex) : null
            if (!it || !it.itemId) return ""
            // Episodes carry their own "S1:E3 · Title"; others: "Title · 2016".
            if (it.type === "Episode") return it.subtitle
            return it.productionYear > 0 ? it.name + "  ·  " + it.productionYear : it.name
        }
        color: Theme.textDim
        font.pixelSize: 26 * Theme.s
    }

    GridView {
        id: grid
        anchors {
            fill: parent
            topMargin: 210 * Theme.s
            leftMargin: Theme.margin - 20 * Theme.s
            rightMargin: Theme.margin - 20 * Theme.s
        }
        model: root.model
        focus: true
        clip: true
        cellWidth: (root.landscape ? Theme.landscapeWidth : Theme.posterWidth) + 40 * Theme.s
        cellHeight: (root.landscape ? Theme.landscapeHeight : Theme.posterHeight) + 80 * Theme.s
        cacheBuffer: 2000 * Theme.s
        highlightRangeMode: GridView.ApplyRange
        preferredHighlightBegin: 40 * Theme.s
        preferredHighlightEnd: height - cellHeight
        highlightMoveDuration: Theme.normal
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: cell
            width: grid.cellWidth
            height: grid.cellHeight
            PosterCard {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -20 * Theme.s
                landscape: root.landscape
                focused: grid.activeFocus && cell.GridView.isCurrentItem
                imageUrl: root.landscape ? model.thumbUrl : model.posterUrl
                title: model.name
                caption: root.landscape ? model.subtitle : model.name
                progress: model.progress
                played: model.played
            }
        }

        Keys.onPressed: event => {
            const it = root.model ? root.model.get(currentIndex) : null
            if (!it || !it.itemId) return
            if (Theme.isSelect(event.key)) root.openItem(it)
            else if (Theme.isMenu(event.key)) root.actionsRequested(it)
            else if (Theme.isPlayPause(event.key) && it.playable) root.playItem(it)
            else return
            event.accepted = true
        }
    }

    Text {
        anchors.centerIn: parent
        visible: root.model && root.model.loading
        text: qsTr("Loading…")
        color: Theme.textDim
        font.pixelSize: 30 * Theme.s
    }
}
