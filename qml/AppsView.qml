import QtQuick
import QtQuick.Controls
import Reely

// The Apps manager: the apps on the home screen (move or remove one), and
// those you can add: removed ones, and ones from outside reely. There's a card for every app; where it
// stands follows from Shelf, so an app glides to its new place.
FocusScope {
    id: root
    objectName: "appsPage"

    signal menuRequested(var app)
    signal leftMenuRequested(var app)      // one you can add, that still keeps something
    signal added(var app)
    signal asked(var app)      // one from outside reely: first what it is
    signal pulledChosen(var app)           // one that's no longer available

    readonly property var on: Shelf.all.filter(a => a.on)
    readonly property var off: Shelf.all.filter(a => !a.on)
    readonly property int columns: 4
    readonly property real cardWidth: 408 * Theme.s
    readonly property real cardHeight: 112 * Theme.s
    readonly property real stepX: (width - 2 * Theme.margin - cardWidth) / (columns - 1)
    readonly property real stepY: 132 * Theme.s
    readonly property real top1: 226 * Theme.s
    readonly property int rowsOn: Math.max(1, Math.ceil(on.length / columns))
    readonly property real top2: top1 + rowsOn * stepY + 90 * Theme.s

    // Where the focus is: in which part, and which card there.
    property bool inOff: false
    property int index: 0
    readonly property var list: inOff ? off : on
    readonly property var current: list[index]
    Connections { target: Shelf; function onChanged() { Qt.callLater(root.settle) } }
    function settle() {     // the last one of a part went to the other: along with it
        if (list.length === 0 && Shelf.all.length > 0) {
            inOff = !inOff
            index = inOff ? 0 : on.length - 1
        }
        index = Math.max(0, Math.min(index, list.length - 1))
        if (inOff) moving = false
    }

    function add(app) {
        if (app.sites) asked(app)
        else { Shelf.setOn(app.key, true); added(app) }
    }

    property bool moving: false
    function startMove(key) {
        const i = on.findIndex(a => a.key === key)
        if (i < 0) return
        inOff = false
        index = i
        moving = true
    }

    StackView.onActivated: { moving = false; settle(); cards.forceActiveFocus(); Store.refresh() }

    // More apps than fit: the page moves along with the focus.
    readonly property real cardY: (inOff ? top2 : top1) + Math.floor(index / columns) * stepY
    readonly property real scroll: Math.max(0, cardY + cardHeight + 90 * Theme.s - height)

    Rectangle { anchors.fill: parent; color: Theme.background }

    component Heading: Row {
        id: heading
        property string title
        property string hint
        x: Theme.margin
        spacing: 18 * Theme.s
        Text { id: name; text: heading.title; color: Theme.text; font.pixelSize: 29 * Theme.s; font.weight: Font.DemiBold }
        Text { anchors.baseline: name.baseline; text: heading.hint; color: Theme.textDim; font.pixelSize: 23 * Theme.s }
    }
    Item {
        id: sheet
        width: parent.width
        height: parent.height
        y: -root.scroll
        Behavior on y { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

        Text {
            x: Theme.margin
            y: 60 * Theme.s
            text: qsTr("Apps")
            color: Theme.text
            font.pixelSize: 46 * Theme.s
            font.weight: Font.Bold
        }
        Heading {
            y: root.top1 - 66 * Theme.s
            title: qsTr("On your home screen")
            hint: root.moving ? qsTr("Use the arrows to move it, then press OK") : root.on.length > 0 ? qsTr("Press OK to move or remove an app") : qsTr("There are no apps here at the moment")
        }
        Heading {
            y: root.top2 - 66 * Theme.s
            title: qsTr("From the store")
            hint: Store.problem || qsTr("Press OK to find out more")
            Behavior on y { NumberAnimation { duration: Theme.fast } }
        }

        FocusScope {
            id: cards
            focus: true
            anchors.fill: parent

            Keys.onPressed: event => {
                const step = event.key === Qt.Key_Right ? 1 : event.key === Qt.Key_Left ? -1
                           : event.key === Qt.Key_Down ? root.columns : event.key === Qt.Key_Up ? -root.columns : 0
                const app = root.current, to = root.index + step
                if (root.moving) {
                    if (step !== 0) {
                        if (to >= 0 && to < root.on.length) { root.index = to; Shelf.move(app.key, to) }
                    } else if (Theme.isSelect(event.key) || Theme.isBack(event.key) || Theme.isMenu(event.key) || Theme.isHome(event.key)) {
                        root.moving = false
                    }
                    event.accepted = true
                    return
                }
                const column = root.index % root.columns, row = Math.floor(root.index / root.columns)
                const lastRow = Math.floor((root.list.length - 1) / root.columns)
                if (step === 1 || step === -1) {
                    if (to >= 0 && to < root.list.length) root.index = to
                } else if (event.key === Qt.Key_Down) {
                    if (row < lastRow) root.index = Math.min(to, root.list.length - 1)
                    else if (!root.inOff && root.off.length > 0) { root.inOff = true; root.index = Math.min(column, root.off.length - 1) }
                } else if (event.key === Qt.Key_Up) {
                    if (row > 0) root.index = to
                    else if (root.inOff && root.on.length > 0) {
                        root.inOff = false
                        root.index = Math.min((root.rowsOn - 1) * root.columns + column, root.on.length - 1)
                    }
                } else if (app && (Theme.isSelect(event.key) || Theme.isMenu(event.key))) {
                    const kept = app.kept || {}
                    if (app.adding) { /* it's on its way */ }
                    else if (app.pulled) root.pulledChosen(app)
                    else if (!root.inOff) root.menuRequested(app)
                    else if (Theme.isMenu(event.key) && (kept.channels || kept.later || kept.started)) root.leftMenuRequested(app)
                    else root.add(app)
                } else return
                event.accepted = true
            }

            Repeater {
                model: Shelf.keys
                delegate: Rectangle {
                    id: card
                    required property string modelData
                    readonly property int atOn: root.on.findIndex(a => a.key === modelData)
                    readonly property int at: atOn >= 0 ? atOn : root.off.findIndex(a => a.key === modelData)
                    readonly property var app: (atOn >= 0 ? root.on : root.off)[at] || ({ name: "", about: "" })
                    readonly property bool focused: cards.activeFocus && !!root.current && root.current.key === modelData
                    readonly property bool held: focused && root.moving
                    // A store app's picture is fetched once its card is on the screen.
                    readonly property bool onScreen: y - root.scroll < root.height && y + height - root.scroll > 0
                    onOnScreenChanged: if (onScreen && app.store && !app.icon) Store.wantIcon(modelData)
                    Component.onCompleted: if (onScreen && app.store && !app.icon) Store.wantIcon(modelData)
                    readonly property color ink: focused ? Theme.background : Theme.text
                    x: Theme.margin + (at % root.columns) * root.stepX
                    y: (atOn >= 0 ? root.top1 : root.top2) + Math.floor(at / root.columns) * root.stepY
                    width: root.cardWidth
                    height: root.cardHeight
                    z: focused ? 1 : 0
                    radius: 24 * Theme.s
                    color: focused ? Theme.text : "#15171c"
                    scale: held ? 1.1 : focused ? 1.04 : 1
                    opacity: root.moving && !held ? 0.5 : 1
                    Behavior on x { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                    Behavior on y { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                    Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: Theme.fast } }
                    AppIcon {
                        id: icon
                        x: 16 * Theme.s
                        anchors.verticalCenter: parent.verticalCenter
                        width: 130 * Theme.s; height: 80 * Theme.s
                        kind: card.modelData
                        own: card.app.icon || ""
                        name: card.app.name || ""
                        opacity: card.app.pulled ? 0.4 : 1
                        wide: true
                    }
                    Column {
                        anchors { left: icon.right; leftMargin: 20 * Theme.s; right: parent.right; rightMargin: 14 * Theme.s; verticalCenter: parent.verticalCenter }
                        spacing: 2 * Theme.s
                        Text {
                            width: parent.width
                            text: card.app.name
                            color: card.ink
                            elide: Text.ElideRight
                            font.pixelSize: 26 * Theme.s
                            font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            text: card.app.adding ? qsTr("Downloading…") : card.app.pulled ? qsTr("No longer available")
                                : card.app.update ? qsTr("There's an update") : card.app.about
                            color: card.focused ? "#50535b" : card.app.update || card.app.pulled ? Theme.accent : Theme.textDim
                            elide: Text.ElideRight
                            font.pixelSize: 20 * Theme.s
                        }
                    }
                }
            }
        }

        Text {
            x: Theme.margin
            y: root.top2 + Math.max(1, Math.ceil(root.off.length / root.columns)) * root.stepY + 10 * Theme.s
            text: qsTr("Anyone can make an app for reely. You can read how at github.com/TrisDel/reely-apps")
            color: Theme.textDim
            font.pixelSize: 22 * Theme.s
        }
    }
}
