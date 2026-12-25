import QtQuick
import QtQuick.Controls
import Reely

// Searching a video app: the keyboard on the left, videos on the right. It
// looks once you stop typing for a moment (each search takes a few seconds,
// so not at every letter). The phone types here too, like in SearchView.
FocusScope {
    id: root
    objectName: "videoSearch"

    property string app: ""
    property string text: ""
    onTextChanged: pause.restart()

    signal playRequested(var video)
    signal actionsRequested(var video)

    function type(s) { toResults = false; text = (text + s).replace(/^\s+/, "") }

    // The search key on the phone: straight to the results, as soon as they
    // are there. The phone puts its keyboard away; typing there again is a
    // new search.
    property bool toResults: false
    property bool submitted: false
    function submit() {
        submitted = true
        Videos.searchActive = false
        if (pause.running) { pause.stop(); if (Videos.searchText !== text) Videos.search(app, text) }
        toResults = true
        showResults()
    }
    function typing() {   // the phone may bring its keyboard up again
        submitted = false
        Videos.searchActive = true
    }
    function showResults() {
        if (!toResults || Videos.searching) return
        toResults = false
        if (grid.count === 0) { typing(); return }   // nothing found: another try
        grid.currentIndex = 0
        grid.forceActiveFocus()
    }
    Connections {
        target: Videos
        function onSearchSubmitted() { root.submit() }
        function onSearchChanged() { Qt.callLater(root.showResults) }
    }
    function erase() { text = text.slice(0, -1) }

    Timer { id: pause; interval: 900; onTriggered: if (Videos.searchText !== root.text) Videos.search(root.app, root.text) }

    property bool straight: false     // opened with a text: to its results
    Component.onCompleted: Videos.search(app, text)
    StackView.onActivated: {
        Videos.searchOpen = true
        if (!onResults) Videos.searchActive = true   // back from a video: the phone stays a remote
        if (!grid.activeFocus) (root.onResults && grid.count > 0 ? grid : keyboard).forceActiveFocus()
        if (straight) { straight = false; submit() }
    }
    StackView.onDeactivated: { Videos.searchActive = false; Videos.searchOpen = false }
    Component.onDestruction: { Videos.searchActive = false; Videos.searchOpen = false }
    property bool onResults: false
    readonly property bool takesText: !grid.activeFocus   // see RemoteInput

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace) erase()
        else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32
                 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            if (submitted) { submitted = false; text = "" }
            type(event.text.toLowerCase())
        }
        else if (Theme.isBack(event.key) && grid.activeFocus) keyboard.forceActiveFocus()
        else return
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
        Text {
            anchors { left: parent.left; leftMargin: 34 * Theme.s; right: note.left; rightMargin: 30 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.length > 0 ? root.text : qsTr("Search %1").arg(Videos.appName(root.app))
            color: root.text.length > 0 ? Theme.text : "#8d919a"
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            font.pixelSize: 36 * Theme.s
            font.weight: root.text.length > 0 ? Font.Medium : Font.Normal
        }
        Text {
            id: note
            anchors { right: parent.right; rightMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.trim().length === 0 ? "" : Videos.searching || pause.running ? qsTr("Searching…")
                : grid.count > 0 ? qsTr("%1 found").arg(grid.count) : ""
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
        onActiveFocusChanged: if (activeFocus) { root.onResults = false; root.typing() }
        onTyped: s => { root.submitted = false; root.type(s) }
        onErased: { root.submitted = false; root.erase() }
        onLeftToRight: if (grid.count > 0) grid.forceActiveFocus()
    }

    GridView {
        id: grid
        anchors { left: keyboard.right; leftMargin: 80 * Theme.s; right: parent.right; top: keyboard.top; topMargin: -26 * Theme.s; bottom: parent.bottom }
        leftMargin: 10 * Theme.s
        topMargin: 26 * Theme.s
        clip: true
        interactive: false
        keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
        cellWidth: Theme.landscapeWidth + 60 * Theme.s
        cellHeight: Theme.landscapeHeight + 116 * Theme.s
        cacheBuffer: 800 * Theme.s
        model: root.text.trim().length > 0 ? Videos.results : []
        opacity: Videos.searching ? 0.4 : 1
        onActiveFocusChanged: if (activeFocus) root.onResults = true
        // New results while in the old ones: at the start again.
        onCountChanged: if (count === 0 && activeFocus) keyboard.forceActiveFocus()

        delegate: VideoCard {
            required property var modelData
            video: modelData
            focused: grid.activeFocus && GridView.isCurrentItem
        }
        Keys.onPressed: event => {
            const v = Videos.results[currentIndex]
            const columns = Math.max(1, Math.floor((width - leftMargin) / cellWidth))
            if (event.key === Qt.Key_Left && currentIndex % columns === 0) keyboard.forceActiveFocus()
            else if (v && (Theme.isSelect(event.key) || Theme.isPlayPause(event.key))) root.playRequested(v)
            else if (v && Theme.isMenu(event.key)) root.actionsRequested(v)
            else return
            event.accepted = true
        }
    }

    Text {
        anchors { left: grid.left; leftMargin: 10 * Theme.s; right: grid.right; rightMargin: Theme.margin; top: keyboard.top }
        visible: !Videos.searching && !pause.running && grid.count === 0
        text: root.text.trim().length === 0 ? qsTr("It's quicker on your phone: open the remote and the keyboard appears by itself.")
            : Videos.searchError || qsTr("Nothing found for “%1”.").arg(root.text)
        textFormat: Text.PlainText
        color: Theme.textDim
        font.pixelSize: 28 * Theme.s
        wrapMode: Text.WordWrap
    }
}
