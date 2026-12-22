import QtQuick
import Reely

// A pill button for the detail page. The primary one (Play/Resume) is wider
// and solid; the rest are compact. Focus turns any of them white.
Rectangle {
    id: btn

    property string icon
    property string label
    property bool primary: false
    property bool focused: false
    property bool active: false   // e.g. already a favorite / watched

    height: 76 * Theme.s
    width: row.implicitWidth + (primary ? 72 : 52) * Theme.s
    radius: height / 2
    color: focused ? Theme.text : (primary ? "#33ffffff" : "#26ffffff")
    scale: focused ? 1.06 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: Theme.fast } }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 14 * Theme.s
        Text {
            visible: btn.icon.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: btn.icon
            color: btn.focused ? Theme.background : (btn.active ? Theme.accent : Theme.text)
            font.pixelSize: 28 * Theme.s
        }
        Text {
            visible: btn.label.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: btn.label
            color: btn.focused ? Theme.background : Theme.text
            font.pixelSize: 28 * Theme.s
            font.weight: Font.DemiBold
        }
    }
}
