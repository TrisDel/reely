import QtQuick
import QtQuick.Controls
import Reely

// A row of the games on a page of its own (a kind of game, a console, or
// all of them): every game in a grid, by name, by year or by when you last
// played it. By name, the letters at the right jump straight to a letter:
// right from the last column, then up and down.
FocusScope {
    id: root
    objectName: "gamesGrid"

    property string title: ""
    property var roms: []

    property int sort: 0
    readonly property var sorts: [qsTr("A to Z"), qsTr("Newest first"), qsTr("Last played")]
    readonly property var sorted: {
        const list = roms.slice()
        const byTitle = (a, b) => a.title.localeCompare(b.title)
        if (sort === 1) list.sort((a, b) => (b.year || 0) - (a.year || 0) || byTitle(a, b))
        else if (sort === 2) list.sort((a, b) => (b.played || 0) - (a.played || 0) || byTitle(a, b))
        else list.sort(byTitle)
        return list
    }
    function letterOf(rom) {
        const c = rom.title.charAt(0).toUpperCase()
        return c >= "A" && c <= "Z" ? c : "#"
    }
    // [{letter, at}] for the letters there are
    readonly property var letters: {
        if (sort !== 0) return []
        const out = []
        sorted.forEach((r, i) => {
            const l = letterOf(r)
            if (!out.length || out[out.length - 1].letter !== l) out.push({ letter: l, at: i })
        })
        return out.length > 1 ? out : []
    }

    StackView.onActivated: if (!sortRow.activeFocus && !letterBar.activeFocus) grid.forceActiveFocus()

    Rectangle { anchors.fill: parent; color: Theme.background }

    Text {
        id: heading
        x: Theme.margin
        y: 56 * Theme.s
        text: root.title
        color: Theme.text
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    Text {
        anchors { left: heading.right; leftMargin: 18 * Theme.s; baseline: heading.baseline }
        text: qsTr("%n games", "", root.roms.length)
        color: Theme.textDim
        font.pixelSize: 24 * Theme.s
    }

    Row {
        id: sortRow
        anchors { right: parent.right; rightMargin: Theme.margin; verticalCenter: heading.verticalCenter }
        spacing: 12 * Theme.s
        property int at: 0
        onActiveFocusChanged: if (activeFocus) at = root.sort
        Keys.onLeftPressed: at = Math.max(0, at - 1)
        Keys.onRightPressed: at = Math.min(root.sorts.length - 1, at + 1)
        Keys.onDownPressed: grid.forceActiveFocus()
        Keys.onPressed: event => {
            if (!Theme.isSelect(event.key)) return
            event.accepted = true
            root.sort = at
            grid.currentIndex = 0
            grid.positionViewAtBeginning()
        }
        Repeater {
            model: root.sorts
            Rectangle {
                required property string modelData
                required property int index
                readonly property bool on: index === root.sort
                readonly property bool here: sortRow.activeFocus && sortRow.at === index
                width: sortLabel.width + 44 * Theme.s
                height: 54 * Theme.s
                radius: height / 2
                color: here ? Theme.text : on ? "#33ffffff" : "transparent"
                border.width: here || on ? 0 : 2 * Theme.s
                border.color: "#3a3d46"
                Text {
                    id: sortLabel
                    anchors.centerIn: parent
                    text: parent.modelData
                    color: parent.here ? Theme.background : parent.on ? Theme.text : Theme.textDim
                    font.pixelSize: 22 * Theme.s
                    font.weight: Font.DemiBold
                }
            }
        }
    }

    // the game you're on, in one line
    Text {
        id: about
        x: Theme.margin
        anchors { top: heading.bottom; topMargin: 14 * Theme.s }
        width: parent.width - 2 * Theme.margin
        readonly property var rom: root.sorted[grid.currentIndex]
        text: rom ? [rom.title, rom.year, rom.console, rom.genre].filter(x => x).join("  ·  ") : ""
        color: "#d6d7db"
        font.pixelSize: 23 * Theme.s
        elide: Text.ElideRight
    }

    GridView {
        id: grid
        anchors {
            left: parent.left; leftMargin: Theme.margin - 14 * Theme.s
            right: letterBar.left; rightMargin: 20 * Theme.s
            top: about.bottom; topMargin: 30 * Theme.s
            bottom: parent.bottom
        }
        topMargin: 20 * Theme.s
        leftMargin: 14 * Theme.s
        clip: true
        focus: true
        interactive: false
        keyNavigationEnabled: true
        readonly property int columns: Math.max(1, Math.floor((width - leftMargin) / (214 * Theme.s)))
        cellWidth: (width - leftMargin) / columns
        cellHeight: (cellWidth - 34 * Theme.s) * 4 / 3 + 110 * Theme.s
        highlightRangeMode: GridView.StrictlyEnforceRange
        preferredHighlightBegin: 20 * Theme.s
        preferredHighlightEnd: 20 * Theme.s + cellHeight
        highlightMoveDuration: Theme.normal
        cacheBuffer: 1200 * Theme.s
        model: root.sorted
        delegate: Item {
            required property var modelData
            required property int index
            readonly property bool focused: grid.activeFocus && GridView.isCurrentItem
            width: grid.cellWidth
            height: grid.cellHeight
            z: focused ? 2 : 0
            RomCard {
                width: parent.width - 34 * Theme.s
                height: width * 4 / 3
                rom: parent.modelData
                focused: parent.focused
                alwaysShowCaption: true
                showConsole: false
                captionWidth: width
            }
        }
        Keys.onPressed: event => {
            const rom = root.sorted[currentIndex]
            if (event.key === Qt.Key_Up && currentIndex < columns) sortRow.forceActiveFocus()
            else if (event.key === Qt.Key_Right && root.letters.length
                     && (currentIndex % columns === columns - 1 || currentIndex === count - 1)) letterBar.forceActiveFocus()
            else if (rom && Theme.isSelect(event.key)) Games.play(rom.system, rom.name)
            else return
            event.accepted = true
        }
    }

    // A to Z down the right
    Column {
        id: letterBar
        anchors { right: parent.right; rightMargin: Theme.margin - 30 * Theme.s; top: grid.top; topMargin: 20 * Theme.s }
        width: root.letters.length ? 56 * Theme.s : 0
        visible: root.letters.length > 0
        spacing: 2 * Theme.s
        property int at: 0
        readonly property int here: {
            const i = grid.currentIndex
            let at = 0
            for (let k = 0; k < root.letters.length; ++k)
                if (root.letters[k].at <= i) at = k
            return at
        }
        onActiveFocusChanged: if (activeFocus) at = here
        function jump() {
            const l = root.letters[at]
            if (!l) return
            grid.currentIndex = l.at
            grid.positionViewAtIndex(l.at, GridView.Beginning)
        }
        Keys.onUpPressed: { at = Math.max(0, at - 1); jump() }
        Keys.onDownPressed: { at = Math.min(root.letters.length - 1, at + 1); jump() }
        Keys.onLeftPressed: grid.forceActiveFocus()
        Keys.onPressed: event => {
            if (!Theme.isSelect(event.key)) return
            event.accepted = true
            grid.forceActiveFocus()
        }
        Repeater {
            model: root.letters
            Rectangle {
                required property var modelData
                required property int index
                readonly property bool on: letterBar.activeFocus ? letterBar.at === index : letterBar.here === index
                width: letterBar.width
                height: Math.min(40 * Theme.s, (root.height - letterBar.y - 30 * Theme.s) / Math.max(1, root.letters.length))
                radius: height / 2
                color: letterBar.activeFocus && on ? Theme.text : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: parent.modelData.letter
                    color: letterBar.activeFocus && parent.on ? Theme.background : parent.on ? Theme.text : "#6c707a"
                    font.pixelSize: Math.min(24 * Theme.s, parent.height * 0.7)
                    font.weight: Font.DemiBold
                }
            }
        }
    }

    Text {
        anchors.centerIn: parent
        visible: root.roms.length === 0
        text: qsTr("No games here")
        color: Theme.textDim
        font.pixelSize: 28 * Theme.s
    }
}
