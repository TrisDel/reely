import QtQuick
import Reely

// The admin login for the box being installed, typed on the TV: a name and
// a password (shown while typing, so it can be checked: no second field).
// Typed with the on-screen keyboard and the remote, a USB keyboard, or the
// phone's keyboard (its letters arrive as key presses). The installer
// checks it as it checks the phone page's (Installer.setAdminLogin); an SSH
// key set on the phone page is kept.
FocusScope {
    id: root

    signal finished()

    property string name: ""
    property string password: ""
    property string field: "name"        // what the keyboard types into
    property bool caps: false
    property string error: ""
    // The last input was typed (a keyboard, or the phone's): then Enter means
    // "next" (name → password → save), not the on-screen key under focus.
    property bool typing: false

    readonly property var keys: [
        "a", "b", "c", "d", "e", "f", "g",
        "h", "i", "j", "k", "l", "m", "n",
        "o", "p", "q", "r", "s", "t", "u",
        "v", "w", "x", "y", "z", "-", ".",
        "1", "2", "3", "4", "5", "6", "7",
        "8", "9", "0", "!", "@", "#", "_",
        "caps", "space", "delete"]

    function open() {
        name = Installer.adminName
        password = ""
        field = name.length > 0 ? "password" : "name"
        caps = false
        error = ""
        typing = false
        keyboard.index = 0
        keyboard.forceActiveFocus()
    }
    function type(ch) {
        error = ""
        if (field === "name") {
            if (ch !== " " && name.length < 32) name += ch.toLowerCase()   // login names are small letters
        } else if (password.length < 200) {
            password += ch
        }
    }
    function erase() {
        error = ""
        if (field === "name") name = name.slice(0, -1)
        else password = password.slice(0, -1)
    }
    function save() {
        const problem = Installer.setAdminLogin(name, password)
        if (problem) {
            error = problem
            // Back to what needs fixing.
            field = /name/i.test(problem) ? "name" : "password"
            keyboard.forceActiveFocus()
        } else {
            password = ""
            root.finished()
        }
    }
    function remove() {
        Installer.clearAdmin()
        password = ""
        root.finished()
    }
    function next() {
        typing = false
        if (field === "name") field = "password"
        else save()
    }
    function focusField() { (field === "name" ? nameRow : passwordRow).forceActiveFocus() }

    readonly property bool takesText: true   // see RemoteInput
    // Letters from a keyboard or the phone, wherever the focus is.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace) {
            erase()
        } else if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
            field = field === "name" ? "password" : "name"
        } else if (event.text.length === 1 && event.text.charCodeAt(0) > 32
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            type(event.text)
            typing = true
        } else if (event.text === " " && field === "password") {
            type(" ")
        } else if (Theme.isBack(event.key)) {
            password = ""
            root.finished()                   // nothing saved
        } else {
            return
        }
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the left side: what's typed, and the buttons --------------------
    Column {
        x: 132 * Theme.s
        y: 110 * Theme.s
        width: keyboard.x - x - 110 * Theme.s
        spacing: 22 * Theme.s

        Text {
            text: qsTr("Admin login")
            color: Theme.text
            font.pixelSize: 62 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            text: qsTr("You can use this to log in to the box later over SSH, with sudo. It's optional: reely works fine without it, but then nobody can log in to the box itself.")
            color: Theme.textDim
            font.pixelSize: 27 * Theme.s
            lineHeight: 1.3
            wrapMode: Text.WordWrap
            bottomPadding: 12 * Theme.s
        }

        FieldRow {
            id: nameRow
            label: qsTr("Name")
            value: root.name
            placeholder: qsTr("small letters, like sam")
            which: "name"
            KeyNavigation.down: passwordRow
        }
        FieldRow {
            id: passwordRow
            label: qsTr("Password · shown, so you can check it")
            value: root.password
            placeholder: Installer.adminName ? qsTr("leave empty to keep it") : qsTr("at least 6 characters")
            which: "password"
            KeyNavigation.up: nameRow
            KeyNavigation.down: saveBtn
        }

        Text {
            width: parent.width
            text: root.error ? root.error : qsTr("An SSH key can be added on the phone page (Settings → Install).")
            color: root.error ? "#f0b27a" : Theme.textDim
            font.pixelSize: 24 * Theme.s
            lineHeight: 1.25
            wrapMode: Text.WordWrap
        }

        Row {
            spacing: 22 * Theme.s
            topPadding: 8 * Theme.s
            Pill {
                id: saveBtn
                label: qsTr("Save")
                primary: true
                KeyNavigation.up: passwordRow
                KeyNavigation.right: cancelBtn
                onClicked: root.save()
            }
            Pill {
                id: cancelBtn
                label: qsTr("Cancel")
                KeyNavigation.up: passwordRow
                KeyNavigation.left: saveBtn
                KeyNavigation.right: removeBtn.visible ? removeBtn : keyboard
                onClicked: { root.password = ""; root.finished() }
            }
            Pill {
                id: removeBtn
                visible: Installer.adminName.length > 0
                label: qsTr("Remove")
                KeyNavigation.up: passwordRow
                KeyNavigation.left: cancelBtn
                KeyNavigation.right: keyboard
                onClicked: root.remove()
            }
        }
    }

    // ---- the keyboard ----------------------------------------------------
    FocusScope {
        id: keyboard
        x: parent.width - width - 132 * Theme.s
        y: 150 * Theme.s
        width: 7 * cell + 6 * gap
        height: 7 * cell * 0.84 + 6 * gap

        readonly property real cell: 94 * Theme.s
        readonly property real gap: 12 * Theme.s
        property int index: 0

        function rowOf(i) { return i < 42 ? Math.floor(i / 7) : 6 }
        function colOf(i) { return i < 42 ? i % 7 : (i === 42 ? 0 : i === 43 ? 2 : 5) }
        function spanOf(i) { return i < 42 ? 1 : (i === 43 ? 3 : 2) }
        function at(row, col) { return row < 6 ? row * 7 + col : (col < 2 ? 42 : col < 5 ? 43 : 44) }

        Repeater {
            model: root.keys
            delegate: Rectangle {
                required property string modelData
                required property int index
                readonly property bool special: index >= 42
                readonly property bool focused: keyboard.activeFocus && keyboard.index === index
                readonly property bool lit: modelData === "caps" && root.caps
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
                        : parent.modelData === "space" ? qsTr("space")
                        : parent.modelData === "delete" ? qsTr("delete")
                        : (root.caps && root.field === "password" ? parent.modelData.toUpperCase() : parent.modelData)
                    color: parent.focused ? Theme.background : (parent.special && !parent.lit ? Theme.textDim : Theme.text)
                    font.pixelSize: (parent.special ? 26 : 34) * Theme.s
                    font.weight: Font.DemiBold
                }
            }
        }

        Keys.onPressed: event => {
            if (Theme.isSelect(event.key) && root.typing) {
                root.next()
                event.accepted = true
                return
            }
            if (event.key !== Qt.Key_Backspace) root.typing = false
            const r = rowOf(index), c = colOf(index)
            if (event.key === Qt.Key_Left) {
                if (c > 0) index = at(r, c - 1)
                else root.focusField()
            } else if (event.key === Qt.Key_Right) {
                const next = c + spanOf(index)
                if (next < 7) index = at(r, next)
            } else if (event.key === Qt.Key_Up) {
                if (r > 0) index = r === 6 ? at(5, c + (index === 43 ? 1 : 0)) : at(r - 1, c)
            } else if (event.key === Qt.Key_Down) {
                if (r < 6) index = at(r + 1, c)
                else saveBtn.forceActiveFocus()
            } else if (Theme.isSelect(event.key)) {
                const k = root.keys[index]
                if (k === "delete") root.erase()
                else if (k === "caps") root.caps = !root.caps
                else if (k === "space") root.type(" ")
                else root.type(root.caps && root.field === "password" ? k.toUpperCase() : k)
            } else {
                return
            }
            event.accepted = true
        }
    }

    Text {
        anchors { horizontalCenter: keyboard.horizontalCenter; top: keyboard.bottom; topMargin: 34 * Theme.s }
        text: qsTr("Typing in: %1 · press Enter on a keyboard or your phone for the next field").arg(root.field === "name" ? qsTr("Name") : qsTr("Password"))
        color: Theme.textDim
        font.pixelSize: 23 * Theme.s
    }

    // ---- parts ------------------------------------------------------------
    component FieldRow: Rectangle {
        id: fieldRow
        property string label
        property string value
        property string placeholder
        property string which
        readonly property bool current: root.field === which
        width: parent ? parent.width : 0
        height: 128 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? "#262932" : Theme.surface
        border.width: activeFocus || (current && keyboard.activeFocus) ? 4 * Theme.s : 0
        border.color: activeFocus ? Theme.accent : "#5a5d66"
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Column {
            anchors { left: parent.left; leftMargin: 32 * Theme.s; right: parent.right; rightMargin: 32 * Theme.s
                      verticalCenter: parent.verticalCenter }
            spacing: 6 * Theme.s
            Text {
                text: fieldRow.label
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
            Row {
                spacing: 4 * Theme.s
                Text {
                    text: fieldRow.value.length > 0 ? fieldRow.value : fieldRow.placeholder
                    color: fieldRow.value.length > 0 ? Theme.text : "#6d717a"
                    font.pixelSize: 36 * Theme.s
                    font.weight: fieldRow.value.length > 0 ? Font.Medium : Font.Normal
                }
                Rectangle {   // the caret, while the keyboard types here
                    anchors.verticalCenter: parent.verticalCenter
                    width: 3 * Theme.s; height: 40 * Theme.s
                    color: Theme.accent
                    visible: fieldRow.current && keyboard.activeFocus
                    SequentialAnimation on opacity {
                        running: fieldRow.current && keyboard.activeFocus
                        loops: Animation.Infinite
                        NumberAnimation { to: 0; duration: 500 }
                        NumberAnimation { to: 1; duration: 500 }
                    }
                }
            }
        }
        // OK: type into this one; Right: to the keyboard.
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
