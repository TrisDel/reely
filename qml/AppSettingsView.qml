import QtQuick
import QtQuick.Controls
import Reely

// What people can choose for an app from the store ("reely": 8): a list of
// choices and switches. Left and right change a choice, OK too; a switch
// goes on and off with OK. It's kept at once, and the app's first page is
// asked again.
FocusScope {
    id: root

    property string app: ""
    property var items: []

    // reely's own first: may it show messages over what plays?
    function reload() {
        const own = Videos.about(app).watch > 0
            ? [{ id: "@notes", label: qsTr("Short messages over what plays"), kind: "switch", value: Videos.notesAllowed(app) }] : []
        items = own.concat(Videos.settings(app))
    }
    Component.onCompleted: reload()
    Connections { target: Videos; function onSettingsChanged(app) { if (app === root.app) root.reload() } }
    StackView.onActivated: { reload(); list.forceActiveFocus() }

    function change(i, step) {
        const s = items[i]
        if (!s) return
        if (s.id === "@notes") {
            Videos.setNotesAllowed(app, !s.value)
            return
        }
        if (s.kind === "switch") {
            Videos.setSetting(app, s.id, !s.value)
            return
        }
        const at = s.choices.findIndex(c => c.value === s.value)
        const next = (at + step + s.choices.length) % s.choices.length
        Videos.setSetting(app, s.id, s.choices[next].value)
    }
    function shown(s) {
        if (s.kind === "switch") return s.value ? qsTr("On") : qsTr("Off")
        const c = s.choices.find(c => c.value === s.value)
        return c ? c.label : ""
    }

    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: qsTr("Settings for %1").arg(Videos.appName(root.app))
        color: Theme.text
        textFormat: Text.PlainText
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        id: hint
        anchors { left: heading.left; top: heading.bottom; topMargin: 14 * Theme.s }
        text: qsTr("Left and right change a choice. What you choose is kept right away.")
        color: Theme.textDim
        textFormat: Text.PlainText
        font.pixelSize: 26 * Theme.s
    }
    ListView {
        id: list
        anchors { left: parent.left; leftMargin: Theme.margin; top: hint.bottom; topMargin: 40 * Theme.s; bottom: parent.bottom }
        width: Math.min(1100 * Theme.s, parent.width - 2 * Theme.margin)
        spacing: 14 * Theme.s
        focus: true
        clip: true
        keyNavigationEnabled: true
        highlightMoveDuration: Theme.normal
        model: root.items.length
        delegate: Rectangle {
            id: line
            required property int index
            readonly property var s: root.items[index] || ({})
            readonly property bool on: list.activeFocus && ListView.isCurrentItem
            width: list.width
            height: 96 * Theme.s
            radius: 18 * Theme.s
            color: on ? Theme.text : Theme.surface
            Text {
                anchors { left: parent.left; leftMargin: 36 * Theme.s; verticalCenter: parent.verticalCenter; right: value.left; rightMargin: 30 * Theme.s }
                text: line.s.label || ""
                color: line.on ? Theme.background : Theme.text
                font.pixelSize: 32 * Theme.s
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            Row {
                id: value
                anchors { right: parent.right; rightMargin: 36 * Theme.s; verticalCenter: parent.verticalCenter }
                spacing: 18 * Theme.s
                Text {
                    visible: line.s.kind === "choice"
                    text: "‹"
                    color: line.on ? Theme.background : Theme.textDim
                    font.pixelSize: 36 * Theme.s
                }
                Text {
                    text: root.shown(line.s)
                    color: line.on ? Theme.background : Theme.text
                    font.pixelSize: 30 * Theme.s
                    textFormat: Text.PlainText
                }
                Text {
                    visible: line.s.kind === "choice"
                    text: "›"
                    color: line.on ? Theme.background : Theme.textDim
                    font.pixelSize: 36 * Theme.s
                }
                Rectangle {   // a switch
                    visible: line.s.kind === "switch"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 76 * Theme.s; height: 42 * Theme.s; radius: height / 2
                    color: line.s.value ? Theme.accent : (line.on ? "#9a9da5" : "#3a3d45")
                    Rectangle {
                        width: 34 * Theme.s; height: width; radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        x: line.s.value ? parent.width - width - 4 * Theme.s : 4 * Theme.s
                        color: "white"
                        Behavior on x { NumberAnimation { duration: Theme.fast } }
                    }
                }
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Left) root.change(currentIndex, -1)
            else if (event.key === Qt.Key_Right) root.change(currentIndex, 1)
            else if (Theme.isSelect(event.key)) root.change(currentIndex, 1)
            else return
            event.accepted = true
        }
    }
}
