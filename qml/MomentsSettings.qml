import QtQuick
import QtQuick.Controls
import Reely

// Where Moments' photos and videos come from, and how they're shown. Immich
// and a shared folder can both be connected; a photo that's in both is shown
// once.
FocusScope {
    id: root
    // "" the list; "immich" or "folder": signing in to one.
    property string form: ""
    function open(f) { form = f; Qt.callLater(() => (f === "immich" ? serverField : shareField).forceActiveFocus()) }
    StackView.onActivated: list.forceActiveFocus()
    Connections {
        target: Moments
        function onAccountChanged() { if (root.form === "immich" && Moments.signedIn) { root.form = ""; list.forceActiveFocus() } }
        function onFolderChanged() { if (root.form === "folder" && Moments.folderState === "connected") { root.form = ""; list.forceActiveFocus() } }
    }
    Keys.onPressed: event => {
        if (root.form && Theme.isBack(event.key)) { root.form = ""; list.forceActiveFocus(); event.accepted = true }
    }

    readonly property var items: [
        Moments.signedIn
            ? { id: "immich", label: qsTr("Immich"), sub: qsTr("%1 · signed in as %2").arg(Moments.server).arg(Moments.userName || qsTr("you")), value: qsTr("Sign out") }
            : { id: "immich", label: qsTr("Immich"), sub: qsTr("Photos and videos, people and albums from your Immich"), value: qsTr("Connect") },
        Moments.folderState === "connected"
            ? { id: "folder", label: qsTr("Shared folder on the NAS"), sub: Moments.folderShare + (Moments.folderProgress ? " · " + Moments.folderProgress : ""), value: qsTr("Forget") }
            : { id: "folder", label: qsTr("Shared folder on the NAS"), sub: Moments.folderState === "connecting" ? qsTr("Connecting…") : qsTr("Photos and videos in a folder on your NAS or another computer"), value: qsTr("Connect") },
        { id: "similar", label: qsTr("Hide similar photos"), sub: qsTr("Near-copies and the same photo in another size: the best one is shown"), value: Moments.hideSimilar ? qsTr("On") : qsTr("Off") },
        { id: "saver", label: qsTr("Moments on the screensaver"), sub: qsTr("Your own photos instead of Apple's films, with where and when they were taken"), value: Moments.onScreensaver ? qsTr("On") : qsTr("Off") },
        { id: "never", label: qsTr("What's never shown"), sub: qsTr("Archived, hidden, locked and deleted photos in Immich"), value: "" }
    ]

    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: root.form === "immich" ? qsTr("Connect Immich") : root.form === "folder" ? qsTr("Connect a shared folder") : qsTr("Settings for Moments")
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        id: hint
        anchors { left: heading.left; top: heading.bottom; topMargin: 14 * Theme.s }
        width: parent.width - 2 * Theme.margin
        wrapMode: Text.WordWrap
        text: root.form === "immich" ? qsTr("Type the address of your Immich, and the email address and password you sign in with. It's easiest with the phone app's keyboard. reely keeps a sign-in from Immich, not your password.")
            : root.form === "folder" ? qsTr("Type the folder's address as on a computer, for example //nas/Family or \\\\nas\\Photos, and the name and password for it. reely only reads the folder: it never changes or removes anything there.")
            : qsTr("Everything shows up in one place. The same photo from two places is shown once.")
        color: Theme.textDim
        font.pixelSize: 26 * Theme.s
    }

    // ---- Signing in to Immich ----
    Column {
        visible: root.form === "immich"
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

    // ---- Connecting a shared folder ----
    Column {
        visible: root.form === "folder"
        anchors { left: heading.left; top: hint.bottom; topMargin: 40 * Theme.s }
        width: 900 * Theme.s
        spacing: 20 * Theme.s
        TextField {
            id: shareField
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Folder, for example //nas/Family")
            text: Moments.folderShare
            inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
            onAccepted: userField.forceActiveFocus()
            KeyNavigation.down: userField
        }
        TextField {
            id: userField
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Name on the NAS (empty when it needs none)")
            inputMethodHints: Qt.ImhNoAutoUppercase
            onAccepted: sharePass.forceActiveFocus()
            KeyNavigation.up: shareField
            KeyNavigation.down: sharePass
        }
        TextField {
            id: sharePass
            width: parent.width
            font.pixelSize: 28 * Theme.s
            placeholderText: qsTr("Password")
            echoMode: TextInput.Password
            onAccepted: Moments.connectFolder(shareField.text, userField.text, text)
            KeyNavigation.up: userField
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: Moments.folderState === "connecting" ? qsTr("Connecting…") : Moments.folderState === "failed" ? Moments.folderMessage : ""
            color: Moments.folderState === "connecting" ? Theme.textDim : "#e5534b"
            font.pixelSize: 26 * Theme.s
        }
    }

    // ---- The list ----
    ListView {
        id: list
        visible: root.form === ""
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
            if (id === "immich") { if (Moments.signedIn) Moments.signOut(); else root.open("immich") }
            else if (id === "folder") { if (Moments.folderState === "connected") Moments.forgetFolder(); else root.open("folder") }
            else if (id === "similar") Moments.hideSimilar = !Moments.hideSimilar
            else if (id === "saver") Moments.onScreensaver = !Moments.onScreensaver
            event.accepted = true
        }
    }
}
