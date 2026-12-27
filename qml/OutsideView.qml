import QtQuick
import QtQuick.Controls
import Reely

// The first page of an app from outside reely, and its Watch later. What's in
// the rows is the app's (VideoHub, src/apps); how it looks is reely's.
FocusScope {
    id: root
    objectName: "videos"                   // a video app: the search key works here too

    property string app: ""
    property string page: "home"           // or "later"

    signal chosen(var video)
    signal actionsRequested(var video)
    signal searchRequested()
    signal laterRequested()
    signal settingsRequested()

    readonly property bool home: page === "home"
    // An app with only things to read or to listen to has nothing to watch later.
    property bool onlyReading: false
    property bool hasSettings: false
    property bool canSearch: true
    readonly property var buttons: home ? (canSearch ? [{ key: "search", label: qsTr("Search") }] : []).concat(onlyReading ? [] : [{ key: "later", label: qsTr("Watch later") }])
                                              .concat(hasSettings ? [{ key: "settings", label: qsTr("Settings") }] : [])
                                        : []
    property bool loading: false
    property string problem: ""
    property bool touched: false           // a key was pressed here: leave the focus alone

    function reload() {
        loading = home && Videos.homeLoading(app)
        problem = home ? Videos.homeError(app) : ""
        if (home) {
            hasSettings = Videos.settings(app).length > 0 || Videos.about(app).watch > 0
            canSearch = Videos.about(app).search !== false
            let watch = 0
            for (const r of Videos.homeRows(app))
                for (const v of r.videos || []) if (!v.read && !v.sound && !v.screen && v.shape !== "square") watch++
            onlyReading = watch === 0 && Videos.laterRows(app).length === 0
        }
        rows.show(home ? Videos.homeRows(app)
                       : Videos.laterRows(app).map(r => Object.assign({}, r, { title: Videos.appName(app) })))
        if (rows.count > 0 && activeFocus && (!touched || !home)) rows.forceActiveFocus()
    }
    Connections { target: Videos; function onChanged() { root.reload() } }
    Component.onCompleted: reload()
    StackView.onActivated: {
        if (home) Videos.refresh(app)
        reload()
        if (!activeFocus) (rows.count > 0 ? rows : bar).forceActiveFocus()
    }
    Keys.onPressed: event => { touched = true }

    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        id: heading
        x: Theme.margin
        y: 64 * Theme.s
        text: root.home ? Videos.appName(root.app) : qsTr("Watch later")
        color: Theme.text
        textFormat: Text.PlainText
        font.pixelSize: 46 * Theme.s
        font.weight: Font.Bold
    }
    ListView {
        id: bar
        anchors { left: parent.left; leftMargin: Theme.margin; right: parent.right; top: heading.bottom; topMargin: 26 * Theme.s }
        height: count > 0 ? 68 * Theme.s : 0
        orientation: ListView.Horizontal
        spacing: 20 * Theme.s
        interactive: false
        keyNavigationEnabled: true
        focus: true
        model: root.buttons
        delegate: Rectangle {
            required property var modelData
            readonly property bool on: bar.activeFocus && ListView.isCurrentItem
            width: name.implicitWidth + 64 * Theme.s
            height: bar.height
            radius: height / 2
            color: on ? Theme.text : Theme.surface
            Text {
                id: name
                anchors.centerIn: parent
                text: parent.modelData.label
                color: parent.on ? Theme.background : Theme.text
                font.pixelSize: 28 * Theme.s
                font.weight: Font.DemiBold
            }
        }
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down && rows.count > 0) rows.forceActiveFocus()
            else if (Theme.isSelect(event.key) && count > 0) {
                const key = root.buttons[currentIndex].key
                if (key === "search") root.searchRequested()
                else if (key === "settings") root.settingsRequested()
                else root.laterRequested()
            } else if (Theme.isSelect(event.key) && root.problem) Videos.refresh(root.app, true)
            else return
            root.touched = true
            event.accepted = true
        }
    }
    OutsideRows {
        id: rows
        anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 34 * Theme.s; bottom: parent.bottom }
        onChosen: video => root.chosen(video)
        onActionsRequested: video => root.actionsRequested(video)
        onLeftUp: if (bar.count > 0) bar.forceActiveFocus()
    }

    // Nothing to show (yet), and why.
    Column {
        anchors.centerIn: parent
        width: 1100 * Theme.s
        spacing: 18 * Theme.s
        visible: rows.count === 0
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: root.loading ? qsTr("Loading…") : root.problem || qsTr("Nothing here yet")
            color: Theme.text
            font.pixelSize: 34 * Theme.s
            font.weight: Font.DemiBold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: !root.home
            text: qsTr("Hold OK on a video to save it for later.")
            color: Theme.textDim
            font.pixelSize: 28 * Theme.s
        }
    }
}
