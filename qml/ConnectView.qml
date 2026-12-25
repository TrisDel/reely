import QtQuick
import QtQuick.Controls
import Reely

// Connect a phone or laptop: the web page's address (and its QR code), user
// and password, for whoever holds the remote. Opened by holding OK on the
// TV tile. "New password" makes a fresh one, in use at once, and signs
// every remembered phone out (the way back in when the password is lost).
FocusScope {
    id: root
    objectName: "connect"

    property string url: ""
    property string password: ""
    // In the QR code: a phone app or browser that scans it is paired at once.
    property string code: ""
    readonly property string qrText: url ? url + "#pair=" + code : ""
    property bool renewed: false
    property bool confirming: false

    function leave() { if (root.StackView.view) root.StackView.view.pop() }
    function refresh() {
        url = Box.webUrl()
        password = Box.webPassword()
    }
    Component.onCompleted: { refresh(); code = Box.pairingCode() }
    Component.onDestruction: Box.dropPairingCode()
    StackView.onActivated: doneBtn.forceActiveFocus()

    Timer {
        interval: 3000; repeat: true
        running: root.url.length === 0 && root.visible
        onTriggered: root.url = Box.webUrl()
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Row {
        anchors.centerIn: parent
        spacing: 90 * Theme.s

        Rectangle {
            width: 460 * Theme.s; height: width; radius: 36 * Theme.s
            color: "#f2f2f4"
            QrCode {
                anchors.fill: parent
                anchors.margins: 36 * Theme.s
                visible: root.url.length > 0
                text: root.qrText
                color: Theme.background
            }
            Text {
                anchors.centerIn: parent
                visible: root.url.length === 0
                text: qsTr("No network yet")
                color: Theme.background
                font.pixelSize: 30 * Theme.s
            }
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: 860 * Theme.s
            spacing: 26 * Theme.s

            Text {
                text: qsTr("Connect a phone or laptop")
                color: Theme.text
                font.pixelSize: 60 * Theme.s
                font.weight: Font.Bold
            }
            Text {
                width: parent.width
                text: qsTr("Scan the code with the reely app or the phone's camera (no password needed), or open this address in a browser on the same network:")
                color: Theme.textDim
                font.pixelSize: 29 * Theme.s
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                text: root.url
                      ? "http://" + Box.hostName() + ".local:" + (root.url.split(":")[2] || "8080").replace("/", "")
                        + "   ·   " + root.url.replace(/^http:\/\//, "").replace(/\/$/, "")
                      : qsTr("The box has no network address yet.")
                color: Theme.text
                font.pixelSize: 30 * Theme.s
                wrapMode: Text.WordWrap
            }

            Grid {
                topPadding: 10 * Theme.s
                columns: 2
                columnSpacing: 36 * Theme.s
                rowSpacing: 14 * Theme.s
                Text { text: qsTr("User"); color: Theme.textDim; font.pixelSize: 34 * Theme.s }
                Text { text: Box.webUser(); color: Theme.text; font.pixelSize: 34 * Theme.s; font.weight: Font.DemiBold }
                Text { text: qsTr("Password"); color: Theme.textDim; font.pixelSize: 34 * Theme.s }
                Text {
                    text: root.password
                    color: root.renewed ? Theme.accent : Theme.text
                    font.pixelSize: 34 * Theme.s
                    font.weight: Font.DemiBold
                    font.family: "monospace"
                    font.letterSpacing: 2 * Theme.s
                }
            }

            Text {
                width: parent.width
                visible: root.renewed || root.confirming
                text: root.renewed
                      ? qsTr("The new password is set. Your phones need to sign in again with it.")
                      : qsTr("With a new password, every phone has to sign in again. Press OK again to make one.")
                color: root.renewed ? Theme.textDim : "#f0b27a"
                font.pixelSize: 25 * Theme.s
                wrapMode: Text.WordWrap
            }

            Row {
                topPadding: 18 * Theme.s
                spacing: 24 * Theme.s
                Pill {
                    id: doneBtn
                    primary: true
                    label: qsTr("Done")
                    KeyNavigation.right: newBtn
                    onClicked: root.leave()
                }
                Pill {
                    id: newBtn
                    label: root.confirming ? qsTr("Yes, new password") : qsTr("New password")
                    KeyNavigation.left: doneBtn
                    onActiveFocusChanged: if (!activeFocus) root.confirming = false
                    onClicked: {
                        if (!root.confirming) { root.confirming = true; return }
                        root.confirming = false
                        root.password = Box.newWebPassword()
                        root.code = Box.pairingCode()
                        root.renewed = true
                        doneBtn.forceActiveFocus()
                    }
                }
            }
        }
    }

    component Pill: Rectangle {
        id: btn
        property string label
        property bool primary: false
        signal clicked()
        height: 84 * Theme.s
        width: t.implicitWidth + 96 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? Theme.text : primary ? Theme.accent : Theme.surface
        scale: activeFocus ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        Text {
            id: t
            anchors.centerIn: parent
            text: btn.label
            color: btn.activeFocus || btn.primary ? Theme.background : Theme.text
            font.pixelSize: 30 * Theme.s
            font.weight: Font.DemiBold
        }
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { btn.clicked(); event.accepted = true }
        }
    }
}
