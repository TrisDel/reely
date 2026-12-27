import QtQuick
import QtQuick.Controls
import Reely

// Sign-in without typing on a remote:
//   1. pick a server found on the network (or type an address once),
//   2. approve the Quick Connect code on your phone.
// Username/password is the fallback when Quick Connect is off.
FocusScope {
    id: root

    property string server: ""
    property int stage: 0   // 0 = choose server, 1 = quick connect, 2 = password, 3 = type an address
    // Adding a server picked on the server list: straight to its sign-in.
    property string presetServer: ""

    StackView.onActivated: {
        if (presetServer.length > 0 && stage === 0) {
            chooseServer(presetServer)
            return
        }
        Library.discoverServers()
        focusStage()
    }

    function focusStage() {
        if (stage === 0) (servers.count > 0 ? servers : addressButton).forceActiveFocus()
        else if (stage === 1) qcPanel.forceActiveFocus()
        else if (stage === 2) passwordForm.open({})
        else addressForm.open({})
    }
    function goTo(s) { stage = s; Qt.callLater(focusStage) }
    function chooseServer(url) {
        server = url
        Library.startQuickConnect(url)
        goTo(1)
    }

    Connections {
        target: Library
        function onQuickConnectUnavailable() { if (root.stage === 1) root.goTo(2) }
        function onErrorOccurred(message) { if (root.stage === 2) { passwordForm.status = ""; passwordForm.error = message } }
        function onDiscoveredServersChanged() { if (root.stage === 0 && !servers.activeFocus) servers.forceActiveFocus() }
    }

    // Re-broadcast a few times: discovery replies are UDP and can get lost.
    Timer { interval: 3000; repeat: true; running: root.stage === 0; onTriggered: Library.discoverServers() }

    Text {
        id: logo
        anchors.horizontalCenter: parent.horizontalCenter
        y: 140 * Theme.s
        text: "reely"
        color: Theme.text
        font.pixelSize: 88 * Theme.s
        font.weight: Font.Bold
    }

    Text {
        anchors { right: parent.right; bottom: parent.bottom; margins: 40 * Theme.s }
        text: "reely " + Qt.application.version
        color: Theme.textDim
        opacity: 0.6
        font.pixelSize: 20 * Theme.s
    }

    // ---- Stage 0: choose a server ---------------------------------------
    Column {
        visible: root.stage === 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: 330 * Theme.s
        width: 760 * Theme.s
        spacing: 24 * Theme.s

        Text {
            text: servers.count > 0 ? qsTr("Choose your server") : qsTr("Looking for Jellyfin servers…")
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
        }

        ListView {
            id: servers
            width: parent.width
            height: Math.min(count, 4) * 96 * Theme.s
            model: Library.discoveredServers.filter(d => d.kind === "jellyfin")
            spacing: 12 * Theme.s
            interactive: false
            keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
            delegate: Rectangle {
                required property var modelData
                required property int index
                readonly property bool focused: servers.activeFocus && ListView.isCurrentItem
                width: servers.width
                height: 84 * Theme.s
                radius: Theme.radius
                color: focused ? Theme.text : Theme.surface
                scale: focused ? 1.03 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast } }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: 28 * Theme.s
                    Text { text: modelData.name; font.pixelSize: 30 * Theme.s; font.weight: Font.DemiBold
                           color: focused ? Theme.background : Theme.text }
                    Text { text: modelData.address; font.pixelSize: 22 * Theme.s
                           color: focused ? "#555" : Theme.textDim }
                }
            }
            Keys.onPressed: event => {
                if (Theme.isSelect(event.key) && count > 0) {
                    root.chooseServer(model[currentIndex].address); event.accepted = true
                } else if (event.key === Qt.Key_Down && currentIndex === count - 1) {
                    addressButton.forceActiveFocus(); event.accepted = true
                }
            }
        }

        // Typing goes to its own page with a keyboard: a remote can't use a plain text box.
        Rectangle {
            id: addressButton
            width: label.implicitWidth + 64 * Theme.s
            height: 72 * Theme.s
            radius: height / 2
            color: activeFocus ? Theme.text : Theme.surface
            Text {
                id: label
                anchors.centerIn: parent
                text: servers.count > 0 ? qsTr("Type an address instead") : qsTr("Type the server's address")
                color: parent.activeFocus ? Theme.background : Theme.text
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
            }
            Keys.onPressed: event => {
                if (Theme.isSelect(event.key)) root.goTo(3)
                else if (event.key === Qt.Key_Up && servers.count > 0) servers.forceActiveFocus()
                else return
                event.accepted = true
            }
        }
    }

    // ---- Stage 1: Quick Connect -----------------------------------------
    FocusScope {
        id: qcPanel
        visible: root.stage === 1
        anchors.horizontalCenter: parent.horizontalCenter
        y: 330 * Theme.s
        width: 1000 * Theme.s
        height: 500 * Theme.s

        Column {
            width: parent.width
            spacing: 28 * Theme.s

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("On your phone or computer, open Jellyfin → Settings → Quick Connect and enter:")
                color: Theme.textDim
                font.pixelSize: 30 * Theme.s
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Library.quickConnectCode.length > 0 ? Library.quickConnectCode.split("").join(" ") : "…"
                color: Theme.text
                font.pixelSize: 120 * Theme.s
                font.weight: Font.Bold
                font.letterSpacing: 8 * Theme.s
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Select: sign in with a password instead   ·   Back: change server")
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
        }

        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { Library.cancelQuickConnect(); root.goTo(2) }
            else if (Theme.isBack(event.key)) { Library.cancelQuickConnect(); root.goTo(0) }
            else return
            event.accepted = true
        }
    }

    // ---- Stage 2: username and password; 3: an address -----------------
    TvForm {
        id: passwordForm
        anchors.fill: parent
        z: 2
        visible: root.stage === 2
        focus: visible
        title: qsTr("Sign in to Jellyfin")
        hint: qsTr("The name and password you use for Jellyfin on %1. Typing is quickest with the phone app's keyboard.").arg(root.server)
        fields: [
            { key: "user", label: qsTr("Name"), placeholder: qsTr("your name in Jellyfin") },
            { key: "password", label: qsTr("Password"), placeholder: qsTr("leave empty when it has none"), secret: true }
        ]
        submitLabel: qsTr("Sign in")
        onSubmitted: v => { error = ""; status = qsTr("Signing in…"); Library.login(root.server, v.user, v.password) }
        onCancelled: { status = ""; error = ""; root.goTo(0) }
    }
    TvForm {
        id: addressForm
        anchors.fill: parent
        z: 2
        visible: root.stage === 3
        focus: visible
        title: qsTr("Your Jellyfin server")
        hint: qsTr("Its address in your home, as you'd open it in a browser, for example 192.168.1.10:8096. Typing is quickest with the phone app's keyboard.")
        fields: [{ key: "address", label: qsTr("Address"), placeholder: "192.168.1.10:8096", small: true }]
        submitLabel: qsTr("Next")
        onSubmitted: v => { if (v.address.trim().length > 0) root.chooseServer(v.address.trim()); else error = qsTr("Type the address first.") }
        onCancelled: root.goTo(0)
    }
}
