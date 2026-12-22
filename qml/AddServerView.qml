import QtQuick
import QtQuick.Controls
import Reely

// "Add a server": Jellyfin or Plex. Shown on first start, and from "Add a
// server" in the server list. Servers found on the network are listed on
// their card, so you can see they're there before signing in.
//   Left / Right   choose     Select   continue     Back   cancel
FocusScope {
    id: root

    signal jellyfinChosen()
    signal plexChosen()

    property int choice: 0   // 0 Jellyfin, 1 Plex

    function found(kind) { return Library.discoveredServers.filter(d => d.kind === kind) }

    StackView.onActivated: {
        Library.discoverServers()
        forceActiveFocus()
    }
    // Ask the network again now and then: discovery replies can get lost.
    Timer { interval: 3000; repeat: true; running: root.StackView.status === StackView.Active
            onTriggered: Library.discoverServers() }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Column {
        x: Theme.margin
        y: 110 * Theme.s
        width: parent.width - 2 * Theme.margin
        spacing: 14 * Theme.s
        Text { text: qsTr("Add a server"); color: Theme.text; font.pixelSize: 54 * Theme.s; font.weight: Font.Bold }
        Text {
            text: qsTr("Where are your films and shows?")
            color: Theme.textDim
            font.pixelSize: 28 * Theme.s
        }
    }

    Row {
        id: cards
        anchors.horizontalCenter: parent.horizontalCenter
        y: 330 * Theme.s
        spacing: 48 * Theme.s

        Repeater {
            model: [
                { kind: "jellyfin", title: "Jellyfin", letter: "J",
                  detail: qsTr("Sign in with Quick Connect or a password.") },
                { kind: "plex", title: "Plex", letter: "P",
                  detail: qsTr("Sign in with your Plex account: enter a code on your phone. Your own servers and the ones friends share with you.") }
            ]
            delegate: Rectangle {
                id: card
                required property var modelData
                required property int index
                readonly property bool focused: root.activeFocus && root.choice === index
                readonly property var servers: root.found(modelData.kind)
                width: 620 * Theme.s
                height: 360 * Theme.s
                radius: 28 * Theme.s
                color: focused ? Theme.text : Theme.surface
                scale: focused ? 1.04 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: Theme.fast } }

                Column {
                    anchors { fill: parent; margins: 44 * Theme.s }
                    spacing: 20 * Theme.s
                    Row {
                        spacing: 22 * Theme.s
                        Rectangle {
                            width: 64 * Theme.s; height: width; radius: 16 * Theme.s
                            color: card.modelData.kind === "plex" ? "#3b2f12" : "#2a3a4a"
                            Text {
                                anchors.centerIn: parent
                                text: card.modelData.letter
                                color: card.modelData.kind === "plex" ? "#e5a00d" : "#8fd0ec"
                                font.pixelSize: 34 * Theme.s
                                font.weight: Font.Bold
                            }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: card.modelData.title
                            color: card.focused ? Theme.background : Theme.text
                            font.pixelSize: 42 * Theme.s
                            font.weight: Font.Bold
                        }
                    }
                    Text {
                        width: parent.width
                        text: card.modelData.detail
                        wrapMode: Text.WordWrap
                        color: card.focused ? "#4a4d55" : Theme.textDim
                        font.pixelSize: 25 * Theme.s
                        lineHeight: 1.15
                    }
                }
                Column {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 44 * Theme.s }
                    spacing: 8 * Theme.s
                    Repeater {
                        model: card.servers.slice(0, 2)
                        Row {
                            required property var modelData
                            spacing: 12 * Theme.s
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 14 * Theme.s; height: width; radius: width / 2; color: "#5fd38a"
                            }
                            Text {
                                text: qsTr("Found on your network: %1").arg(modelData.name)
                                color: card.focused ? "#4a4d55" : Theme.textDim
                                font.pixelSize: 22 * Theme.s
                                elide: Text.ElideRight
                                width: card.width - 120 * Theme.s
                            }
                        }
                    }
                }
            }
        }
    }

    Text {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 80 * Theme.s }
        text: qsTr("Left / Right to choose   ·   Select to continue   ·   Back to cancel")
        color: Theme.textDim
        font.pixelSize: 22 * Theme.s
    }

    Keys.onPressed: event => {
        const k = event.key
        if (k === Qt.Key_Left) root.choice = 0
        else if (k === Qt.Key_Right) root.choice = 1
        else if (Theme.isSelect(k)) { if (root.choice === 0) root.jellyfinChosen(); else root.plexChosen() }
        else return
        event.accepted = true
    }
}
