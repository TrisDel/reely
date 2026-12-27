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
    function open(f) {
        form = f
        if (f === "immich") immichForm.open({ server: Moments.server })
        else if (f === "key") keyForm.open({ server: Moments.server })
        else folderForm.open({ share: Moments.folderShare })
    }
    StackView.onActivated: list.forceActiveFocus()
    Connections {
        target: Moments
        function onNeedsKey() {
            if (root.form !== "immich") return
            root.form = "key"
            keyForm.open({ server: Moments.server }, Moments.error)
        }
        function onAccountChanged() { if ((root.form === "immich" || root.form === "key") && Moments.signedIn) { root.form = ""; list.forceActiveFocus() } }
        function onFolderChanged() { if (root.form === "folder" && Moments.folderState === "connected") { root.form = ""; list.forceActiveFocus() } }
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

    // ---- Signing in: typed with the TV's keyboard, a USB one or the phone's ----
    TvForm {
        id: immichForm
        anchors.fill: parent
        z: 2
        visible: root.form === "immich"
        focus: visible
        title: qsTr("Connect Immich")
        hint: qsTr("The address is the one you open Immich with in a browser, or, better, its address in your home, like 192.168.1.20:2283: that one works even when the internet is down. Typing is quickest with the phone app's keyboard. reely keeps a sign-in from Immich, not your password.")
        fields: [
            { key: "server", label: qsTr("Address of Immich"), placeholder: qsTr("for example photos.example.org or 192.168.1.20:2283"), small: true },
            { key: "email", label: qsTr("Email address"), placeholder: qsTr("the one you sign in to Immich with"), small: true },
            { key: "password", label: qsTr("Password"), placeholder: "", secret: true }
        ]
        status: Moments.busy ? qsTr("Signing in…") : ""
        error: Moments.error
        otherLabel: qsTr("Use an API key")
        onSubmitted: v => Moments.signIn(v.server, v.email, v.password)
        onOther: root.open("key")
        onCancelled: { root.form = ""; list.forceActiveFocus() }
    }
    TvForm {
        id: keyForm
        anchors.fill: parent
        z: 2
        visible: root.form === "key"
        focus: visible
        title: qsTr("Connect Immich with an API key")
        hint: qsTr("For an Immich that signs in through OAuth or with a second step. Make the key in Immich: your picture at the top right, Account Settings, API Keys, New API Key. Name it reely and leave all permissions on (reely only reads; it never changes or deletes anything). Then type or paste it here, best with the phone app's keyboard. You can delete the key in Immich at any time.")
        fields: [
            { key: "server", label: qsTr("Address of Immich"), placeholder: qsTr("for example photos.example.org or 192.168.1.20:2283"), small: true },
            { key: "key", label: qsTr("API key"), placeholder: qsTr("a long row of letters and digits"), secret: true }
        ]
        status: Moments.busy ? qsTr("Connecting…") : ""
        error: Moments.error
        otherLabel: qsTr("Use a password")
        onSubmitted: v => Moments.signInWithKey(v.server, v.key)
        onOther: root.open("immich")
        onCancelled: { root.form = ""; list.forceActiveFocus() }
    }
    TvForm {
        id: folderForm
        anchors.fill: parent
        z: 2
        visible: root.form === "folder"
        focus: visible
        title: qsTr("Connect a shared folder")
        hint: qsTr("The folder's address as on a computer, for example //nas/Family, and the name and password for it. reely only reads the folder: it never changes or removes anything there.")
        fields: [
            { key: "share", label: qsTr("Folder"), placeholder: qsTr("for example //nas/Family") },
            { key: "user", label: qsTr("Name on the NAS"), placeholder: qsTr("leave empty when it needs none") },
            { key: "password", label: qsTr("Password"), placeholder: "", secret: true }
        ]
        submitLabel: qsTr("Connect")
        status: Moments.folderState === "connecting" ? qsTr("Connecting…") : ""
        error: Moments.folderState === "failed" ? Moments.folderMessage : ""
        onSubmitted: v => Moments.connectFolder(v.share, v.user, v.password)
        onCancelled: { root.form = ""; list.forceActiveFocus() }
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
