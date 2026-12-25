import QtQuick
import QtQuick.Controls
import Reely

// Signing in to Plex (Library.plex):
//   code     enter the code at plex.tv/link on a phone or computer
//   users    "Who's watching?" (a Plex Home), with a PIN pad when needed
//   servers  tick the servers to add (own and shared); Done adds them
//   failed   what went wrong; Select tries again
FocusScope {
    id: root

    readonly property var plex: Library.plex
    readonly property string phase: plex.state

    // Users
    property string pinUser: ""     // a protected user, asking for the PIN
    property string pin: ""
    // Servers: the ones ticked (machine ids). Reachable ones start ticked.
    property var ticked: []
    property var seen: []           // servers already given their first tick

    signal finished()

    StackView.onActivated: {
        if (phase === "" || phase === "failed") plex.start()
        focusPhase()
    }
    StackView.onDeactivated: if (phase !== "") plex.cancel()

    function focusPhase() {
        if (phase === "users") (pinUser ? pad : users).forceActiveFocus()
        else if (phase === "servers") servers.forceActiveFocus()
        else root.forceActiveFocus()
    }

    Connections {
        target: root.plex
        function onChanged() {
            // A reachable server is ticked the first time it's seen online.
            const t = root.ticked.slice(), s = root.seen.slice()
            for (const srv of root.plex.servers)
                if (srv.state === "online" && !s.includes(srv.id)) { s.push(srv.id); t.push(srv.id) }
            root.ticked = t
            root.seen = s
            if (root.plex.message && root.pinUser) root.pin = ""
            Qt.callLater(root.focusPhase)
        }
        function onFinished(added) { root.finished() }
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Text {
        x: Theme.margin
        y: 96 * Theme.s
        text: root.phase === "users" ? qsTr("Who's watching?") : qsTr("Sign in to Plex")
        color: Theme.text
        font.pixelSize: 54 * Theme.s
        font.weight: Font.Bold
    }

    // ---- The code ------------------------------------------------------------
    Item {
        visible: root.phase === "code" || root.phase === "failed"
        anchors { fill: parent; leftMargin: Theme.margin; rightMargin: Theme.margin; topMargin: 220 * Theme.s; bottomMargin: 140 * Theme.s }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - qrBox.width - 120 * Theme.s
            spacing: 18 * Theme.s
            visible: root.phase === "code"
            Text { text: qsTr("On your phone or computer, go to"); color: Theme.textDim; font.pixelSize: 34 * Theme.s }
            Text { text: "plex.tv/link"; color: "#e5a00d"; font.pixelSize: 40 * Theme.s; font.weight: Font.DemiBold }
            Text { text: qsTr("and enter this code:"); color: Theme.textDim; font.pixelSize: 34 * Theme.s; topPadding: 12 * Theme.s }
            Text {
                text: root.plex.code.length > 0 ? root.plex.code.split("").join(" ") : "…"
                color: Theme.text
                font.pixelSize: 150 * Theme.s
                font.weight: Font.Bold
                font.letterSpacing: 10 * Theme.s
            }
            Row {
                spacing: 16 * Theme.s
                Item {
                    width: 26 * Theme.s; height: width
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        anchors.fill: parent; radius: width / 2; color: "transparent"
                        border.width: 4 * Theme.s; border.color: "#3a3d45"
                    }
                    Item {
                        anchors.fill: parent
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 8 * Theme.s; height: width; radius: width / 2; color: Theme.text
                        }
                        RotationAnimator on rotation {
                            from: 0; to: 360; duration: 1100; loops: Animation.Infinite
                            running: root.phase === "code" && root.visible
                        }
                    }
                }
                Text {
                    text: qsTr("Waiting for you to enter the code… You'll get a new one when it expires.")
                    color: Theme.textDim
                    font.pixelSize: 24 * Theme.s
                }
            }
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.phase === "failed"
            width: parent.width
            spacing: 20 * Theme.s
            Text { width: parent.width; text: root.plex.message; color: Theme.text; font.pixelSize: 36 * Theme.s; wrapMode: Text.WordWrap }
            Text { text: qsTr("Select: try again   ·   Back: choose another kind of server"); color: Theme.textDim; font.pixelSize: 24 * Theme.s }
        }

        Column {
            id: qrBox
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: root.phase === "code"
            spacing: 18 * Theme.s
            Rectangle {
                width: 320 * Theme.s; height: width; radius: 22 * Theme.s; color: "white"
                QrCode {
                    anchors { fill: parent; margins: 26 * Theme.s }
                    text: root.plex.linkUrl
                    color: Theme.background
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Or scan to open plex.tv/link")
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
        }
    }

    // ---- Who's watching ----------------------------------------------------------
    ListView {
        id: users
        visible: root.phase === "users" && !root.pinUser
        anchors.horizontalCenter: parent.horizontalCenter
        y: 280 * Theme.s
        width: 860 * Theme.s
        height: Math.min(count, 6) * 106 * Theme.s
        model: root.plex.users
        spacing: 12 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        delegate: Rectangle {
            required property var modelData
            required property int index
            readonly property bool focused: users.activeFocus && ListView.isCurrentItem
            width: users.width
            height: 94 * Theme.s
            radius: 16 * Theme.s
            color: focused ? Theme.text : Theme.surface
            Text {
                anchors { left: parent.left; leftMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                text: modelData.name
                color: parent.focused ? Theme.background : Theme.text
                font.pixelSize: 32 * Theme.s
                font.weight: Font.DemiBold
            }
            Text {
                anchors { right: parent.right; rightMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                text: modelData.protected ? qsTr("PIN") : ""
                color: parent.focused ? "#4a4d55" : Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
        }
        Keys.onPressed: event => {
            if (!Theme.isSelect(event.key) || count === 0) return
            const u = model[currentIndex]
            if (u.protected) { root.pin = ""; root.pinUser = u.id; Qt.callLater(root.focusPhase) }
            else root.plex.chooseUser(u.id, "")
            event.accepted = true
        }
    }

    // PIN: four digits, with the remote's number keys or this pad.
    FocusScope {
        id: pad
        visible: root.phase === "users" && root.pinUser !== ""
        anchors.horizontalCenter: parent.horizontalCenter
        y: 260 * Theme.s
        width: 520 * Theme.s
        height: 600 * Theme.s
        property int index: 0   // 0..9 digits 1-9,0; 10 delete
        readonly property var labels: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "⌫", "0", "OK"]

        function type(d) {
            if (root.pin.length >= 4) return
            root.pin += d
            if (root.pin.length === 4) root.plex.chooseUser(root.pinUser, root.pin)
        }

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 26 * Theme.s
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 18 * Theme.s
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        width: 70 * Theme.s; height: 84 * Theme.s; radius: 14 * Theme.s
                        color: Theme.surface
                        border.width: index === root.pin.length ? 3 * Theme.s : 0
                        border.color: Theme.accent
                        Text { anchors.centerIn: parent; text: index < root.pin.length ? "•" : ""
                               color: Theme.text; font.pixelSize: 48 * Theme.s }
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.plex.message || qsTr("Enter the PIN of %1").arg(
                          (root.plex.users.find(u => u.id === root.pinUser) || {}).name || "")
                color: root.plex.message ? "#ff8a80" : Theme.textDim
                font.pixelSize: 24 * Theme.s
            }
            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                columns: 3
                spacing: 14 * Theme.s
                Repeater {
                    model: pad.labels
                    Rectangle {
                        required property string modelData
                        required property int index
                        readonly property bool focused: pad.activeFocus && pad.index === index
                        width: 110 * Theme.s; height: 76 * Theme.s; radius: 14 * Theme.s
                        color: focused ? Theme.text : Theme.surface
                        Text { anchors.centerIn: parent; text: modelData; font.pixelSize: 30 * Theme.s; font.weight: Font.DemiBold
                               color: parent.focused ? Theme.background : Theme.text }
                    }
                }
            }
        }

        Keys.onPressed: event => {
            const k = event.key
            if (k >= Qt.Key_0 && k <= Qt.Key_9) { pad.type(String(k - Qt.Key_0)) }
            else if (k === Qt.Key_Left) pad.index = Math.max(0, pad.index - 1)
            else if (k === Qt.Key_Right) pad.index = Math.min(11, pad.index + 1)
            else if (k === Qt.Key_Up) pad.index = Math.max(0, pad.index - 3)
            else if (k === Qt.Key_Down) pad.index = Math.min(11, pad.index + 3)
            else if (Theme.isSelect(k)) {
                const l = pad.labels[pad.index]
                if (l === "⌫") root.pin = root.pin.slice(0, -1)
                else if (l === "OK") { if (root.pin.length > 0) root.plex.chooseUser(root.pinUser, root.pin) }
                else pad.type(l)
            } else if (Theme.isBack(k)) {
                if (root.pin.length > 0) root.pin = root.pin.slice(0, -1)
                else { root.pinUser = ""; Qt.callLater(root.focusPhase) }
            } else return
            event.accepted = true
        }
    }

    // ---- Servers -------------------------------------------------------------------
    Rectangle {
        visible: root.phase === "servers"
        anchors.centerIn: parent
        width: 1000 * Theme.s
        height: serverColumn.implicitHeight + 64 * Theme.s
        radius: 28 * Theme.s
        color: "#f21d1f25"

        Column {
            id: serverColumn
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 32 * Theme.s }
            spacing: 16 * Theme.s
            Item {
                width: parent.width
                height: 40 * Theme.s
                Text { text: qsTr("Your Plex servers"); color: Theme.textDim; font.pixelSize: 28 * Theme.s }
                Text { anchors.right: parent.right; text: qsTr("Signed in as %1").arg(root.plex.userName)
                       color: Theme.textDim; font.pixelSize: 22 * Theme.s; anchors.verticalCenter: parent.verticalCenter }
            }
            ListView {
                id: servers
                width: parent.width
                height: Math.min(contentHeight, 6 * 104 * Theme.s)
                clip: true
                interactive: false
                keyNavigationEnabled: true
                spacing: 10 * Theme.s
                // The servers, then "Done".
                model: root.plex.servers.length + 1
                delegate: Rectangle {
                    id: srow
                    required property int index
                    readonly property bool isDone: index === root.plex.servers.length
                    readonly property var info: isDone ? null : root.plex.servers[index]
                    readonly property bool focused: servers.activeFocus && ListView.isCurrentItem
                    readonly property bool on: !isDone && root.ticked.includes(info.id)
                    width: servers.width
                    height: 94 * Theme.s
                    radius: 16 * Theme.s
                    color: focused ? Theme.text : (isDone ? Theme.surface : "transparent")

                    Rectangle {
                        id: box
                        visible: !srow.isDone
                        anchors { left: parent.left; leftMargin: 28 * Theme.s; verticalCenter: parent.verticalCenter }
                        width: 38 * Theme.s; height: width; radius: 9 * Theme.s
                        color: srow.on ? (srow.focused ? Theme.background : Theme.accent) : "transparent"
                        border.width: srow.on ? 0 : 3 * Theme.s
                        border.color: srow.focused ? "#4a4d55" : "#5a5d66"
                        Text { anchors.centerIn: parent; visible: srow.on; text: "✓"; font.pixelSize: 26 * Theme.s; font.weight: Font.Bold
                               color: srow.focused ? Theme.text : Theme.background }
                    }
                    Column {
                        anchors { left: srow.isDone ? parent.left : box.right; leftMargin: srow.isDone ? 28 * Theme.s : 24 * Theme.s
                                  right: parent.right; rightMargin: 28 * Theme.s; verticalCenter: parent.verticalCenter }
                        spacing: 4 * Theme.s
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: srow.isDone ? (root.ticked.length > 0 ? qsTr("Done · add %1").arg(Theme.count(root.ticked.length, qsTr("server"), qsTr("servers")))
                                                                        : qsTr("Tick at least one server"))
                                              : srow.info.name
                            color: srow.focused ? Theme.background : Theme.text
                            font.pixelSize: 30 * Theme.s
                            font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            visible: !srow.isDone
                            text: {
                                if (srow.isDone) return ""
                                const who = srow.info.owned ? qsTr("Yours") : qsTr("Shared by %1").arg(srow.info.owner || qsTr("a friend"))
                                if (srow.info.state === "online") return who + " · " + srow.info.address
                                if (srow.info.state === "checking") return who + " · " + qsTr("checking…")
                                return who + " · " + qsTr("not reachable right now")
                            }
                            color: srow.focused ? "#4a4d55" : Theme.textDim
                            font.pixelSize: 22 * Theme.s
                        }
                    }
                }
                Keys.onPressed: event => {
                    if (!Theme.isSelect(event.key)) return
                    if (currentIndex === root.plex.servers.length) {
                        if (root.ticked.length > 0) root.plex.addServers(root.ticked)
                    } else {
                        const id = root.plex.servers[currentIndex].id
                        root.ticked = root.ticked.includes(id) ? root.ticked.filter(x => x !== id) : root.ticked.concat([id])
                    }
                    event.accepted = true
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Press OK to tick a server. You can also add servers that aren't reachable right now and use them later.")
                color: Theme.textDim
                opacity: 0.7
                font.pixelSize: 20 * Theme.s
            }
        }
    }

    Keys.onPressed: event => {
        if (root.phase === "failed" && Theme.isSelect(event.key)) { root.plex.start(); event.accepted = true }
    }
}
