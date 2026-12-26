import QtQuick
import Reely

// Pairing a Bluetooth device: over the settings, looking for as long as it's
// open. OK pairs the one chosen, Back closes.
FocusScope {
    id: root

    property bool isOpen: false
    property string message: ""     // what went wrong
    readonly property bool busy: Bluetooth.pairing !== ""

    signal closed()
    signal paired(string name, bool connected)

    function open() {
        message = ""
        list.currentIndex = 0
        isOpen = true               // enable first: a disabled item can't take focus
        list.forceActiveFocus()
        Bluetooth.look()
    }
    function close() {
        if (!isOpen) return
        isOpen = false
        Bluetooth.stopLooking()
        closed()
    }

    Connections {
        target: Bluetooth
        enabled: root.isOpen
        function onDone(name, connected) { root.close(); root.paired(name, connected) }
        function onFailed(why) { root.message = why }
        // The dongle was pulled out.
        function onChanged() { if (Bluetooth.state !== "on") root.close() }
    }
    // BlueZ stops looking now and then (or a connection got in the way).
    Timer { interval: 4000; repeat: true; running: root.isOpen && !root.busy; onTriggered: Bluetooth.look() }

    visible: isOpen || opacity > 0
    enabled: isOpen
    opacity: isOpen ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    Rectangle { anchors.fill: parent; color: "#b3000000" }
    Rectangle {
        anchors.centerIn: parent
        width: 1180 * Theme.s
        height: column.implicitHeight + 104 * Theme.s
        radius: 36 * Theme.s
        color: "#1d1f25"
        scale: root.isOpen ? 1 : 0.94
        Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 52 * Theme.s }
            spacing: 18 * Theme.s

            Text {
                text: qsTr("Pair a Bluetooth device")
                color: Theme.text
                font.pixelSize: 46 * Theme.s
                font.weight: Font.Bold
            }
            Text {
                width: parent.width
                text: Bluetooth.code ? qsTr("Type this code on the device, and then press Enter:")
                    : root.message ? root.message
                    : qsTr("PS5 controller: take it off the cable, and hold the PS button until all its lights are off. Then hold the Create button, press the PS button as well, and hold both until the light flashes quickly. reely pairs it by itself.\n\nOn another device, switch on its pairing mode.")
                color: root.message && !Bluetooth.code ? "#f0b27a" : "#c3c6cd"
                font.pixelSize: 31 * Theme.s
                lineHeight: 1.25
                wrapMode: Text.WordWrap
            }
            Text {
                visible: Bluetooth.code !== ""
                text: Bluetooth.code
                color: Theme.accent
                font.pixelSize: 76 * Theme.s
                font.weight: Font.Bold
                font.letterSpacing: 10 * Theme.s
            }
            Item { width: 1; height: 6 * Theme.s }

            ListView {
                id: list
                width: parent.width
                height: Math.min(5, count) * 98 * Theme.s
                clip: true
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                spacing: 10 * Theme.s
                // The last row says that it's still looking.
                model: Bluetooth.found.length + 1
                onCountChanged: currentIndex = Math.min(Math.max(currentIndex, 0), count - 1)

                delegate: Rectangle {
                    id: row
                    required property int index
                    readonly property var info: Bluetooth.found[index]
                    readonly property bool focused: list.activeFocus && ListView.isCurrentItem
                    width: list.width
                    height: 88 * Theme.s
                    radius: 18 * Theme.s
                    color: focused && info ? Theme.text : focused ? "#2b2e36" : "#17191e"
                    Behavior on color { ColorAnimation { duration: Theme.fast } }
                    Text {
                        anchors { left: parent.left; leftMargin: 32 * Theme.s; right: state.left; rightMargin: 20 * Theme.s; verticalCenter: parent.verticalCenter }
                        // How many others there are says whether the dongle hears anything.
                        text: row.info ? row.info.name
                            : Bluetooth.found.length > 0 ? qsTr("Looking for more devices…")
                            : Bluetooth.nearby === 0 ? qsTr("Looking for devices…")
                            : Bluetooth.nearby === 1 ? qsTr("Looking… One other device is nearby, but it can't control reely.")
                            : qsTr("Looking… %1 other devices are nearby, but they can't control reely.").arg(Bluetooth.nearby)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: row.focused && row.info ? Theme.background : row.info ? Theme.text : Theme.textDim
                        font.pixelSize: 32 * Theme.s
                        font.weight: row.info ? Font.DemiBold : Font.Normal
                    }
                    Text {
                        id: state
                        anchors { right: parent.right; rightMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: !row.info ? "" : row.info.path === Bluetooth.pairing || (root.busy && row.focused) ? qsTr("Pairing…")
                            : row.focused ? qsTr("Press OK to pair") : ""
                        color: row.focused ? "#4a4d55" : Theme.textDim
                        font.pixelSize: 28 * Theme.s
                    }
                }

                Keys.onPressed: event => {
                    const k = event.key, device = Bluetooth.found[currentIndex]
                    if (Theme.isSelect(k)) {
                        if (device && !root.busy) { root.message = ""; Bluetooth.pair(device.path) }
                    } else if (Theme.isBack(k) || Theme.isHome(k)) {
                        root.close()
                    } else if ((k === Qt.Key_Up || k === Qt.Key_Down) && !root.busy) {
                        return   // the list moves
                    }
                    event.accepted = true
                }
            }
        }
    }
}
