import QtQuick
import Reely

// The on-screen keyboard of the search pages: a 6x6 grid of letters and
// digits, then space and delete; quick with the arrows.
FocusScope {
    id: keyboard
    width: 6 * cell + 5 * gap
    height: 7 * cell * 0.84 + 6 * gap
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    signal typed(string s)
    signal erased()
    signal leftToRight()        // Right from the last column

    readonly property var keys: "abcdefghijklmnopqrstuvwxyz1234567890".split("").concat(["space", "delete"])
    property real cell: 104 * Theme.s
    readonly property real gap: cell * 0.135
    property int index: 0

    function rowOf(i) { return i < 36 ? Math.floor(i / 6) : 6 }
    function colOf(i) { return i < 36 ? i % 6 : (i === 36 ? 0 : 3) }
    function at(row, col) { return row < 6 ? row * 6 + col : (col < 3 ? 36 : 37) }

    Repeater {
        model: keyboard.keys
        delegate: Rectangle {
            required property string modelData
            required property int index
            readonly property bool wide: index >= 36
            readonly property bool focused: keyboard.activeFocus && keyboard.index === index
            x: keyboard.colOf(index) * (keyboard.cell + keyboard.gap)
            y: keyboard.rowOf(index) * (keyboard.cell * 0.84 + keyboard.gap)
            width: wide ? 3 * keyboard.cell + 2 * keyboard.gap : keyboard.cell
            height: keyboard.cell * 0.84
            radius: keyboard.cell * 0.173
            color: focused ? Theme.text : Theme.surface
            scale: focused ? 1.08 : 1
            z: focused ? 1 : 0
            Behavior on scale { NumberAnimation { duration: Theme.fast } }
            Text {
                anchors.centerIn: parent
                text: parent.wide ? (parent.modelData === "space" ? qsTr("space") : qsTr("delete")) : parent.modelData
                color: parent.focused ? Theme.background : (parent.wide ? Theme.textDim : Theme.text)
                font.pixelSize: keyboard.cell * (parent.wide ? 0.25 : 0.327)
                font.weight: Font.DemiBold
            }
        }
    }

    Keys.onPressed: event => {
        const r = rowOf(index), c = colOf(index)
        if (event.key === Qt.Key_Left) {
            if (c > 0) index = at(r, index === 37 ? 0 : c - 1)
        } else if (event.key === Qt.Key_Right) {
            if (index === 36) index = 37
            else if (index === 37 || c === 5) keyboard.leftToRight()
            else index = at(r, c + 1)
        } else if (event.key === Qt.Key_Up) {
            if (r > 0) index = r === 6 ? at(5, index === 36 ? 0 : 3) : at(r - 1, c)
        } else if (event.key === Qt.Key_Down) {
            if (r < 6) index = at(r + 1, c)
        } else if (Theme.isSelect(event.key)) {
            const k = keys[index]
            if (k === "delete") keyboard.erased()
            else keyboard.typed(k === "space" ? " " : k)
        } else {
            return
        }
        event.accepted = true
    }
}
