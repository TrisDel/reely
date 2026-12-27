import QtQuick
import Reely

// What the store has to say about an app: what it is before you add it
// ("add"), a new version that wants to connect to more websites ("update"),
// or that it's no longer available ("pulled").
FocusScope {
    id: root

    property var app: ({ name: "", about: "", more: "", sites: [] })
    property string kind: "add"
    property bool isOpen: false
    property int at: 0

    signal closed()
    signal added(var app)
    signal allowed(var app)
    signal removeRequested(var app)

    // The first one is always the one that can do no harm, or that you came for.
    readonly property var choices: kind === "add" ? [{ key: "add", label: qsTr("Add") }, { key: "", label: qsTr("Not now") }]
        : kind === "update" ? [{ key: "allow", label: qsTr("Allow and update") }, { key: "", label: qsTr("Not now") }, { key: "remove", label: qsTr("Remove app") }]
        : [{ key: "", label: qsTr("Keep it for now") }, { key: "remove", label: qsTr("Remove app") }]
    function listed(sites) {
        return sites.length < 2 ? sites.join("") : sites.slice(0, -1).join(", ") + qsTr(" and ") + sites[sites.length - 1]
    }

    function open(what, why) {
        app = what
        kind = why || "add"
        at = 0
        isOpen = true                      // first: a disabled item can't take focus
        forceActiveFocus()
    }
    function close() {
        if (!isOpen) return
        isOpen = false
        closed()
    }

    visible: isOpen || opacity > 0
    enabled: isOpen
    opacity: isOpen ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left) at = Math.max(0, at - 1)
        else if (event.key === Qt.Key_Right) at = Math.min(choices.length - 1, at + 1)
        else if (Theme.isSelect(event.key)) {
            const it = app, what = choices[at].key
            close()
            if (what === "add") added(it)
            else if (what === "allow") allowed(it)
            else if (what === "remove") removeRequested(it)
        } else if (Theme.isBack(event.key) || Theme.isHome(event.key)) close()
        event.accepted = true              // nothing gets to the page behind it
    }

    Rectangle { anchors.fill: parent; color: "#b3000000" }
    Rectangle {
        anchors.centerIn: parent
        width: 900 * Theme.s
        height: column.implicitHeight + 104 * Theme.s
        radius: 32 * Theme.s
        color: Theme.surface
        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 52 * Theme.s }
            spacing: 34 * Theme.s
            Row {
                spacing: 30 * Theme.s
                AppIcon { width: 208 * Theme.s; height: 128 * Theme.s; wide: true; own: root.app.icon || ""; opacity: root.kind === "pulled" ? 0.4 : 1 }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8 * Theme.s
                    Text {
                        width: column.width - 238 * Theme.s
                        text: root.kind === "update" ? qsTr("There's an update for %1").arg(root.app.name)
                            : root.kind === "pulled" ? qsTr("%1 is no longer available").arg(root.app.name) : root.app.name
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: Theme.text
                        font.pixelSize: 42 * Theme.s
                        font.weight: Font.Bold
                    }
                    Text {
                        text: root.kind === "update" ? qsTr("Version %1. You have version %2.").arg(root.app.update ? root.app.update.version : "").arg(root.app.version || "")
                            : root.kind === "pulled" ? "" : root.app.by && root.app.by !== "reely" ? qsTr("Made by %1").arg(root.app.by) : root.app.about
                        visible: text.length > 0
                        textFormat: Text.PlainText
                        color: Theme.textDim
                        font.pixelSize: 25 * Theme.s
                    }
                }
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.kind === "update" ? qsTr("The new version wants to connect to more websites than before, so reely asks you first.")
                    : root.kind === "pulled" ? qsTr("The app has been taken out of the store and no longer works. This is the reason:") : root.app.more || ""
                textFormat: Text.PlainText
                color: Theme.text
                wrapMode: Text.WordWrap
                lineHeight: 1.25
                font.pixelSize: 27 * Theme.s
            }
            Rectangle {
                width: parent.width
                height: reach.implicitHeight + 52 * Theme.s
                radius: 20 * Theme.s
                color: "#121318"
                Column {
                    id: reach
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 26 * Theme.s }
                    spacing: 10 * Theme.s
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                        text: root.kind === "update" ? qsTr("It also wants to connect to %1.").arg(root.listed(root.app.update ? root.app.update.sites : []))
                            : root.kind === "pulled" ? root.app.pulled || qsTr("No reason was given.")
                            : (root.app.sites || []).length === 0 ? qsTr("This app doesn't use the internet at all.")
                            : (root.app.sites || []).includes("sepiasearch.org") ? qsTr("This app can only connect to %1, and to the PeerTube sites that the videos are on.").arg(root.listed(root.app.sites))
                            : (root.app.sites || []).includes("radio-browser.info") ? qsTr("This app can only connect to %1, and to the radio stations you choose.").arg(root.listed(root.app.sites))
                            : (root.app.sites || []).includes("itunes.apple.com") ? qsTr("This app can only connect to %1, and to the sites of the podcasts you choose.").arg(root.listed(root.app.sites))
                            : qsTr("This app can only connect to %1.").arg(root.listed(root.app.sites || []))
                        color: Theme.text
                        font.pixelSize: 25 * Theme.s
                        font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: root.kind === "update" ? qsTr("If you choose Not now, you can keep using the version you have.")
                            : root.kind === "pulled" ? qsTr("Everything you saved in the app is kept until you remove it.")
                            : qsTr("It can’t see your films, your files or anything else on your home network.")
                        color: Theme.textDim
                        font.pixelSize: 25 * Theme.s
                    }
                }
            }
            Row {
                spacing: 20 * Theme.s
                Repeater {
                    model: root.choices
                    Rectangle {
                        required property int index
                        required property var modelData
                        readonly property bool on: root.at === index
                        width: label.implicitWidth + 64 * Theme.s
                        height: 68 * Theme.s
                        radius: height / 2
                        color: on ? Theme.text : "#2a2d35"
                        Text {
                            id: label
                            anchors.centerIn: parent
                            text: parent.modelData.label
                            color: parent.on ? Theme.background : Theme.text
                            font.pixelSize: 28 * Theme.s
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }
}
