import QtQuick
import Reely

// A sign-in typed on the TV: a few fields on the left, a keyboard on the
// right. The field being typed in has a coloured border and a blinking
// caret, and the line under the keyboard says which one it is. Letters can
// also come from a USB keyboard or the phone's keyboard (they arrive as key
// presses), wherever the focus is; Enter then goes to the next field.
//
// fields: [{ key, label, placeholder, secret, small }]: secret shows dots
// (the last letter typed stays readable for a moment), small types small
// letters only (addresses). submitted(values) gets { key: text }.
FocusScope {
    id: root

    property string title
    property string hint
    property var fields: []
    property string submitLabel: qsTr("Connect")
    property string otherLabel: ""      // a third button, like "Use an API key instead"
    signal other()
    property string error: ""
    property string status: ""          // "Signing in…" and so on
    signal submitted(var values)
    signal cancelled()

    property var values: ({})
    property int field: 0               // which field the keyboard types into
    property bool caps: false
    property bool symbols: false
    property bool typing: false         // the last letters came from a keyboard or the phone
    property bool peek: false           // the last letter of a secret field is shown
    property bool tried: false          // an error shows only after Connect
    property string notice: ""          // why this form came up, until typing starts

    function open(start, why) {
        notice = why || ""
        const v = {}
        for (const f of fields) v[f.key] = (start && start[f.key]) || ""
        values = v
        field = 0
        for (let i = 0; i < fields.length; ++i) if (!values[fields[i].key]) { field = i; break }
        caps = false; symbols = false; typing = false; tried = false
        keyboard.index = 0
        keyboard.forceActiveFocus()
    }
    function valueOf(i) { return values[fields[i].key] || "" }
    function setValue(i, s) { const v = Object.assign({}, values); v[fields[i].key] = s; values = v }
    function type(ch) {
        tried = false
        notice = ""
        const f = fields[field]
        if (!f) return
        if (f.small) ch = ch.toLowerCase()
        if (valueOf(field).length < 300) setValue(field, valueOf(field) + ch)
        if (f.secret) { peek = true; peekTimer.restart() }
    }
    function erase() { tried = false; peek = false; setValue(field, valueOf(field).slice(0, -1)) }
    function next() {
        typing = false
        if (field < fields.length - 1) field = field + 1
        else submit()
    }
    function submit() { typing = false; tried = true; root.submitted(Object.assign({}, values)) }
    function shown(i) {
        const s = valueOf(i)
        if (!fields[i].secret) return s
        if (peek && i === field && s.length > 0) return "•".repeat(s.length - 1) + s.slice(-1)
        return "•".repeat(s.length)
    }

    Timer { id: peekTimer; interval: 1500; onTriggered: root.peek = false }

    readonly property bool takesText: true   // see RemoteInput
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace) {
            erase()
        } else if (event.key === Qt.Key_Tab) {
            field = (field + 1) % fields.length
        } else if (event.key === Qt.Key_Backtab) {
            field = (field + fields.length - 1) % fields.length
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && typing) {
            next()
        } else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))
                   && !(event.text === " " && !typing && !fields[field].secret)) {
            type(event.text)
            typing = true
        } else if (Theme.isBack(event.key)) {
            root.cancelled()
        } else {
            return
        }
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the left side: the fields and the buttons ------------------------
    Column {
        x: Theme.margin
        y: 64 * Theme.s
        width: keyboard.x - x - 90 * Theme.s
        spacing: 20 * Theme.s

        Text {
            text: root.title
            color: Theme.text
            font.pixelSize: 46 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            text: root.hint
            color: Theme.textDim
            font.pixelSize: 25 * Theme.s
            lineHeight: 1.25
            wrapMode: Text.WordWrap
            bottomPadding: 8 * Theme.s
        }
        Repeater {
            id: rows
            model: root.fields
            delegate: FieldRow {
                required property var modelData
                required property int index
                label: modelData.label
                placeholder: modelData.placeholder || ""
                which: index
                KeyNavigation.up: index > 0 ? rows.itemAt(index - 1) : null
                KeyNavigation.down: index < root.fields.length - 1 ? rows.itemAt(index + 1) : connectBtn
            }
        }
        Text {
            width: parent.width
            visible: text.length > 0
            text: root.status || (root.tried ? root.error : root.notice)
            color: root.status ? Theme.textDim : "#f0b27a"
            font.pixelSize: 25 * Theme.s
            lineHeight: 1.2
            wrapMode: Text.WordWrap
        }
        Row {
            spacing: 22 * Theme.s
            topPadding: 6 * Theme.s
            Pill {
                id: connectBtn
                label: root.submitLabel
                primary: true
                KeyNavigation.up: rows.count ? rows.itemAt(rows.count - 1) : null
                KeyNavigation.right: cancelBtn
                onClicked: root.submit()
            }
            Pill {
                id: cancelBtn
                label: qsTr("Cancel")
                KeyNavigation.up: rows.count ? rows.itemAt(rows.count - 1) : null
                KeyNavigation.left: connectBtn
                KeyNavigation.right: otherBtn.visible ? otherBtn : keyboard
                onClicked: root.cancelled()
            }
            Pill {
                id: otherBtn
                visible: root.otherLabel.length > 0
                label: root.otherLabel
                KeyNavigation.up: rows.count ? rows.itemAt(rows.count - 1) : null
                KeyNavigation.left: cancelBtn
                KeyNavigation.right: keyboard
                onClicked: root.other()
            }
        }
    }

    // ---- the keyboard ---------------------------------------------------
    // Seven columns: letters, digits and what addresses need (. : / @ - _);
    // #+= swaps the letters for more signs, for passwords.
    readonly property var letters: [
        "a", "b", "c", "d", "e", "f", "g",
        "h", "i", "j", "k", "l", "m", "n",
        "o", "p", "q", "r", "s", "t", "u",
        "v", "w", "x", "y", "z", ".", "@",
        "1", "2", "3", "4", "5", "6", "7",
        "8", "9", "0", ":", "/", "-", "_"]
    readonly property var signs: [
        "!", "#", "$", "%", "&", "*", "+",
        "=", "?", "^", "~", "'", "\"", ",",
        ";", "(", ")", "[", "]", "{", "}",
        "<", ">", "|", "\\", "`", ".", "@",
        "1", "2", "3", "4", "5", "6", "7",
        "8", "9", "0", ":", "/", "-", "_"]
    readonly property var keys: (symbols ? signs : letters).concat(["caps", "signs", "space", "delete"])

    FocusScope {
        id: keyboard
        x: parent.width - width - Theme.margin
        y: 170 * Theme.s
        width: 7 * cell + 6 * gap
        height: 7 * cell * 0.84 + 6 * gap

        readonly property real cell: 92 * Theme.s
        readonly property real gap: 12 * Theme.s
        property int index: 0

        // The bottom row: ABC, #+=, space (three wide), delete (two wide).
        function rowOf(i) { return i < 42 ? Math.floor(i / 7) : 6 }
        function colOf(i) { return i < 42 ? i % 7 : [0, 1, 2, 5][i - 42] }
        function spanOf(i) { return i < 42 ? 1 : [1, 1, 3, 2][i - 42] }
        function at(row, col) { return row < 6 ? row * 7 + col : (col < 1 ? 42 : col < 2 ? 43 : col < 5 ? 44 : 45) }

        Repeater {
            model: root.keys
            delegate: Rectangle {
                required property string modelData
                required property int index
                readonly property bool special: index >= 42
                readonly property bool focused: keyboard.activeFocus && keyboard.index === index
                readonly property bool lit: (modelData === "caps" && root.caps) || (modelData === "signs" && root.symbols)
                x: keyboard.colOf(index) * (keyboard.cell + keyboard.gap)
                y: keyboard.rowOf(index) * (keyboard.cell * 0.84 + keyboard.gap)
                width: keyboard.spanOf(index) * keyboard.cell + (keyboard.spanOf(index) - 1) * keyboard.gap
                height: keyboard.cell * 0.84
                radius: 18 * Theme.s
                color: focused ? Theme.text : lit ? "#3a3d47" : Theme.surface
                scale: focused ? 1.08 : 1
                z: focused ? 1 : 0
                Behavior on scale { NumberAnimation { duration: Theme.fast } }
                Text {
                    anchors.centerIn: parent
                    text: parent.modelData === "caps" ? "ABC"
                        : parent.modelData === "signs" ? (root.symbols ? "abc" : "#+=")
                        : parent.modelData === "space" ? qsTr("space")
                        : parent.modelData === "delete" ? qsTr("delete")
                        : (root.caps ? parent.modelData.toUpperCase() : parent.modelData)
                    color: parent.focused ? Theme.background : (parent.special && !parent.lit ? Theme.textDim : Theme.text)
                    font.pixelSize: (parent.special ? 26 : 34) * Theme.s
                    font.weight: Font.DemiBold
                }
            }
        }

        Keys.onPressed: event => {
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && root.typing) {
                root.next()
                event.accepted = true
                return
            }
            if (event.key !== Qt.Key_Backspace) root.typing = false
            const r = rowOf(index), c = colOf(index)
            if (event.key === Qt.Key_Left) {
                if (c > 0) index = at(r, c - 1)
                else rows.itemAt(root.field).forceActiveFocus()
            } else if (event.key === Qt.Key_Right) {
                const n = c + spanOf(index)
                if (n < 7) index = at(r, n)
            } else if (event.key === Qt.Key_Up) {
                if (r > 0) index = r === 6 ? at(5, c + (index === 44 ? 1 : 0)) : at(r - 1, c)
            } else if (event.key === Qt.Key_Down) {
                if (r < 6) index = at(r + 1, c)
                else connectBtn.forceActiveFocus()
            } else if (Theme.isSelect(event.key)) {
                const k = root.keys[index]
                if (k === "delete") root.erase()
                else if (k === "caps") root.caps = !root.caps
                else if (k === "signs") root.symbols = !root.symbols
                else if (k === "space") root.type(" ")
                else root.type(root.caps ? k.toUpperCase() : k)
            } else {
                return
            }
            event.accepted = true
        }
    }

    Text {
        anchors { horizontalCenter: keyboard.horizontalCenter; top: keyboard.bottom; topMargin: 30 * Theme.s }
        width: keyboard.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: qsTr("Typing in: %1").arg(root.fields[root.field] ? root.fields[root.field].label : "")
              + "\n" + qsTr("Left: another field · Down: %1").arg(root.submitLabel)
        color: Theme.textDim
        font.pixelSize: 23 * Theme.s
        lineHeight: 1.3
    }

    // ---- parts ------------------------------------------------------------
    component FieldRow: Rectangle {
        id: fieldRow
        property string label
        property string placeholder
        property int which
        readonly property bool current: root.field === which
        readonly property string text: root.shown(which)
        width: parent ? parent.width : 0
        height: 118 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? "#262932" : Theme.surface
        border.width: activeFocus || (current && keyboard.activeFocus) ? 4 * Theme.s : 0
        border.color: activeFocus ? Theme.text : Theme.accent
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Column {
            anchors { left: parent.left; leftMargin: 32 * Theme.s; right: parent.right; rightMargin: 32 * Theme.s
                      verticalCenter: parent.verticalCenter }
            spacing: 6 * Theme.s
            Text {
                text: fieldRow.label
                color: fieldRow.current ? Theme.accent : Theme.textDim
                font.pixelSize: 22 * Theme.s
                font.weight: fieldRow.current ? Font.DemiBold : Font.Normal
            }
            Row {
                width: parent.width
                spacing: 4 * Theme.s
                Text {
                    width: Math.min(implicitWidth, parent.width - 10 * Theme.s)
                    elide: Text.ElideLeft
                    text: fieldRow.text.length > 0 ? fieldRow.text : fieldRow.placeholder
                    color: fieldRow.text.length > 0 ? Theme.text : "#6d717a"
                    font.pixelSize: 34 * Theme.s
                    font.weight: fieldRow.text.length > 0 ? Font.Medium : Font.Normal
                }
                Rectangle {   // the caret, while the keyboard types here
                    anchors.verticalCenter: parent.verticalCenter
                    width: 3 * Theme.s; height: 38 * Theme.s
                    color: Theme.accent
                    visible: fieldRow.current && (keyboard.activeFocus || root.typing)
                    SequentialAnimation on opacity {
                        running: fieldRow.current && keyboard.activeFocus
                        loops: Animation.Infinite
                        NumberAnimation { to: 0; duration: 500 }
                        NumberAnimation { to: 1; duration: 500 }
                    }
                }
            }
        }
        // OK or Right: type into this one with the keyboard.
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key) || event.key === Qt.Key_Right) {
                root.field = fieldRow.which
                keyboard.forceActiveFocus()
                event.accepted = true
            }
        }
        onActiveFocusChanged: if (activeFocus) root.field = fieldRow.which
    }

    component Pill: Rectangle {
        id: btn
        property string label
        property bool primary: false
        signal clicked()
        height: 86 * Theme.s
        width: t.implicitWidth + 90 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? Theme.text : primary ? Theme.accent : Theme.surface
        scale: activeFocus ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        Text {
            id: t
            anchors.centerIn: parent
            text: btn.label
            color: btn.activeFocus || btn.primary ? Theme.background : Theme.text
            font.pixelSize: 31 * Theme.s
            font.weight: Font.DemiBold
        }
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { btn.clicked(); event.accepted = true }
        }
    }
}
