import QtQuick
import Reely

// The context menu for long-press Select: a dimmed screen with a short
// vertical list of actions. Up/Down to choose, Select to run, Back to close.
FocusScope {
    id: root

    property string title
    property string note              // a question's explanation, under the title
    property var actions: []        // [{ label, run }], and if wanted detail (a second line), ticked
    property bool isOpen: false

    signal closed()

    function open(menuTitle, menuActions, menuNote) {
        title = menuTitle || ""
        note = menuNote || ""
        actions = menuActions
        list.currentIndex = Math.max(0, menuActions.findIndex(a => a.ticked))   // on what's set now
        isOpen = true   // enable first: a disabled item can't take focus
        list.forceActiveFocus()
    }

    function close() {
        if (!isOpen) return
        isOpen = false
        closed()
    }

    visible: isOpen || opacity > 0
    enabled: isOpen
    opacity: isOpen ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    Rectangle { anchors.fill: parent; color: "#b3000000" }

    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: 760 * Theme.s
        height: column.implicitHeight + 64 * Theme.s
        radius: 28 * Theme.s
        color: "#f21d1f25"
        scale: root.isOpen ? 1 : 0.94
        Behavior on scale { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Column {
            id: column
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 32 * Theme.s }
            spacing: 20 * Theme.s

            Text {
                width: parent.width
                visible: root.title.length > 0
                text: root.title
                color: root.note ? Theme.text : Theme.textDim
                font.pixelSize: (root.note ? 32 : 26) * Theme.s
                font.weight: root.note ? Font.Bold : Font.Normal
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }
            Text {
                width: parent.width
                visible: text.length > 0
                text: root.note
                textFormat: Text.PlainText
                color: Theme.textDim
                font.pixelSize: 25 * Theme.s
                lineHeight: 1.25
                wrapMode: Text.WordWrap
                horizontalAlignment: Text.AlignHCenter
                bottomPadding: 8 * Theme.s
            }

            ListView {
                id: list
                width: parent.width
                height: contentHeight
                interactive: false
                keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
                spacing: 10 * Theme.s
                model: root.actions
                keyNavigationWraps: true

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    readonly property bool focused: list.activeFocus && ListView.isCurrentItem
                    width: list.width
                    height: (modelData.detail ? 104 : 76) * Theme.s
                    radius: 16 * Theme.s
                    color: focused ? Theme.text : "transparent"
                    Behavior on color { ColorAnimation { duration: Theme.fast } }
                    Column {
                        anchors { left: parent.left; leftMargin: 28 * Theme.s; right: tick.left; rightMargin: 16 * Theme.s; verticalCenter: parent.verticalCenter }
                        Text {
                            width: parent.width
                            text: modelData.label
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: focused ? Theme.background : Theme.text
                            font.pixelSize: 30 * Theme.s
                            font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            visible: text.length > 0
                            text: modelData.detail || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: focused ? "#55585f" : Theme.textDim
                            font.pixelSize: 23 * Theme.s
                        }
                    }
                    Text {
                        id: tick
                        anchors { right: parent.right; rightMargin: 28 * Theme.s; verticalCenter: parent.verticalCenter }
                        text: modelData.ticked ? "✓" : ""
                        color: focused ? Theme.background : Theme.accent
                        font.pixelSize: 34 * Theme.s
                        font.weight: Font.Bold
                    }
                }

                Keys.onPressed: event => {
                    if (Theme.isSelect(event.key)) {
                        const action = root.actions[currentIndex]
                        root.close()
                        if (action) action.run()
                    } else if (Theme.isBack(event.key) || Theme.isMenu(event.key) || Theme.isHome(event.key)) {
                        root.close()
                    } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                        // swallow: don't move focus to the page underneath
                    } else {
                        return
                    }
                    event.accepted = true
                }
            }
        }
    }
}
