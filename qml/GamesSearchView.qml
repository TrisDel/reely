import QtQuick
import QtQuick.Controls
import Reely

// Searching your games: at every letter, they're all on the box. The phone
// types here too, as on the other search pages (through Finder).
FocusScope {
    id: root
    objectName: "gamesSearch"

    property string text: ""
    property bool straight: false     // opened with a text: to its results
    readonly property bool takesText: !grid.activeFocus   // see RemoteInput
    readonly property var found: text.trim().length > 0 && Games.systems ? Games.search(text) : []

    property bool submitted: false
    function typing() { submitted = false; Finder.searchActive = true }
    function submit() {
        if (grid.count === 0) return
        submitted = true
        Finder.searchActive = false
        grid.currentIndex = 0
        grid.forceActiveFocus()
    }
    Connections { target: Finder; function onSearchSubmitted() { root.submit() } }

    StackView.onActivated: {
        Finder.searchOpen = true
        if (grid.activeFocus) return              // back from a game
        Finder.searchActive = true
        keyboard.forceActiveFocus()
        if (straight) { straight = false; submit() }
    }
    StackView.onDeactivated: { Finder.searchActive = false; Finder.searchOpen = false }
    Component.onDestruction: { Finder.searchActive = false; Finder.searchOpen = false }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace && !grid.activeFocus) {
            text = text.slice(0, -1)
        } else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            if (submitted) { submitted = false; text = "" }
            if (grid.activeFocus) keyboard.forceActiveFocus()
            text = (text + event.text.toLowerCase()).replace(/^\s+/, "")
        } else if (Theme.isBack(event.key) && grid.activeFocus) {
            keyboard.forceActiveFocus()
        } else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Rectangle {
        id: field
        x: Theme.margin
        y: 64 * Theme.s
        width: parent.width - 2 * Theme.margin
        height: 96 * Theme.s
        radius: 26 * Theme.s
        color: Theme.surface
        SearchGlass {
            id: glass
            anchors { left: parent.left; leftMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            size: 38 * Theme.s
            color: Theme.textDim
        }
        Text {
            anchors { left: glass.right; leftMargin: 22 * Theme.s; right: note.left; rightMargin: 30 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.length > 0 ? root.text : qsTr("Search your games")
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            color: root.text.length > 0 ? Theme.text : "#8d919a"
            font.pixelSize: 36 * Theme.s
        }
        Text {
            id: note
            anchors { right: parent.right; rightMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.trim().length === 0 ? "" : grid.count > 0 ? qsTr("%1 found").arg(grid.count) : qsTr("Nothing found")
            color: Theme.textDim
            font.pixelSize: 25 * Theme.s
        }
    }

    LetterKeys {
        id: keyboard
        focus: true
        x: Theme.margin
        anchors { top: field.bottom; topMargin: 56 * Theme.s }
        opacity: grid.activeFocus ? 0.45 : 1
        onActiveFocusChanged: if (activeFocus) root.typing()
        onTyped: s => root.text = (root.text + s).replace(/^\s+/, "")
        onErased: root.text = root.text.slice(0, -1)
        onLeftToRight: if (grid.count > 0) grid.forceActiveFocus()
    }

    GridView {
        id: grid
        anchors { left: keyboard.right; leftMargin: 70 * Theme.s; right: parent.right; top: keyboard.top; topMargin: -30 * Theme.s; bottom: parent.bottom }
        leftMargin: 20 * Theme.s
        topMargin: 30 * Theme.s
        clip: true
        interactive: false
        keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
        cellWidth: 250 * Theme.s
        cellHeight: 410 * Theme.s
        model: root.found
        onCountChanged: if (count === 0 && activeFocus) keyboard.forceActiveFocus()
        delegate: Item {
            required property var modelData
            readonly property bool focused: grid.activeFocus && GridView.isCurrentItem
            width: grid.cellWidth
            height: grid.cellHeight
            z: focused ? 2 : 0
            RomCard {
                width: 210 * Theme.s
                height: 280 * Theme.s
                rom: parent.modelData
                focused: parent.focused
                showConsole: true
                alwaysShowCaption: true
                captionWidth: width + 24 * Theme.s
            }
        }
        Keys.onPressed: event => {
            const rom = root.found[currentIndex]
            const columns = Math.max(1, Math.floor((width - leftMargin) / cellWidth))
            if (event.key === Qt.Key_Left && currentIndex % columns === 0) keyboard.forceActiveFocus()
            else if (rom && Theme.isSelect(event.key)) Games.play(rom.system, rom.name)
            else return
            event.accepted = true
        }
    }
}
