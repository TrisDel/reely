import QtQuick

// A magnifying glass, drawn (no icon font needed).
Item {
    property real size: 32
    property color color: "white"
    width: size; height: size
    Rectangle {
        x: 0; y: 0
        width: parent.size * 0.68; height: width; radius: width / 2
        color: "transparent"; border.width: parent.size * 0.11; border.color: parent.color
    }
    Rectangle {
        x: parent.size * 0.56; y: parent.size * 0.56
        width: parent.size * 0.44; height: parent.size * 0.11; radius: height / 2
        color: parent.color
        rotation: 45; transformOrigin: Item.Left
    }
}
