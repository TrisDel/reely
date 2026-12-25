import QtQuick
import Reely

// Before an app from outside reely is added: what it is, and which websites
// it can reach.
FocusScope {
    id: root

    property var app: ({ name: "", about: "", more: "", sites: [] })
    property bool isOpen: false
    property bool yes: true

    signal closed()
    signal added(var app)

    function open(what) {
        app = what
        yes = true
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
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) yes = event.key === Qt.Key_Left
        else if (Theme.isSelect(event.key)) {
            const it = app, add = yes
            close()
            if (add) added(it)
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
                AppIcon { width: 208 * Theme.s; height: 128 * Theme.s; wide: true; own: root.app.icon || "" }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8 * Theme.s
                    Text { text: root.app.name; textFormat: Text.PlainText; color: Theme.text; font.pixelSize: 42 * Theme.s; font.weight: Font.Bold }
                    Text { text: root.app.about; textFormat: Text.PlainText; color: Theme.textDim; font.pixelSize: 25 * Theme.s }
                }
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.app.more || ""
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
                        text: ((root.app.sites || []).length === 1 ? qsTr("It can reach one website: %1") : qsTr("It can reach these websites: %1"))
                            .arg((root.app.sites || []).join(", "))
                        color: Theme.text
                        font.pixelSize: 25 * Theme.s
                        font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: qsTr("It can’t see your films, your files or your home network.")
                        color: Theme.textDim
                        font.pixelSize: 25 * Theme.s
                    }
                }
            }
            Row {
                spacing: 20 * Theme.s
                Repeater {
                    model: [qsTr("Add"), qsTr("Not now")]
                    Rectangle {
                        required property int index
                        required property string modelData
                        readonly property bool on: root.yes === (index === 0)
                        width: label.implicitWidth + 64 * Theme.s
                        height: 68 * Theme.s
                        radius: height / 2
                        color: on ? Theme.text : "#2a2d35"
                        Text {
                            id: label
                            anchors.centerIn: parent
                            text: parent.modelData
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
