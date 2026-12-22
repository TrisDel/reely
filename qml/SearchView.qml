import QtQuick
import QtQuick.Controls
import Reely

// Searching the library: a field on top, a keyboard on the left (a 6x6 grid
// of letters and digits, then space and delete: quick with the arrows), and
// on the right the results as you type, as shelves (Movies, Shows,
// Episodes), or the recent searches while the field is empty.
//
// The phone types here too: while this page is up, the phone remote opens
// a keyboard by itself, and its letters arrive as key presses (any printable
// key, and Backspace, adds to or takes from the search).
FocusScope {
    id: root
    objectName: "search"

    signal openItem(var item)
    signal actionsRequested(var item)

    property string text: ""
    onTextChanged: Library.search(text)

    readonly property var keys: "abcdefghijklmnopqrstuvwxyz1234567890".split("").concat(["space", "delete"])
    readonly property var shelvesModel: {
        const out = []
        // (counts in the binding: re-evaluated when results arrive)
        if (Library.searchMovies.count > 0) out.push({ title: qsTr("Movies"), model: Library.searchMovies, landscape: false })
        if (Library.searchShows.count > 0) out.push({ title: qsTr("Shows"), model: Library.searchShows, landscape: false })
        if (Library.searchEpisodes.count > 0) out.push({ title: qsTr("Episodes"), model: Library.searchEpisodes, landscape: true })
        return out
    }
    readonly property bool inResults: shelves.activeFocus || recent.activeFocus

    function type(s) { text = (text + s).replace(/^\s+/, "") }
    function erase() { text = text.slice(0, -1) }
    function open(item) {
        Library.rememberSearch(text)
        root.openItem(item)
    }

    StackView.onActivated: {
        Library.searchActive = true
        keyboard.forceActiveFocus()
    }
    StackView.onDeactivated: Library.searchActive = false
    Component.onDestruction: Library.searchActive = false
    Component.onCompleted: Library.search("")

    // Letters from the phone (or a keyboard): wherever the focus is.
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace) {
            erase()
        } else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            type(event.text.toLowerCase())
        } else if (Theme.isBack(event.key) && root.inResults) {
            keyboard.forceActiveFocus()   // back to typing first, then out
        } else {
            return
        }
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the field -------------------------------------------------------
    Rectangle {
        id: field
        x: Theme.margin
        y: 64 * Theme.s
        width: parent.width - 2 * Theme.margin
        height: 96 * Theme.s
        radius: 26 * Theme.s
        color: Theme.surface

        Row {
            anchors { left: parent.left; leftMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            spacing: 22 * Theme.s
            SearchIcon { size: 38 * Theme.s; color: Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.text.length > 0 ? root.text : qsTr("Movies, shows, episodes")
                color: root.text.length > 0 ? Theme.text : "#8d919a"
                font.pixelSize: 36 * Theme.s
                font.weight: root.text.length > 0 ? Font.Medium : Font.Normal
            }
            Rectangle {   // the caret, while typing
                anchors.verticalCenter: parent.verticalCenter
                width: 3 * Theme.s; height: 44 * Theme.s
                color: Theme.accent
                visible: keyboard.activeFocus
                SequentialAnimation on opacity {
                    running: keyboard.activeFocus
                    loops: Animation.Infinite
                    NumberAnimation { to: 0; duration: 500 }
                    NumberAnimation { to: 1; duration: 500 }
                }
            }
        }
        Text {
            anchors { right: parent.right; rightMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            visible: root.text.length > 0
            text: Library.searching ? qsTr("Searching…")
                : root.shelvesModel.length === 0 ? qsTr("Nothing found")
                : qsTr("%1 found").arg(Library.searchMovies.count + Library.searchShows.count + Library.searchEpisodes.count)
            color: Theme.textDim
            font.pixelSize: 25 * Theme.s
        }
    }

    // ---- the keyboard ----------------------------------------------------
    FocusScope {
        id: keyboard
        x: Theme.margin
        anchors { top: field.bottom; topMargin: 56 * Theme.s }
        width: 6 * cell + 5 * gap
        height: 7 * cell * 0.84 + 6 * gap
        opacity: root.inResults ? 0.45 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }

        readonly property real cell: 104 * Theme.s
        readonly property real gap: 14 * Theme.s
        property int index: 0

        function rowOf(i) { return i < 36 ? Math.floor(i / 6) : 6 }
        function colOf(i) { return i < 36 ? i % 6 : (i === 36 ? 0 : 3) }
        function at(row, col) { return row < 6 ? row * 6 + col : (col < 3 ? 36 : 37) }

        Repeater {
            model: root.keys
            delegate: Rectangle {
                required property string modelData
                required property int index
                readonly property bool wide: index >= 36
                readonly property bool focused: keyboard.activeFocus && keyboard.index === index
                x: keyboard.colOf(index) * (keyboard.cell + keyboard.gap)
                y: keyboard.rowOf(index) * (keyboard.cell * 0.84 + keyboard.gap)
                width: wide ? 3 * keyboard.cell + 2 * keyboard.gap : keyboard.cell
                height: keyboard.cell * 0.84
                radius: 18 * Theme.s
                color: focused ? Theme.text : Theme.surface
                scale: focused ? 1.08 : 1
                z: focused ? 1 : 0
                Behavior on scale { NumberAnimation { duration: Theme.fast } }
                Text {
                    anchors.centerIn: parent
                    text: parent.wide ? (parent.modelData === "space" ? qsTr("space") : qsTr("delete")) : parent.modelData
                    color: parent.focused ? Theme.background : (parent.wide ? Theme.textDim : Theme.text)
                    font.pixelSize: (parent.wide ? 26 : 34) * Theme.s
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
                else if (index === 37 || c === 5) root.toResults()
                else index = at(r, c + 1)
            } else if (event.key === Qt.Key_Up) {
                if (r > 0) index = r === 6 ? at(5, index === 36 ? 0 : 3) : at(r - 1, c)
                else root.leave()
            } else if (event.key === Qt.Key_Down) {
                if (r < 6) index = at(r + 1, c)
            } else if (Theme.isSelect(event.key)) {
                const k = root.keys[index]
                if (k === "delete") root.erase()
                else root.type(k === "space" ? " " : k)
            } else {
                return
            }
            event.accepted = true
        }
    }

    function toResults() {
        if (shelves.count > 0) shelves.forceActiveFocus()
        else if (recent.visible && recent.count > 0) recent.forceActiveFocus()
    }
    function leave() { }   // Up from the top row: nothing above the keyboard

    // ---- the right side: results, or recent searches --------------------
    Item {
        id: right
        anchors { left: keyboard.right; leftMargin: 90 * Theme.s; right: parent.right; top: keyboard.top; bottom: parent.bottom }
        clip: true

        // Recent searches (field empty)
        Column {
            visible: root.text.length === 0
            width: parent.width - Theme.margin
            spacing: 18 * Theme.s
            Text {
                visible: recent.count > 0
                text: qsTr("RECENT SEARCHES")
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
                font.weight: Font.DemiBold
                font.letterSpacing: 2 * Theme.s
            }
            ListView {
                id: recent
                width: parent.width
                height: contentHeight
                interactive: false
                model: Library.recentSearches
                delegate: Rectangle {
                    required property string modelData
                    readonly property bool focused: recent.activeFocus && ListView.isCurrentItem
                    width: Math.min(recent.width, label.implicitWidth + 48 * Theme.s)
                    height: 68 * Theme.s
                    radius: 16 * Theme.s
                    color: focused ? Theme.text : "transparent"
                    Text {
                        id: label
                        anchors { left: parent.left; leftMargin: 24 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: parent.modelData
                        color: parent.focused ? Theme.background : Theme.text
                        font.pixelSize: 32 * Theme.s
                    }
                }
                Keys.onPressed: event => {
                    if (Theme.isSelect(event.key) && currentIndex >= 0) {
                        root.text = Library.recentSearches[currentIndex]
                        keyboard.forceActiveFocus()
                    } else if (event.key === Qt.Key_Left) {
                        keyboard.forceActiveFocus()
                    } else return
                    event.accepted = true
                }
            }
            Rectangle {
                width: parent.width
                height: hint.implicitHeight + 52 * Theme.s
                radius: 22 * Theme.s
                color: "#15171c"
                Row {
                    id: hint
                    anchors { left: parent.left; leftMargin: 30 * Theme.s; right: parent.right; rightMargin: 30 * Theme.s; verticalCenter: parent.verticalCenter }
                    spacing: 22 * Theme.s
                    Rectangle {   // a phone
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26 * Theme.s; height: 44 * Theme.s; radius: 6 * Theme.s
                        color: "transparent"; border.width: 3 * Theme.s; border.color: Theme.accent
                    }
                    Text {
                        width: parent.width - 60 * Theme.s
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Quicker on your phone: open the remote and its keyboard comes up by itself.")
                        color: Theme.textDim
                        font.pixelSize: 26 * Theme.s
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }

        // Results
        ListView {
            id: shelves
            anchors.fill: parent
            visible: root.text.length > 0
            model: root.shelvesModel
            spacing: 26 * Theme.s
            interactive: false
            highlightRangeMode: ListView.StrictlyEnforceRange
            preferredHighlightBegin: 0
            preferredHighlightEnd: 1
            highlightMoveDuration: Theme.normal
            highlightMoveVelocity: -1

            delegate: FocusScope {
                id: shelf
                required property var modelData
                focus: ListView.isCurrentItem
                width: shelves.width
                height: heading.height + 20 * Theme.s + cards.height
                opacity: shelves.activeFocus && !ListView.isCurrentItem ? 0.55 : 1

                Text {
                    id: heading
                    text: shelf.modelData.title
                    color: shelf.activeFocus ? Theme.text : Theme.textDim
                    font.pixelSize: 28 * Theme.s
                    font.weight: Font.DemiBold
                }
                ListView {
                    id: cards
                    anchors { top: heading.bottom; topMargin: 20 * Theme.s; left: parent.left; right: parent.right }
                    height: (shelf.modelData.landscape ? Theme.landscapeHeight : Theme.posterHeight) + 70 * Theme.s
                    orientation: ListView.Horizontal
                    spacing: 30 * Theme.s
                    focus: true
                    interactive: false
                    keyNavigationEnabled: true
                    highlightRangeMode: ListView.StrictlyEnforceRange
                    preferredHighlightBegin: 20 * Theme.s
                    preferredHighlightEnd: preferredHighlightBegin + (shelf.modelData.landscape ? Theme.landscapeWidth : Theme.posterWidth)
                    highlightMoveDuration: Theme.normal
                    highlightMoveVelocity: -1
                    leftMargin: 20 * Theme.s
                    model: shelf.modelData.model

                    delegate: PosterCard {
                        y: 12 * Theme.s
                        landscape: shelf.modelData.landscape
                        focused: cards.activeFocus && ListView.isCurrentItem
                        imageUrl: shelf.modelData.landscape ? model.thumbUrl : model.posterUrl
                        title: model.name
                        caption: shelf.modelData.landscape ? model.subtitle : model.name
                        progress: model.progress
                        played: model.played
                        alwaysShowCaption: true
                    }

                    Keys.onPressed: event => {
                        const it = shelf.modelData.model.get(currentIndex)
                        if (Theme.isSelect(event.key) && it && it.itemId) root.open(it)
                        else if (Theme.isMenu(event.key) && it && it.itemId) root.actionsRequested(it)
                        else if (event.key === Qt.Key_Left && currentIndex === 0) keyboard.forceActiveFocus()
                        else return
                        event.accepted = true
                    }
                }
            }
        }

        Text {
            visible: root.text.length > 0 && root.shelvesModel.length === 0 && !Library.searching
            text: qsTr("Nothing in your library matches “%1”.").arg(root.text)
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
            width: parent.width - Theme.margin
            wrapMode: Text.WordWrap
        }
    }

    // A magnifying glass, drawn (no icon font needed).
    component SearchIcon: Item {
        property real size: 32
        property color color: "white"
        width: size; height: size
        Rectangle {
            x: 0; y: 0
            width: parent.size * 0.68; height: width; radius: width / 2
            color: "transparent"; border.width: parent.size * 0.11; border.color: parent.color
        }
        Rectangle {
            x: parent.size * 0.56; y: parent.size * 0.66
            width: parent.size * 0.44; height: parent.size * 0.11; radius: height / 2
            color: parent.color
            rotation: 45; transformOrigin: Item.Left
        }
    }
}
