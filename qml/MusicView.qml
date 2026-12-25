import QtQuick
import QtQuick.Controls
import Reely

// The music pages. page:
//   "home"                         Albums, Artists, Songs, Playlists, Search
//   "album", "artist", "playlist"  one of them (item)
//   "search"                       with the keyboard; the phone types too
//   "queue"                        what plays and what comes
FocusScope {
    id: root
    objectName: "music"

    property string page: "home"
    property var item: null

    signal pageRequested(string page, var item)
    signal nowRequested()
    signal serverRequested()
    signal actionsRequested(var item, var list, int index)

    property var sections: []
    property string problem: ""
    property bool waiting: true
    property int ticket: -1
    property string tab: "albums"
    property bool showNow: false
    property bool inList: false
    readonly property bool detail: page === "album" || page === "artist" || page === "playlist"

    function load() {
        if (page === "queue") {
            sections = [{ title: "", items: Music.queue }]
            waiting = false
            Qt.callLater(() => list.goToRow(Music.index))
            return
        }
        if (page === "search") {
            if (text.trim() === "") { sections = []; waiting = false; return }
            waiting = true
            ticket = Music.load("search", text.trim())
            return
        }
        waiting = true
        ticket = Music.load(page === "home" ? tab : page, item ? item.id : "")
    }
    Connections {
        target: Music
        function onLoaded(ticket, sections, error) {
            if (ticket !== root.ticket) return
            root.waiting = false
            root.problem = error
            root.sections = sections
            if (root.page === "search") Qt.callLater(root.showResults)
        }
        function onServerSwitched() {     // other music
            if (root.page !== "home") return
            root.sections = []
            root.load()
        }
        function onQueueChanged() {
            if (root.page !== "queue") return
            const at = list.activeFocus
            root.load()
            if (at && Music.queue.length === 0) root.forceActiveFocus()
        }
    }
    Component.onCompleted: load()

    StackView.onActivated: {
        if (page === "home") {
            const key = bar.count > 0 ? buttons[bar.currentIndex].key : tab
            showNow = Music.active
            bar.currentIndex = Math.max(0, buttons.findIndex(b => b.key === key))
        }
        if (page === "search") { Music.searchOpen = true; if (!inList) Music.searchActive = true }
        if (server.activeFocus) { }              // back from its menu
        else if (inList && !list.empty) list.forceActiveFocus()
        else if (page === "search") keys.forceActiveFocus()
        else if (page === "queue") list.forceActiveFocus()
        else bar.forceActiveFocus()
        if (straight) { straight = false; submit() }
    }
    StackView.onDeactivated: leaveSearch()
    Component.onDestruction: leaveSearch()
    function leaveSearch() { if (page === "search") { Music.searchActive = false; Music.searchOpen = false } }

    function choose(it, items, index) {
        if (page === "queue") Music.jumpTo(index)
        else if (it.kind === "track") { Music.play(items, index); if (page !== "search") root.nowRequested() }
        else root.pageRequested(it.kind, it)
    }

    // ---- searching (as in SearchView) -------------------------------------
    property string text: ""
    readonly property bool takesText: page === "search" && !list.activeFocus   // see RemoteInput
    property bool submitted: false
    property bool wantResults: false
    onTextChanged: { Music.searchText = text; pause.restart() }
    Timer { id: pause; interval: 350; onTriggered: root.load() }
    function type(s) { wantResults = false; text = (text + s).replace(/^\s+/, "") }
    function typing() { submitted = false; if (page === "search") Music.searchActive = true }
    function showResults() {
        if (!wantResults || waiting || pause.running) return
        wantResults = false
        if (list.empty) typing()
        else list.forceActiveFocus()
    }
    Connections {
        target: Music
        enabled: root.page === "search"
        function onSearchSubmitted() { root.submit() }
    }
    property bool straight: false     // opened with a text: to its results
    function submit() {
        submitted = true
        wantResults = true
        Music.searchActive = false
        if (pause.running) { pause.stop(); load() }
        showResults()
    }
    Keys.onPressed: event => {
        if (page !== "search") return
        if (event.key === Qt.Key_Backspace) text = text.slice(0, -1)
        else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            if (submitted) { submitted = false; text = "" }
            type(event.text.toLowerCase())
        } else if (Theme.isBack(event.key) && list.activeFocus) keys.forceActiveFocus()
        else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the top -----------------------------------------------------------
    MusicCover {
        id: cover
        visible: root.detail
        x: Theme.margin
        y: 64 * Theme.s
        width: 280 * Theme.s; height: width
        item: root.detail ? root.item : null
    }
    Text {
        id: heading
        x: root.detail ? cover.x + cover.width + 44 * Theme.s : Theme.margin
        y: root.detail ? 84 * Theme.s : 64 * Theme.s
        width: parent.width - x - Theme.margin
        visible: root.page !== "search"
        text: root.detail ? root.item.title : root.page === "queue" ? qsTr("Queue") : qsTr("Music")
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        id: about
        anchors { left: heading.left; right: heading.right; top: heading.bottom; topMargin: 8 * Theme.s }
        visible: root.detail
        text: {
            if (!root.detail) return ""
            const items = root.sections.length > 0 ? root.sections[0].items : []
            let sec = 0
            for (const t of items) sec += t.durationSec || 0
            const n = items.length === 0 ? "" : root.page === "artist" ? Theme.count(items.length, qsTr("album"), qsTr("albums"))
                                              : Theme.count(items.length, qsTr("song"), qsTr("songs"))
            return [root.item.artist, root.item.year > 0 ? root.item.year : "", n, sec >= 60 ? Theme.fmtDuration(sec) : ""].filter(t => t).join(" · ")
        }
        textFormat: Text.PlainText
        color: Theme.textDim
        elide: Text.ElideRight
        font.pixelSize: 28 * Theme.s
    }

    readonly property var buttons: page === "home"
        ? [{ key: "albums", label: qsTr("Albums") }, { key: "artists", label: qsTr("Artists") }, { key: "songs", label: qsTr("Songs") },
           { key: "playlists", label: qsTr("Playlists") }, { key: "search", label: qsTr("Search") }]
              .concat(showNow ? [{ key: "now", label: qsTr("Now playing") }] : [])
        : detail ? [{ key: "play", label: qsTr("Play") }, { key: "shuffle", label: qsTr("Shuffle") }, { key: "last", label: qsTr("Add to queue") }] : []
    ListView {
        id: bar
        anchors { left: heading.left; right: parent.right }
        y: root.detail ? cover.y + cover.height - height - 14 * Theme.s : heading.y + heading.height + 26 * Theme.s
        visible: count > 0
        height: 68 * Theme.s
        orientation: ListView.Horizontal
        spacing: 20 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        focus: true
        model: root.buttons
        onActiveFocusChanged: if (activeFocus) root.inList = false
        onCurrentIndexChanged: if (activeFocus && root.page === "home") tabTimer.restart()
        Timer {
            id: tabTimer
            interval: 220
            onTriggered: {
                const key = root.buttons[bar.currentIndex] ? root.buttons[bar.currentIndex].key : ""
                if (["albums", "artists", "songs", "playlists"].indexOf(key) < 0 || key === root.tab) return
                root.tab = key
                root.sections = []
                root.load()
            }
        }
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: bar.activeFocus && ListView.isCurrentItem
            readonly property bool chosen: root.page === "home" && modelData.key === root.tab
            width: label.implicitWidth + 60 * Theme.s
            height: bar.height
            radius: height / 2
            color: on ? Theme.text : chosen ? "#33363f" : Theme.surface
            Text {
                id: label
                anchors.centerIn: parent
                text: parent.modelData.label
                color: parent.on ? Theme.background : Theme.text
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Keys.onPressed: event => {
            const key = root.buttons[currentIndex] ? root.buttons[currentIndex].key : ""
            if (event.key === Qt.Key_Down) { if (!list.empty) list.forceActiveFocus() }
            else if (event.key === Qt.Key_Up && server.visible) server.forceActiveFocus()
            else if (Theme.isSelect(event.key)) {
                if (key === "search") root.pageRequested("search", null)
                else if (key === "now") root.nowRequested()
                else if (root.detail) {
                    Music.playAll(root.item, key)
                    if (key !== "last") root.nowRequested()
                } else if (!list.empty) list.forceActiveFocus()
            } else return
            event.accepted = true
        }
    }

    // Which server the music comes from; only when there's a choice.
    Rectangle {
        id: server
        readonly property bool on: activeFocus
        visible: root.page === "home" && Music.servers.length > 1
        onVisibleChanged: if (!visible && activeFocus) bar.forceActiveFocus()
        anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: heading.verticalCenter }
        width: serverName.width + 128 * Theme.s
        height: 60 * Theme.s
        radius: height / 2
        color: on ? Theme.text : Theme.surface
        readonly property color ink: on ? Theme.background : Theme.text
        Column {     // two boxes on top of each other: a server
            x: 28 * Theme.s
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4 * Theme.s
            Repeater {
                model: 2
                Rectangle {
                    width: 26 * Theme.s; height: 11 * Theme.s; radius: 3 * Theme.s
                    color: "transparent"; border.width: Math.max(1, 2.5 * Theme.s); border.color: server.ink
                }
            }
        }
        Text {
            id: serverName
            x: 70 * Theme.s
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, 420 * Theme.s)
            text: Music.serverName
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: server.ink
            font.pixelSize: 26 * Theme.s
            font.weight: Font.DemiBold
        }
        Text {
            anchors { right: parent.right; rightMargin: 24 * Theme.s; verticalCenter: parent.verticalCenter; verticalCenterOffset: -4 * Theme.s }
            text: "⌄"
            color: server.ink
            font.pixelSize: 26 * Theme.s
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down) bar.forceActiveFocus()
            else if (Theme.isSelect(event.key) || Theme.isMenu(event.key)) root.serverRequested()
            else if (event.key !== Qt.Key_Left && event.key !== Qt.Key_Right && event.key !== Qt.Key_Up) return
            event.accepted = true
        }
    }

    Rectangle {
        id: field
        visible: root.page === "search"
        x: Theme.margin; y: 64 * Theme.s
        width: parent.width - 2 * Theme.margin
        height: 96 * Theme.s
        radius: 26 * Theme.s
        color: Theme.surface
        Text {
            anchors { left: parent.left; leftMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.length > 0 ? root.text : qsTr("Artists, albums, songs")
            textFormat: Text.PlainText
            color: root.text.length > 0 ? Theme.text : "#8d919a"
            font.pixelSize: 36 * Theme.s
        }
    }
    LetterKeys {
        id: keys
        visible: root.page === "search"
        enabled: visible
        x: Theme.margin
        anchors { top: field.bottom; topMargin: 56 * Theme.s }
        opacity: list.activeFocus ? 0.45 : 1
        onActiveFocusChanged: if (activeFocus) { root.inList = false; root.typing() }
        onTyped: s => root.type(s)
        onErased: { root.wantResults = false; root.text = root.text.slice(0, -1) }
        onLeftToRight: if (!list.empty) list.forceActiveFocus()
    }

    // ---- what there is ------------------------------------------------------
    MusicList {
        id: list
        x: root.page === "search" ? keys.x + keys.width - 20 * Theme.s : 0
        y: root.page === "search" ? field.y + field.height + 40 * Theme.s : root.page === "queue" ? heading.y + heading.height + 30 * Theme.s
           : root.detail ? cover.y + cover.height + 34 * Theme.s : bar.y + bar.height + 24 * Theme.s
        width: parent.width - x
        height: parent.height - y
        columns: root.page === "search" ? 4 : 6
        numbers: root.page === "album"
        playingRow: root.page === "queue" ? Music.index : -1
        sections: root.sections
        onActiveFocusChanged: if (activeFocus) root.inList = true
        onChosen: (it, items, index) => root.choose(it, items, index)
        onActionsRequested: (it, items, index) => root.actionsRequested(it, items, index)
        onTopReached: if (bar.count > 0) bar.forceActiveFocus()
        onLeftReached: if (root.page === "search") keys.forceActiveFocus()
    }
    Text {
        anchors { horizontalCenter: list.horizontalCenter; top: list.top; topMargin: 160 * Theme.s }
        width: Math.min(1100 * Theme.s, list.width - 100 * Theme.s)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        visible: list.empty
        text: root.waiting ? qsTr("Loading…") : root.problem ? root.problem
            : root.page === "search" ? (root.text.trim() ? qsTr("Nothing found") : "")
            : root.page === "queue" ? qsTr("Nothing is playing")
            : root.page !== "home" ? qsTr("There's nothing in here")
            : root.tab === "playlists" ? qsTr("No playlists on this server")
            : qsTr("No music on this server yet. Add a music library in Plex or Jellyfin and it shows up here.")
        color: Theme.textDim
        font.pixelSize: 30 * Theme.s
    }
}
