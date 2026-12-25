import QtQuick
import QtQuick.Controls
import Reely

// Searching everything at once (Search on the home screen): the keyboard on
// the left, and on the right a row for each app that found something, in the
// order of the tiles. The apps that ask the internet fill in when they're
// ready. The phone types here too, as on the other search pages.
FocusScope {
    id: root
    objectName: "find"

    property string text: ""

    signal chosen(var item, var row)
    signal actionsRequested(var item)
    signal allRequested(string app, string text)

    readonly property bool takesText: !results.activeFocus   // see RemoteInput
    readonly property bool blank: text.trim().length === 0
    onTextChanged: Finder.search(text)
    Component.onCompleted: { Finder.search(""); Finder.search(text) }

    function type(s) { wantResults = false; text = (text + s).replace(/^\s+/, "") }
    function erase() { wantResults = false; text = text.slice(0, -1) }

    // The search key on the phone: on to the results, once the quick apps
    // have answered.
    property bool submitted: false
    property bool wantResults: false
    function typing() { submitted = false; Finder.searchActive = true }
    function showResults() {
        if (!wantResults) return
        if (Finder.rows.some(r => r.searching && !r.slow)) return
        if (Finder.found > 0) { wantResults = false; results.enter(true) }
        else if (!Finder.searching) { wantResults = false; typing() }    // nothing: another try
    }
    Connections {
        target: Finder
        function onSearchSubmitted() {
            root.submitted = true
            root.wantResults = true
            Finder.searchActive = false
            Finder.now()
            root.showResults()
        }
        function onSearchChanged() { Qt.callLater(root.showResults) }
    }

    StackView.onActivated: {
        Finder.searchOpen = true
        if (results.activeFocus) return          // back from something it found
        Finder.searchActive = true
        keyboard.forceActiveFocus()
    }
    StackView.onDeactivated: { Finder.searchActive = false; Finder.searchOpen = false }
    Component.onDestruction: { Finder.searchActive = false; Finder.searchOpen = false }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace && !results.activeFocus) {
            erase()
        } else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32
                   && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            if (submitted) { submitted = false; text = "" }
            if (results.activeFocus) keyboard.forceActiveFocus()
            type(event.text.toLowerCase())
        } else if (Theme.isBack(event.key) && results.activeFocus) {
            keyboard.forceActiveFocus()
        } else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ---- the left: what's typed, the keyboard ----------------------------
    SearchGlass {
        id: glass
        x: Theme.margin
        anchors.verticalCenter: typed.verticalCenter
        size: 42 * Theme.s
        color: Theme.textDim
    }
    Text {
        id: typed
        anchors { left: glass.right; leftMargin: 22 * Theme.s }
        y: 70 * Theme.s
        width: Math.min(implicitWidth, keyboard.x + keyboard.width - x - 12 * Theme.s)
        text: root.text.length > 0 ? root.text : qsTr("Search")
        textFormat: Text.PlainText
        color: root.text.length > 0 ? Theme.text : "#6b6f78"
        elide: Text.ElideLeft
        font.pixelSize: 50 * Theme.s
        font.weight: Font.DemiBold
    }
    Rectangle {   // the caret, while typing
        anchors { left: root.text.length > 0 ? typed.right : typed.left; leftMargin: (root.text.length > 0 ? 6 : -8) * Theme.s; verticalCenter: typed.verticalCenter }
        width: 3 * Theme.s; height: 54 * Theme.s
        color: Theme.accent
        visible: keyboard.activeFocus
        SequentialAnimation on opacity {
            running: keyboard.activeFocus
            loops: Animation.Infinite
            NumberAnimation { to: 0; duration: 500 }
            NumberAnimation { to: 1; duration: 500 }
        }
    }
    LetterKeys {
        id: keyboard
        focus: true
        cell: 78 * Theme.s
        x: Theme.margin
        y: 190 * Theme.s
        opacity: results.activeFocus ? 0.45 : 1
        onActiveFocusChanged: if (activeFocus) root.typing()
        onTyped: s => { root.submitted = false; root.type(s) }
        onErased: { root.submitted = false; root.erase() }
        onLeftToRight: {
            if (!root.blank) results.enter(false)
            else if (recent.count > 0) recent.forceActiveFocus()
        }
    }
    Text {
        anchors { left: keyboard.left; top: keyboard.bottom; topMargin: 34 * Theme.s }
        text: qsTr("Or type on the phone.")
        color: Theme.textDim
        font.pixelSize: 23 * Theme.s
    }

    // ---- the right: a row for each app --------------------------------------
    // Which row and which card have the focus is kept here, not in the lists:
    // an app that answers later changes its own row and nothing else.
    FocusScope {
        id: results
        anchors { left: keyboard.right; leftMargin: 82 * Theme.s; right: parent.right; top: parent.top; bottom: parent.bottom }
        visible: !root.blank

        property int row: 0
        property int card: 0
        function cards(i) { const r = rows.itemAt(i); return r ? r.cards : 0 }
        function step(from, by) {     // the next row with something in it, or -1
            for (let i = from + by; i >= 0 && i < rows.count; i += by)
                if (cards(i) > 0) return i
            return -1
        }
        function enter(first) {
            const at = first || cards(row) === 0 ? step(-1, 1) : row
            if (at < 0) return
            if (first || at !== row) card = 0
            row = at
            card = Math.min(card, cards(at) - 1)
            forceActiveFocus()
        }
        function settle() {           // the row changed under the focus
            if (cards(row) === 0) {
                const at = step(row, 1) >= 0 ? step(row, 1) : step(row, -1)
                if (at >= 0) { row = at; card = 0 }
                else if (activeFocus) keyboard.forceActiveFocus()
            }
            card = Math.max(0, Math.min(card, cards(row) - 1))
        }

        Keys.onPressed: event => {
            const r = rows.itemAt(row)
            if (!r) return
            const it = r.shown[card]
            if (event.key === Qt.Key_Left) {
                if (card > 0) card--
                else keyboard.forceActiveFocus()
            } else if (event.key === Qt.Key_Right) {
                if (card < r.cards - 1) card++
            } else if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                const at = step(row, event.key === Qt.Key_Down ? 1 : -1)
                if (at >= 0) { row = at; card = Math.min(card, cards(at) - 1) }
            } else if (Theme.isSelect(event.key) || (it && Theme.isPlayPause(event.key))) {
                Library.rememberSearch(root.text)
                if (it) root.chosen(it, r.found)
                else root.allRequested(r.found.key, root.text.trim())
            } else if (Theme.isMenu(event.key) && it) {
                root.actionsRequested(it)
            } else return
            event.accepted = true
        }

        Item {
            anchors.fill: parent
            clip: true
            Column {
                id: column
                x: 14 * Theme.s
                readonly property real room: results.height - 64 * Theme.s
                // The row with the focus on top, as far as there is more below.
                readonly property real at: {
                    const r = rows.count > 0 ? rows.itemAt(results.row) : null
                    return r && results.activeFocus ? Math.max(0, Math.min(r.y, height - room)) : 0
                }
                y: 64 * Theme.s - at
                Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

                Repeater {
                    id: rows
                    model: Finder.rows
                    delegate: Item {
                        id: line
                        required property var modelData
                        required property int index
                        readonly property var found: modelData
                        readonly property string shape: found.items.length > 0 ? found.items[0].shape : "poster"
                        readonly property int room: shape === "wide" ? 4 : 5
                        readonly property bool all: found.hasAll && found.items.length > room
                        readonly property var shown: found.items.slice(0, all ? room - 1 : room)
                        readonly property int cards: shown.length + (all ? 1 : 0)
                        readonly property bool here: results.activeFocus && results.row === index
                        // A quick app only shows up with what it found.
                        visible: cards > 0 || (found.slow && found.searching) || found.error.length > 0
                        width: results.width
                        height: !visible ? 0 : head.height + (cards > 0 ? strip.height + 58 * Theme.s : 32 * Theme.s)
                        onCardsChanged: Qt.callLater(results.settle)

                        Row {
                            id: head
                            spacing: 18 * Theme.s
                            AppIcon {
                                width: 72 * Theme.s; height: 44 * Theme.s
                                kind: line.found.key
                                own: Videos.about(line.found.key).icon || ""
                                wide: true
                            }
                            Text {
                                id: appName
                                anchors.verticalCenter: parent.verticalCenter
                                text: line.found.name
                                color: Theme.text
                                font.pixelSize: 27 * Theme.s
                                font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.baseline: appName.baseline
                                text: line.found.slow && line.found.searching ? qsTr("Searching…")
                                    : line.found.error ? line.found.error : line.found.summary
                                textFormat: Text.PlainText
                                width: Math.min(implicitWidth, 860 * Theme.s)
                                elide: Text.ElideRight
                                color: Theme.textDim
                                font.pixelSize: 22 * Theme.s
                            }
                        }
                        Row {
                            id: strip
                            anchors { top: head.bottom; topMargin: 22 * Theme.s }
                            spacing: 30 * Theme.s
                            opacity: line.found.searching && line.found.slow ? 0.4 : results.activeFocus && !line.here ? 0.6 : 1
                            Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                            Repeater {
                                model: line.cards
                                FoundCard {
                                    required property int index
                                    item: line.shown[index] || null
                                    shape: line.shape
                                    allIn: line.found.name
                                    focused: line.here && results.card === index
                                }
                            }
                        }
                    }
                }
            }
        }
        Text {
            y: 80 * Theme.s
            width: parent.width - Theme.margin
            visible: !Finder.searching && Finder.found === 0 && !Finder.rows.some(r => r.error)
            text: qsTr("Nothing found for “%1”.").arg(root.text.trim())
            textFormat: Text.PlainText
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
            wrapMode: Text.WordWrap
        }
    }

    // Nothing typed yet: the last searches.
    Column {
        visible: root.blank && recent.count > 0
        x: results.x + 14 * Theme.s
        y: 80 * Theme.s
        spacing: 18 * Theme.s
        Text {
            text: qsTr("Recent searches")
            color: Theme.textDim
            font.pixelSize: 27 * Theme.s
            font.weight: Font.DemiBold
        }
        ListView {
            id: recent
            width: results.width - Theme.margin
            height: contentHeight
            interactive: false
            keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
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
                    textFormat: Text.PlainText
                    color: parent.focused ? Theme.background : Theme.text
                    font.pixelSize: 32 * Theme.s
                }
            }
            Keys.onPressed: event => {
                if (Theme.isSelect(event.key) && currentIndex >= 0) {
                    root.text = Library.recentSearches[currentIndex]
                    keyboard.forceActiveFocus()
                } else if (event.key === Qt.Key_Left) keyboard.forceActiveFocus()
                else return
                event.accepted = true
            }
        }
    }
}
