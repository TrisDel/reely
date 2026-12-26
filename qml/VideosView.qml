import QtQuick
import QtQuick.Controls
import Reely

// The pages of a video app (YouTube, ...): buttons on top, rows of videos
// below. page:
//   "home"      new from the followed channels, Continue watching, Watch later
//   "channels"  a row per followed channel
//   "later"     Watch later
//   "channel"   one channel (channelId, channelName)
FocusScope {
    id: root
    objectName: "videos"

    property string app: ""
    property string page: "home"
    property string channelId: ""
    property string channelName: ""

    signal playRequested(var video)
    signal actionsRequested(var video)
    signal searchRequested()
    signal pageRequested(string page)

    property var rows: []
    property bool waiting: page === "channel"      // for the channel's answer
    property string problem: ""
    property var channelVideos: []

    property bool followed: false
    readonly property bool busy: Videos.refreshing || (page === "home" && loadingHome)
    property bool loadingHome: false

    readonly property var buttons: page === "home"
        ? [{ key: "search", label: qsTr("Search") }, { key: "channels", label: qsTr("Channels you follow") },
           { key: "later", label: qsTr("Watch later") }]
        : page === "channel" ? [{ key: "follow", label: followed ? qsTr("Following") : qsTr("Follow") }] : []

    // The rows as they now are. Only taken over when they differ, with the
    // focus kept on the same video: a refresh never moves what you're on.
    function reload() {
        followed = Videos.isFollowed(app, channelId)
        loadingHome = page === "home" && Videos.homeLoading(app)
        if (page === "home") problem = Videos.homeError(app)
        let now
        if (page === "channels") now = Videos.channelRows(app)
        else if (page === "later") now = Videos.laterRows(app)
        else if (page === "channel") {
            now = []
            const all = Videos.withProgress(channelVideos)
            // Shelves of ten: quicker to look through than one long row.
            for (let i = 0; i < all.length; i += 10)
                now.push({ id: "part" + i, title: i === 0 ? qsTr("Newest") : qsTr("Older"), videos: all.slice(i, i + 10) })
        } else now = Videos.homeRows(app)
        if (JSON.stringify(now) === JSON.stringify(rows)) return
        const row = rows[list.currentIndex], shelf = list.currentItem
        const keepRow = row ? row.id : "", at = shelf ? shelf.index : 0
        const keepVideo = row && row.videos[at] ? row.videos[at].key : ""
        const inRows = list.activeFocus
        rows = now
        let r = now.findIndex(x => x.id === keepRow)
        if (r < 0) r = Math.min(Math.max(list.currentIndex, 0), now.length - 1)
        if (r >= 0) {
            list.currentIndex = r
            list.positionViewAtIndex(r, ListView.Beginning)
            const v = now[r].videos.findIndex(x => x.key === keepVideo)
            if (list.currentItem) list.currentItem.goTo(v >= 0 ? v : Math.min(at, now[r].videos.length - 1))
        }
        if (inRows && now.length === 0) bar.forceActiveFocus()
    }

    Connections {
        target: Videos
        function onChanged() { root.reload() }
        function onChannelLoaded(app, id, videos, error) {
            if (root.page !== "channel" || app !== root.app || id !== root.channelId) return
            root.waiting = false
            root.problem = error
            root.channelVideos = videos
            root.reload()
            if (bar.activeFocus && !root.touched && root.rows.length > 0) list.forceActiveFocus()
        }
    }
    property bool touched: false        // a key was pressed here: leave the focus alone

    Component.onCompleted: {
        reload()
        if (page === "channel") Videos.openChannel(app, channelId)
    }
    StackView.onActivated: {
        reload()
        Videos.refresh(app)
        if (rows.length > 0 && (page !== "home" || !entered)) list.forceActiveFocus()
        else if (!activeFocus) (bar.count > 0 && (rows.length === 0 || lastOnTop) ? bar : list).forceActiveFocus()
        else if (rows.length === 0) bar.forceActiveFocus()
        entered = true
    }
    property bool entered: false
    property bool lastOnTop: false

    Keys.onPressed: event => { touched = true }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        width: parent.width - 2 * Theme.margin
        text: root.page === "channels" ? qsTr("Channels you follow") : root.page === "later" ? qsTr("Watch later")
            : root.page === "channel" ? root.channelName : Videos.appName(root.app)
        color: Theme.text
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }

    ListView {
        id: bar
        anchors { left: parent.left; leftMargin: Theme.margin; right: parent.right; top: heading.bottom; topMargin: 26 * Theme.s }
        height: count > 0 ? 68 * Theme.s : 0
        orientation: ListView.Horizontal
        spacing: 20 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        focus: true
        model: root.buttons.length
        onActiveFocusChanged: if (activeFocus) root.lastOnTop = true
        delegate: Rectangle {
            required property int index
            readonly property bool on: bar.activeFocus && ListView.isCurrentItem
            width: name.implicitWidth + 64 * Theme.s
            height: bar.height
            radius: height / 2
            color: on ? Theme.text : Theme.surface
            Text {
                id: name
                anchors.centerIn: parent
                text: root.buttons[parent.index] ? root.buttons[parent.index].label : ""
                color: parent.on ? Theme.background : Theme.text
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down && root.rows.length > 0) {
                list.forceActiveFocus()
            } else if (Theme.isSelect(event.key)) {
                const key = root.buttons[currentIndex].key
                if (key === "search") root.searchRequested()
                else if (key === "follow") Videos.setFollowed(root.app, root.channelId, root.channelName, !root.followed)
                else root.pageRequested(key)
            } else return
            root.touched = true
            event.accepted = true
        }
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 34 * Theme.s; bottom: parent.bottom }
        model: root.rows
        clip: true
        interactive: false
        spacing: 26 * Theme.s
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0
        preferredHighlightEnd: 1
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        onActiveFocusChanged: if (activeFocus) root.lastOnTop = false

        delegate: FocusScope {
            id: shelf
            required property var modelData
            readonly property int index: cards.currentIndex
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
                height: Theme.landscapeHeight + 100 * Theme.s
                orientation: ListView.Horizontal
                spacing: 36 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true
                highlightRangeMode: ListView.StrictlyEnforceRange
                preferredHighlightBegin: Theme.margin
                preferredHighlightEnd: Theme.margin + Theme.landscapeWidth
                highlightMoveDuration: Theme.normal
                highlightMoveVelocity: -1
                cacheBuffer: 1600 * Theme.s
                model: shelf.modelData.videos
                delegate: VideoCard {
                    required property var modelData
                    y: 8 * Theme.s
                    video: modelData
                    focused: cards.activeFocus && ListView.isCurrentItem
                }
                Keys.onPressed: event => {
                    const v = shelf.modelData.videos[currentIndex]
                    if (v && (Theme.isSelect(event.key) || Theme.isPlayPause(event.key))) root.playRequested(v)
                    else if (v && Theme.isMenu(event.key)) root.actionsRequested(v)
                    else return
                    event.accepted = true
                }
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Up && currentIndex === 0 && bar.count > 0) bar.forceActiveFocus()
            else if (event.key === Qt.Key_Up && currentIndex > 0) currentIndex--
            else if (event.key === Qt.Key_Down && currentIndex < count - 1) currentIndex++
            else return
            event.accepted = true
        }
        keyNavigationEnabled: false
    }

    // Nothing to show (yet), and why.
    Column {
        anchors.centerIn: parent
        width: 1100 * Theme.s
        spacing: 18 * Theme.s
        visible: root.rows.length === 0
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: root.waiting || (root.busy && root.page !== "later") ? qsTr("Loading…")
                : root.problem || (root.page !== "later" && Videos.error) ? (root.problem || Videos.error)
                : root.page === "later" ? qsTr("Nothing here yet")
                : root.page === "channel" ? qsTr("This channel has no videos")
                : qsTr("Nothing here yet")
            color: Theme.text
            font.pixelSize: 34 * Theme.s
            font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            visible: !root.waiting && !root.busy && !root.problem && root.page !== "channel"
            text: root.page === "later" ? qsTr("Hold OK on a video to save it for later.")
                : qsTr("Search for something, then hold OK on a video to follow its channel. New videos from the channels you follow show up here.")
            color: Theme.textDim
            font.pixelSize: 28 * Theme.s
        }
    }
}
