import QtQuick
import QtQuick.Controls
import Reely

// Which place? Letters on the left, places on the right; the phone types
// here too (as in SearchView).
FocusScope {
    id: root
    objectName: "weatherPlace"
    signal chosen()

    property string text: ""
    readonly property bool takesText: !list.activeFocus   // see RemoteInput
    property bool submitted: false
    property bool wantResults: false
    onTextChanged: Weather.search(text)
    function type(s) { wantResults = false; text = (text + s).replace(/^\s+/, "") }
    function typing() { submitted = false; Weather.searchActive = true }
    function showResults() {
        if (!wantResults || Weather.searching) return
        wantResults = false
        if (list.count === 0) typing()
        else { list.currentIndex = 0; list.forceActiveFocus() }
    }
    Connections {
        target: Weather
        function onSearchSubmitted() {
            root.submitted = true
            root.wantResults = true
            Weather.searchActive = false
            root.showResults()
        }
        function onSearchChanged() { Qt.callLater(root.showResults) }
    }
    StackView.onActivated: { Weather.searchOpen = true; Weather.searchActive = true; keys.forceActiveFocus() }
    StackView.onDeactivated: { Weather.searchActive = false; Weather.searchOpen = false }
    Component.onCompleted: Weather.search("")
    Component.onDestruction: { Weather.searchActive = false; Weather.searchOpen = false }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Backspace) text = text.slice(0, -1)
        else if (event.text.length === 1 && event.text.charCodeAt(0) >= 32 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            if (submitted) { submitted = false; text = "" }
            type(event.text)
        } else if (Theme.isBack(event.key) && list.activeFocus) keys.forceActiveFocus()
        else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }
    Rectangle {
        id: field
        x: Theme.margin; y: 64 * Theme.s
        width: parent.width - 2 * Theme.margin
        height: 96 * Theme.s
        radius: 26 * Theme.s
        color: Theme.surface
        Text {
            anchors { left: parent.left; leftMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
            text: root.text.length > 0 ? root.text : qsTr("Which town or city?")
            textFormat: Text.PlainText
            color: root.text.length > 0 ? Theme.text : "#8d919a"
            font.pixelSize: 36 * Theme.s
        }
    }
    LetterKeys {
        id: keys
        focus: true
        x: Theme.margin
        anchors { top: field.bottom; topMargin: 56 * Theme.s }
        opacity: list.activeFocus ? 0.45 : 1
        onActiveFocusChanged: if (activeFocus) root.typing()
        onTyped: s => root.type(s)
        onErased: { root.wantResults = false; root.text = root.text.slice(0, -1) }
        onLeftToRight: if (list.count > 0) list.forceActiveFocus()
    }
    ListView {
        id: list
        anchors { left: keys.right; leftMargin: 80 * Theme.s; right: parent.right; rightMargin: Theme.margin; top: keys.top; bottom: parent.bottom }
        clip: true
        interactive: false
        keyNavigationEnabled: true
        spacing: 12 * Theme.s
        model: Weather.results
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: list.activeFocus && ListView.isCurrentItem
            width: list.width
            height: 100 * Theme.s
            radius: 18 * Theme.s
            color: on ? Theme.text : Theme.surface
            Column {
                anchors { left: parent.left; leftMargin: 32 * Theme.s; right: parent.right; rightMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                Text { width: parent.width; text: modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; color: on ? Theme.background : Theme.text; font.pixelSize: 32 * Theme.s; font.weight: Font.DemiBold }
                Text { width: parent.width; text: modelData.region; textFormat: Text.PlainText; elide: Text.ElideRight; color: on ? "#55585f" : Theme.textDim; font.pixelSize: 24 * Theme.s }
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Left) keys.forceActiveFocus()
            else if (Theme.isSelect(event.key) && Weather.results[currentIndex]) { Weather.addPlace(Weather.results[currentIndex]); root.chosen() }
            else return
            event.accepted = true
        }
    }
    Text {
        anchors { left: list.left; top: list.top; topMargin: 20 * Theme.s; right: list.right }
        wrapMode: Text.WordWrap
        visible: list.count === 0 && root.text.trim().length > 1
        text: Weather.searching ? qsTr("Searching…") : Weather.searchError || qsTr("No place with that name")
        color: Theme.textDim
        font.pixelSize: 30 * Theme.s
    }
}
