import QtQuick
import QtQuick.Controls
import Reely

// Home: the focused item's backdrop fills the screen, its title and summary
// sit top-left, and the rows live in the lower half.
FocusScope {
    id: root

    signal openItem(var item, bool playDirect)
    signal playItem(var item)
    signal actionsRequested(var item)
    signal serversRequested()
    signal searchRequested()
    property var focusedItem: null

    // Back from watching: the focus goes to what was watched, or when it was
    // watched to the end, to what comes next in that series (in Next Up,
    // usually), once the rows are refreshed. Not after you've moved yourself.
    property var following: null          // {itemId, seriesId, finished, until}
    function follow(item, finished) {
        if (!item) return
        following = { itemId: item.itemId || "", seriesId: item.type === "Episode" ? (item.seriesId || "") : "",
                      finished: finished, until: Date.now() + 30000 }
        Qt.callLater(goToFollowed)
    }
    function stopFollowing() { following = null }
    function goToFollowed() {
        if (!following) return
        if (Date.now() > following.until) { following = null; return }
        const at = Library.home.find(following.itemId, following.seriesId, following.finished)
        if (at.row === undefined) return
        rows.moved = true
        rows.currentIndex = at.row
        rows.positionViewAtIndex(at.row, ListView.Beginning)
        const row = rows.itemAtIndex(at.row)
        if (row) row.select(at.index)
        else Qt.callLater(() => { const r = rows.itemAtIndex(at.row); if (r) r.select(at.index) })
    }

    Component.onCompleted: Library.loadHome()
    StackView.onActivated: rows.forceActiveFocus()

    // Another server: its library instead.
    Connections {
        target: Library
        function onSessionChanged() {
            if (!Library.loggedIn) return
            root.focusedItem = null
            rows.moved = false
            Library.loadHome()
            rows.forceActiveFocus()
        }
    }

    // Up from the first row: the search button (the server button beside it).
    Keys.onUpPressed: searchButton.forceActiveFocus()

    Backdrop {
        anchors.fill: parent
        source: root.focusedItem ? (root.focusedItem.backdropUrl || "") : ""
    }

    // Hero text for the focused item.
    Column {
        x: Theme.margin
        y: 110 * Theme.s
        width: parent.width * 0.45
        spacing: 16 * Theme.s
        opacity: root.focusedItem ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }

        Text {
            width: parent.width
            text: root.focusedItem ? (root.focusedItem.name || "") : ""
            color: Theme.text
            font.pixelSize: 64 * Theme.s
            font.weight: Font.Bold
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: root.focusedItem ? (root.focusedItem.subtitle || "") : ""
            color: Theme.textDim
            font.pixelSize: 28 * Theme.s
            visible: text.length > 0
        }
        Text {
            width: parent.width
            text: root.focusedItem ? (root.focusedItem.overview || "") : ""
            color: Theme.text
            opacity: 0.85
            font.pixelSize: 26 * Theme.s
            lineHeight: 1.15
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
    }

    // Search, left of the server button.
    Rectangle {
        id: searchButton
        objectName: "searchButton"
        anchors { top: serverButton.top; right: serverButton.left; rightMargin: 18 * Theme.s }
        height: 60 * Theme.s
        width: searchRow.implicitWidth + 44 * Theme.s
        radius: height / 2
        color: activeFocus ? Theme.text : "#66000000"
        border.width: activeFocus ? 0 : 1
        border.color: "#33ffffff"
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        scale: activeFocus ? 1.06 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast } }

        Row {
            id: searchRow
            anchors.centerIn: parent
            spacing: 12 * Theme.s
            Item {   // a magnifying glass
                width: 26 * Theme.s; height: width
                anchors.verticalCenter: parent.verticalCenter
                readonly property color ink: searchButton.activeFocus ? Theme.background : Theme.text
                Rectangle { width: parent.width * 0.7; height: width; radius: width / 2; color: "transparent"
                            border.width: 3 * Theme.s; border.color: parent.ink }
                Rectangle { x: parent.width * 0.58; y: parent.height * 0.68; width: parent.width * 0.42; height: 3 * Theme.s
                            radius: height / 2; color: parent.ink; rotation: 45; transformOrigin: Item.Left }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Search")
                color: searchButton.activeFocus ? Theme.background : Theme.text
                font.pixelSize: 24 * Theme.s
                font.weight: Font.DemiBold
            }
        }

        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) root.searchRequested()
            else if (event.key === Qt.Key_Right) serverButton.forceActiveFocus()
            else if (event.key === Qt.Key_Down || Theme.isBack(event.key)) rows.forceActiveFocus()
            else if (event.key === Qt.Key_Left || event.key === Qt.Key_Up) { }
            else return
            event.accepted = true
        }
    }

    // The server in use, top right; Select lists the servers (switch, add).
    Rectangle {
        id: serverButton
        objectName: "serverButton"
        anchors { top: parent.top; right: parent.right; topMargin: 56 * Theme.s; rightMargin: Theme.margin }
        height: 60 * Theme.s
        width: serverRow.implicitWidth + 44 * Theme.s
        radius: height / 2
        color: activeFocus ? Theme.text : "#66000000"
        border.width: activeFocus ? 0 : 1
        border.color: "#33ffffff"
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        scale: activeFocus ? 1.06 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast } }

        Row {
            id: serverRow
            anchors.centerIn: parent
            spacing: 14 * Theme.s
            // a small server: two stacked units with a light each
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3 * Theme.s
                Repeater {
                    model: 2
                    Rectangle {
                        width: 26 * Theme.s; height: 10 * Theme.s; radius: 3 * Theme.s
                        color: "transparent"
                        border.width: 2 * Theme.s
                        border.color: serverButton.activeFocus ? Theme.background : Theme.text
                        Rectangle {
                            anchors { right: parent.right; rightMargin: 5 * Theme.s; verticalCenter: parent.verticalCenter }
                            width: 3 * Theme.s; height: width; radius: width / 2
                            color: serverButton.activeFocus ? Theme.background : Theme.accent
                        }
                    }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: Library.serverName || qsTr("Servers")
                color: serverButton.activeFocus ? Theme.background : Theme.text
                font.pixelSize: 24 * Theme.s
                font.weight: Font.DemiBold
            }
        }

        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) root.serversRequested()
            else if (event.key === Qt.Key_Left) searchButton.forceActiveFocus()
            else if (event.key === Qt.Key_Down || Theme.isBack(event.key)) rows.forceActiveFocus()
            else if (event.key === Qt.Key_Right || event.key === Qt.Key_Up) { }
            else return
            event.accepted = true
        }
    }

    ListView {
        id: rows
        objectName: "homeRows"
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: parent.height * 0.52
        model: Library.home
        focus: true
        clip: false
        spacing: 10 * Theme.s

        // The current row always sits at the top of the rows area.
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds

        // Rows arrive asynchronously, in any order. Until you move, the
        // first row (Continue Watching) is selected, even if a row below it
        // happened to arrive first.
        property bool moved: false
        Keys.onPressed: event => { if (event.key === Qt.Key_Up || event.key === Qt.Key_Down) moved = true }
        onCountChanged: {
            if (count > 0 && (currentIndex < 0 || !moved)) currentIndex = 0
            Qt.callLater(root.goToFollowed)
        }

        delegate: MediaRow {
            width: rows.width
            title: model.title
            items: model.items
            landscape: model.landscape
            focus: ListView.isCurrentItem
            opacity: ListView.isCurrentItem ? 1 : 0.55
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
            onItemFocused: item => root.focusedItem = item
            onItemActivated: item => root.openItem(item, model.playDirect)
            onItemPlay: item => root.playItem(item)
            onItemMenu: item => root.actionsRequested(item)
            onRefreshed: Qt.callLater(root.goToFollowed)
        }
    }

    Text {
        anchors.centerIn: parent
        visible: rows.count === 0
        text: qsTr("Loading your library…")
        color: Theme.textDim
        font.pixelSize: 30 * Theme.s
    }
}
