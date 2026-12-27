import QtQuick
import QtQuick.Controls
import Reely

// Where Moments' photos and videos come from, and how they're shown.
// Not connected yet: sign in to Immich, once.
FocusScope {
    id: root
    StackView.onActivated: (Moments.signedIn ? list : serverField).forceActiveFocus()
    Connections {
        target: Moments
        function onAccountChanged() { if (Moments.signedIn) root.StackView.view.pop() }
    }

    readonly property var items: [
        { id: "immich", label: qsTr("Immich"), sub: qsTr("%1 · signed in as %2 · %3 photos and videos").arg(Moments.server).arg(Moments.userName || qsTr("you")).arg(Moments.count.toLocaleString(Qt.locale("en_GB"), "f", 0)), value: qsTr("Sign out") },
        { id: "similar", label: qsTr("Hide similar photos"), sub: qsTr("Near-copies that Immich found: the first one is shown"), value: Moments.hideSimilar ? qsTr("On") : qsTr("Off") },
        { id: "saver", label: qsTr("Moments on the screensaver"), sub: qsTr("Your own photos instead of Apple's films, with where and when they were taken"), value: Moments.onScreensaver ? qsTr("On") : qsTr("Off") },
        { id: "nas", label: qsTr("Shared folder on the NAS"), sub: qsTr("Coming next: photos and videos that aren't in Immich, without the ones that are"), value: "" },
        { id: "never", label: qsTr("What's never shown"), sub: qsTr("Archived, hidden, locked and deleted photos in Immich"), value: "" }
    ]

    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: Moments.signedIn ? qsTr("Settings for Moments") : qsTr("Connect Immich")
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        id: hint
        anchors { left: heading.left; top: heading.bottom; topMargin: 14 * Theme.s }
        width: parent.width - 2 * Theme.margin
        wrapMode: Text.WordWrap
        text: Moments.signedIn ? qsTr("Everything shows up in one place.")
            : qsTr("Type the address of your Immich, and the email address and password you sign in with. It's easiest with the phone app's keyboard. reely keeps a sign-in from Immich, not your password.")
        color: Theme.textDim
        font.pixelSize: 26 * Theme.s
    }

    // ---- Signing in ----
    Column {
        visible: !Moments.signedIn
        anchors { left: heading.left; top: hint.bottom; topMargin: 40 * Theme.s }
        width: 900 * Theme.s
        spacing: 20 * Theme.s
        TextField {
            id: serverField
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Address of Immich, for example immich.local:2283")
            text: Moments.server
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
            onAccepted: emailField.forceActiveFocus()
            KeyNavigation.down: emailField
        }
        TextField {
            id: emailField
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Email address")
            inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
            onAccepted: passField.forceActiveFocus()
            KeyNavigation.up: serverField
            KeyNavigation.down: passField
        }
        TextField {
            id: passField
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Password")
            echoMode: TextInput.Password
            onAccepted: Moments.signIn(serverField.text, emailField.text, text)
            KeyNavigation.up: emailField
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: Moments.busy ? qsTr("Signing in…") : Moments.error
            color: Moments.busy ? Theme.textDim : "#e5534b"
            font.pixelSize: 26 * Theme.s
        }
    }

    // ---- Signed in ----
    ListView {
        id: list
        visible: Moments.signedIn
        anchors { left: parent.left; leftMargin: Theme.margin; top: hint.bottom; topMargin: 40 * Theme.s; bottom: parent.bottom }
        width: Math.min(1300 * Theme.s, parent.width - 2 * Theme.margin)
        spacing: 16 * Theme.s
        focus: true
        interactive: false
        keyNavigationEnabled: true
        model: root.items
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: list.activeFocus && ListView.isCurrentItem
            width: list.width
            height: 112 * Theme.s
            radius: 20 * Theme.s
            color: on ? Theme.text : Theme.surface
            Column {
                anchors { left: parent.left; leftMargin: 36 * Theme.s; right: value.left; rightMargin: 30 * Theme.s; verticalCenter: parent.verticalCenter }
                spacing: 6 * Theme.s
                Text { width: parent.width; text: modelData.label; color: on ? Theme.background : Theme.text; font.pixelSize: 32 * Theme.s; font.weight: Font.Bold; elide: Text.ElideRight }
                Text { width: parent.width; text: modelData.sub; color: on ? "#50545c" : Theme.textDim; font.pixelSize: 24 * Theme.s; elide: Text.ElideRight }
            }
            Text {
                id: value
                anchors { right: parent.right; rightMargin: 36 * Theme.s; verticalCenter: parent.verticalCenter }
                text: modelData.value
                color: on ? Theme.background : Theme.text
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Keys.onPressed: event => {
            if (!Theme.isSelect(event.key)) return
            const id = root.items[currentIndex].id
            if (id === "immich") Moments.signOut()
            else if (id === "similar") Moments.hideSimilar = !Moments.hideSimilar
            else if (id === "saver") Moments.onScreensaver = !Moments.onScreensaver
            event.accepted = true
        }
    }
}
