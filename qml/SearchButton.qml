import QtQuick
import Reely

// "Search", above the tiles and on the Games page.
Rectangle {
    id: button
    signal chosen()

    width: inside.width + 88 * Theme.s
    height: 72 * Theme.s
    radius: height / 2
    color: activeFocus ? Theme.text : Theme.surface
    scale: activeFocus ? 1.06 : 1
    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

    Row {
        id: inside
        anchors.centerIn: parent
        spacing: 16 * Theme.s
        SearchGlass {
            anchors.verticalCenter: parent.verticalCenter
            size: 28 * Theme.s
            color: button.activeFocus ? Theme.background : Theme.text
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Search")
            color: button.activeFocus ? Theme.background : Theme.text
            font.pixelSize: 28 * Theme.s
            font.weight: Font.DemiBold
        }
    }
    Keys.onPressed: event => {
        if (!Theme.isSelect(event.key)) return
        button.chosen()
        event.accepted = true
    }
}
