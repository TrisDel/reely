import QtQuick
import Reely

// The media servers, Jellyfin and Plex, from the small server button on the TV home:
// every server signed in to (green: there right now, grey: being asked,
// red: not reachable), servers found on the network that aren't added yet,
// and "Add a server". Select switches; hold Select (Menu) on a server to
// remove it; Back closes.
FocusScope {
    id: root

    property bool isOpen: false
    property string confirmId: ""   // a server about to be removed
    property var entries: []        // [{kind: "saved"|"found"|"add", id, name, address}]

    signal closed()
    // kind "": choose Jellyfin or Plex; "jellyfin" / "plex": a server found
    // on the network, to sign in to.
    signal addRequested(string kind, string address)

    function open() {
        confirmId = ""
        Library.checkServers()
        Library.discoverServers()
        rebuild()
        list.currentIndex = Math.max(0, entries.findIndex(e => e.kind === "saved" && isActive(e.id)))
        isOpen = true   // enable first: a disabled item can't take focus
        list.forceActiveFocus()
    }

    function close() {
        if (!isOpen) return
        isOpen = false
        confirmId = ""
        closed()
    }

    function server(id) { return Library.servers.find(s => s.id === id) }
    function isActive(id) { const s = server(id); return !!(s && s.active) }

    // The rows: rebuilt when servers come or go, not when their state
    // changes (the delegates read that live), so the focus stays put.
    function rebuild() {
        const saved = Library.servers
        const out = saved.map(s => ({ kind: "saved", id: s.id }))
        for (const d of Library.discoveredServers)
            if (!saved.some(s => s.url === d.address || (s.machineId && s.machineId === d.id)))
                out.push({ kind: "found", serverKind: d.kind, name: d.name, address: d.address })
        out.push({ kind: "add" })
        const keep = list.currentIndex
        entries = out
        list.currentIndex = Math.min(Math.max(keep, 0), out.length - 1)
    }

    Connections {
        target: Library
        enabled: root.isOpen
        function onServersChanged() {
            if (Library.servers.length !== root.entries.filter(e => e.kind === "saved").length)
                root.rebuild()
        }
        function onDiscoveredServersChanged() { root.rebuild() }
    }
    // Ask the network again while open: discovery replies can get lost.
    Timer { interval: 3000; repeat: true; running: root.isOpen; onTriggered: Library.discoverServers() }

    visible: isOpen || opacity > 0
    enabled: isOpen
    opacity: isOpen ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    Rectangle { anchors.fill: parent; color: "#b3000000" }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 860 * Theme.s
        height: column.implicitHeight + 64 * Theme.s
        radius: 28 * Theme.s
        color: "#f21d1f25"
        scale: root.isOpen ? 1 : 0.94
        Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 32 * Theme.s }
            spacing: 20 * Theme.s

            Text {
                width: parent.width
                text: qsTr("Servers")
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                horizontalAlignment: Text.AlignHCenter
            }

            ListView {
                id: list
                width: parent.width
                height: Math.min(contentHeight, 6 * 104 * Theme.s)
                clip: true
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                spacing: 10 * Theme.s
                model: root.entries
                highlightMoveDuration: Theme.fast

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool focused: list.activeFocus && ListView.isCurrentItem
                    readonly property var info: modelData.kind === "saved" ? root.server(modelData.id) : null
                    readonly property string reach: info ? info.state : ""
                    readonly property bool confirming: info !== null && info !== undefined && root.confirmId === info.id
                    width: list.width
                    height: 94 * Theme.s
                    radius: 16 * Theme.s
                    color: focused ? (confirming ? "#d9534f" : Theme.text) : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.fast } }

                    // state light: online / checking / offline; a plus for "add"
                    Rectangle {
                        id: light
                        anchors { left: parent.left; leftMargin: 28 * Theme.s; verticalCenter: parent.verticalCenter }
                        width: 16 * Theme.s; height: width; radius: width / 2
                        visible: row.modelData.kind === "saved"
                        color: row.reach === "online" ? "#5fd38a" : row.reach === "offline" ? "#ff8a80" : "#8a8d94"
                        SequentialAnimation on opacity {
                            running: row.reach === "checking"
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.3; duration: 500 }
                            NumberAnimation { to: 1; duration: 500 }
                            onStopped: light.opacity = 1
                        }
                    }
                    Text {
                        anchors.centerIn: light
                        visible: row.modelData.kind !== "saved"
                        text: "+"
                        color: row.focused ? Theme.background : Theme.accent
                        font.pixelSize: 36 * Theme.s
                        font.weight: Font.DemiBold
                    }

                    Column {
                        anchors { left: light.right; leftMargin: 22 * Theme.s; right: tag.left; rightMargin: 16 * Theme.s
                                  verticalCenter: parent.verticalCenter }
                        spacing: 4 * Theme.s
                        Row {
                            width: parent.width
                            spacing: 14 * Theme.s
                            Text {
                                id: nameText
                                width: Math.min(implicitWidth, parent.width - kindTag.width - parent.spacing)
                                elide: Text.ElideRight
                                color: row.focused ? Theme.background : Theme.text
                                font.pixelSize: 30 * Theme.s
                                font.weight: Font.DemiBold
                                text: row.confirming ? qsTr("Remove %1 from reely?").arg(row.info.name)
                                    : row.modelData.kind === "saved" ? (row.info ? row.info.name : "")
                                    : row.modelData.kind === "found" ? qsTr("Add %1").arg(row.modelData.name)
                                    : qsTr("Add a server")
                            }
                            // Jellyfin or Plex
                            Rectangle {
                                id: kindTag
                                readonly property string kind: row.info ? row.info.kind
                                                             : row.modelData.kind === "found" ? row.modelData.serverKind : ""
                                visible: kind !== "" && !row.confirming
                                anchors.verticalCenter: nameText.verticalCenter
                                width: kindText.implicitWidth + 18 * Theme.s
                                height: kindText.implicitHeight + 6 * Theme.s
                                radius: 6 * Theme.s
                                color: kind === "plex" ? (row.focused ? "#f6e3b5" : "#3b2f12")
                                                       : (row.focused ? "#d7ecf5" : "#2a3a4a")
                                Text {
                                    id: kindText
                                    anchors.centerIn: parent
                                    text: kindTag.kind === "plex" ? "PLEX" : "JELLYFIN"
                                    font.pixelSize: 15 * Theme.s
                                    font.weight: Font.Bold
                                    font.letterSpacing: 1 * Theme.s
                                    color: kindTag.kind === "plex" ? (row.focused ? "#6b4a00" : "#e5a00d")
                                                                   : (row.focused ? "#11506b" : "#8fd0ec")
                                }
                            }
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            color: row.focused ? "#cc0b0c0f" : Theme.textDim
                            font.pixelSize: 22 * Theme.s
                            text: {
                                if (row.confirming) return qsTr("Select to remove · Back to keep it")
                                if (row.modelData.kind === "found") return qsTr("Found on your network · %1").arg(row.modelData.address)
                                if (row.modelData.kind === "add") return qsTr("Jellyfin or Plex")
                                if (!row.info) return ""
                                const where = (row.info.owner ? qsTr("Shared by %1").arg(row.info.owner) : row.info.userName)
                                              + " · " + row.info.url.replace(/^https?:\/\//, "")
                                if (row.reach === "offline") return qsTr("Not reachable right now · %1").arg(where)
                                if (row.reach === "checking") return qsTr("Checking… · %1").arg(where)
                                return where
                            }
                        }
                    }

                    Text {
                        id: tag
                        anchors { right: parent.right; rightMargin: 28 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: row.info && row.info.active && !row.confirming ? qsTr("In use") : ""
                        color: row.focused ? Theme.background : Theme.accent
                        font.pixelSize: 22 * Theme.s
                        font.weight: Font.DemiBold
                    }
                }

                Keys.onPressed: event => {
                    const e = root.entries[currentIndex]
                    const k = event.key
                    if (Theme.isSelect(k) && e) {
                        if (e.kind === "add") { root.close(); root.addRequested("", "") }
                        else if (e.kind === "found") { root.close(); root.addRequested(e.serverKind, e.address) }
                        else if (root.confirmId === e.id) {
                            root.confirmId = ""
                            Library.removeServer(e.id)
                            root.rebuild()
                        } else {
                            const s = root.server(e.id)
                            if (s && s.state === "offline") {
                                Library.checkServers()   // try once more; the row says so
                            } else {
                                if (s && !s.active) Library.switchServer(e.id)
                                root.close()
                            }
                        }
                    } else if (Theme.isMenu(k) && e && e.kind === "saved") {
                        root.confirmId = root.confirmId === e.id ? "" : e.id
                    } else if (Theme.isBack(k) && root.confirmId) {
                        root.confirmId = ""
                    } else if (Theme.isBack(k) || Theme.isHome(k)) {
                        root.close()
                    } else if (k === Qt.Key_Up || k === Qt.Key_Down) {
                        root.confirmId = ""
                        return   // the list moves
                    } else if (k === Qt.Key_Left || k === Qt.Key_Right) {
                        // swallow: don't move focus to the page underneath
                    } else {
                        return
                    }
                    event.accepted = true
                }
            }

            Text {
                width: parent.width
                text: qsTr("Hold Select on a server to remove it")
                color: Theme.textDim
                opacity: 0.7
                font.pixelSize: 20 * Theme.s
                horizontalAlignment: Text.AlignHCenter
            }
        }
    }
}
