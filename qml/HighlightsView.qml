import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import Reely

// One highlights app, Apple TV style: one shelf per day ("Today",
// "Yesterday", ...), each a horizontally scrolling row of landscape cards.
// Focus scales the card up and lifts it with a soft shadow; the matchup
// slides in underneath. Scores are never shown - every card is just
// "Team A vs Team B".
FocusScope {
    id: root

    property string title
    property var model: null

    signal playRequested(var entry)

    // ---- One shelf per day -------------------------------------------------
    // Rebuilt whenever the model resets (a refresh). Same-count refreshes
    // reset the model too, so modelReset alone covers everything.
    property var sections: []

    function regroup() {
        const out = []
        if (!root.model)
            return out
        const byDate = {}
        for (let i = 0; i < root.model.count; ++i) {
            const e = root.model.get(i)
            let sec = byDate[e.dateStr]
            if (!sec) {
                sec = { date: e.dateStr, games: [] }
                byDate[e.dateStr] = sec
                out.push(sec)
            }
            sec.games.push(e)
        }
        return out
    }

    function relDate(dateStr) {
        const today = Qt.formatDate(new Date(), "ddd d MMM")
        const yesterday = Qt.formatDate(new Date(Date.now() - 86400000), "ddd d MMM")
        if (dateStr === today) return qsTr("Today")
        if (dateStr === yesterday) return qsTr("Yesterday")
        return dateStr
    }

    Connections {
        target: root.model
        function onModelReset() { root.sections = root.regroup() }
        // Cleared while loading; afterwards the list as it now is (a failed
        // refresh keeps the games listed before, without a model reset).
        function onLoadingChanged() { root.sections = root.model.loading ? [] : root.regroup() }
    }
    Component.onCompleted: root.sections = root.regroup()

    StackView.onActivated: {
        rows.forceActiveFocus()
        Highlights.refresh()
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: root.title
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }

    // ---- The shelves ---------------------------------------------------------

    ListView {
        id: rows
        anchors {
            left: parent.left; right: parent.right
            top: heading.bottom; topMargin: 40 * Theme.s
            bottom: parent.bottom
            leftMargin: Theme.margin; rightMargin: Theme.margin
        }
        model: root.sections
        focus: true
        spacing: 44 * Theme.s
        clip: true

        // the focused shelf sits at the top, Apple TV style
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds

        delegate: FocusScope {
            id: shelf
            required property var modelData
            focus: ListView.isCurrentItem
            width: rows.width
            height: shelfHeader.height + 20 * Theme.s + Theme.landscapeHeight + 78 * Theme.s

            Text {
                id: shelfHeader
                text: root.relDate(shelf.modelData.date)
                color: shelf.activeFocus ? Theme.text : Theme.textDim
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
                Behavior on color { ColorAnimation { duration: Theme.fast } }
            }

            ListView {
                id: games
                anchors { top: shelfHeader.bottom; topMargin: 20 * Theme.s; left: parent.left; right: parent.right }
                height: Theme.landscapeHeight + 78 * Theme.s
                orientation: ListView.Horizontal
                spacing: 32 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                keyNavigationWraps: true

                // the selection stays at the left edge; the row scrolls under it
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: 0
                preferredHighlightEnd: Theme.landscapeWidth
                highlightMoveDuration: Theme.normal
                highlightMoveVelocity: -1
                boundsBehavior: Flickable.StopAtBounds
                cacheBuffer: 1600 * Theme.s

                model: shelf.modelData.games

                delegate: GameCard {
                    game: modelData
                    focused: games.activeFocus && ListView.isCurrentItem
                }

                Keys.onPressed: event => {
                    const g = model[currentIndex]
                    if ((Theme.isSelect(event.key) || Theme.isPlayPause(event.key)) && g) {
                        root.playRequested(g)
                    } else return
                    event.accepted = true
                }
            }
        }
    }

    // ---- A landscape thumbnail card -------------------------------------------

    component GameCard: Item {
        id: card

        property var game: null
        property bool focused: false

        width: Theme.landscapeWidth
        height: Theme.landscapeHeight
        z: focused ? 2 : 0
        // Grows from its left edge: the focused card is always the first one
        // in view, and growing from the centre pushed it past the row's
        // clipped edge (its left side and caption were cut off).
        transformOrigin: Item.Left
        scale: focused ? 1.08 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

        // soft shadow under the focused card
        Rectangle {
            id: shadowSource
            anchors.fill: art
            radius: art.radius
            color: "black"
            layer.enabled: shadow.visible
            visible: false
        }
        MultiEffect {
            id: shadow
            anchors.fill: shadowSource
            source: shadowSource
            shadowEnabled: true
            shadowBlur: 1.0
            shadowVerticalOffset: 16 * Theme.s
            shadowColor: "#cc000000"
            opacity: card.focused ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }

        Rectangle {
            id: art
            anchors.fill: parent
            radius: 14 * Theme.s
            color: Theme.surface
            clip: true

            Image {
                id: img
                anchors.fill: parent
                source: card.game ? card.game.thumbUrl : ""
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                sourceSize.width: 640
            }
            // fallback when the thumbnail is missing: the matchup on the surface
            Text {
                anchors.fill: parent
                anchors.margins: 20 * Theme.s
                visible: img.status !== Image.Ready
                text: card.game ? card.game.title : ""
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        // the matchup, under the focused card only
        Text {
            anchors { top: art.bottom; topMargin: 16 * Theme.s; left: art.left; right: art.right }
            text: {
                if (!card.game) return ""
                return card.game.durationSec > 0
                    ? card.game.title + "   \u00b7   " + Theme.fmtDuration(card.game.durationSec)
                    : card.game.title
            }
            color: Theme.text
            font.pixelSize: 22 * Theme.s
            elide: Text.ElideRight
            opacity: card.focused ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
        }
    }

    // ---- States ---------------------------------------------------------------

    Text {
        anchors.centerIn: parent
        visible: root.model && root.model.loading
        text: qsTr("Loading\u2026")
        color: Theme.textDim
        font.pixelSize: 30 * Theme.s
    }
    Column {
        anchors.centerIn: parent
        spacing: 16 * Theme.s
        visible: root.model && !root.model.loading && root.model.count === 0
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("No highlights in the last days")
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
        }
        // Why, when something went wrong (no network, yt-dlp failing).
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, root.width - 2 * Theme.margin)
            visible: text.length > 0
            text: Highlights.statusText
            color: Theme.textDim
            opacity: 0.7
            font.pixelSize: 20 * Theme.s
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }
}
