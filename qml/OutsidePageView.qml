import QtQuick
import QtQuick.Controls
import Reely

// The page about one film (or whatever it is) of an app from outside reely:
// picture, facts, story, Play, and more rows below.
FocusScope {
    id: root
    objectName: "videoPage"

    property var video: ({})
    readonly property string app: video.app || ""

    signal playRequested(var video, bool fromStart)
    signal chosen(var video)
    signal actionsRequested(var video)

    property var details: ({})
    property bool loading: true
    property string problem: ""
    property int at: 0                     // how far it was watched
    property bool later: false

    // A podcast, a list of stations: a square picture, and Play is for the newest.
    readonly property bool album: video.shape === "square"
    readonly property var newest: {
        const r = (details.rows || [])[0]
        const v = r && r.videos ? r.videos[0] : null
        return v && v.sound ? v : null
    }
    readonly property var buttons: album ? (newest ? [{ key: "newest", label: qsTr("Play the newest") }] : [])
        : [{ key: "play", label: at > 0 ? qsTr("Resume · %1").arg(Theme.fmtTime(at)) : qsTr("Play") }]
        .concat(at > 0 ? [{ key: "start", label: qsTr("From the beginning") }] : [])
        .concat([{ key: "later", label: later ? qsTr("In Watch later") : qsTr("Watch later") }])

    function look() {
        at = Videos.position(video.key)
        later = Videos.isLater(video.key)
        rows.show((details.rows || []).map(r => Object.assign({}, r, { videos: Videos.withProgress(r.videos) })))
    }
    Connections {
        target: Videos
        function onChanged() { root.look() }
        function onPageLoaded(app, id, page, error) {
            if (app !== root.app || id !== root.video.id) return
            root.loading = false
            root.problem = error
            root.details = page
            root.look()
        }
    }
    Component.onCompleted: { look(); Videos.openPage(app, video.id) }
    StackView.onActivated: { look(); if (reading && reader.item) reader.item.forceActiveFocus(); else if (!activeFocus) bar.forceActiveFocus() }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // A page to read ("reely": 6) instead of a film's page.
    readonly property bool reading: (root.details.read && root.details.read.length > 0) || (root.loading && !!root.video.read)
    onReadingChanged: if (reading && reader.item) reader.item.forceActiveFocus()
    Loader {
        id: reader
        anchors.fill: parent
        z: 2
        active: root.reading
        focus: root.reading
        sourceComponent: ReadView {
            app: root.app
            video: root.video
            details: root.details
            loading: root.loading
            problem: root.problem
            focus: true
            onChosen: video => root.chosen(video)
        }
        onLoaded: item.forceActiveFocus()
    }

    // The top part slides away once the focus is in the rows below.
    Item {
        id: sheet
        width: parent.width
        height: parent.height
        y: rows.activeFocus ? -(rows.y - 60 * Theme.s) : 0
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        visible: !root.reading

        PosterCard {
            id: art
            x: Theme.margin
            y: 150 * Theme.s
            width: 400 * Theme.s
            height: (root.album ? 400 : 600) * Theme.s
            imageUrl: root.details.art || root.video.thumbUrl || ""
        }
        Column {
            id: words
            anchors { left: art.right; leftMargin: 74 * Theme.s; right: parent.right; rightMargin: Theme.margin; top: art.top; topMargin: 10 * Theme.s }
            Text {
                width: parent.width
                text: root.details.title || root.video.title || ""
                color: Theme.text
                textFormat: Text.PlainText
                font.pixelSize: 62 * Theme.s
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Text {
                topPadding: 14 * Theme.s
                width: parent.width
                text: root.details.facts || root.video.channel || ""
                color: Theme.textDim
                textFormat: Text.PlainText
                font.pixelSize: 28 * Theme.s
                elide: Text.ElideRight
            }
            Text {
                topPadding: 30 * Theme.s
                width: Math.min(parent.width, 1200 * Theme.s)
                text: root.loading ? qsTr("Loading…") : root.problem || root.details.text || ""
                visible: text.length > 0
                color: root.loading ? Theme.textDim : Theme.text
                textFormat: Text.PlainText
                font.pixelSize: 28 * Theme.s
                lineHeight: 1.3
                wrapMode: Text.WordWrap
                maximumLineCount: 6
                elide: Text.ElideRight
            }
            Item { width: 1; height: 40 * Theme.s }
            ListView {
                id: bar
                width: parent.width
                height: 68 * Theme.s
                orientation: ListView.Horizontal
                spacing: 20 * Theme.s
                focus: true
                interactive: false
                keyNavigationEnabled: true
                // By number: a label that changes doesn't take the focus away.
                model: root.buttons.length
                delegate: Rectangle {
                    required property int index
                    readonly property bool on: bar.activeFocus && ListView.isCurrentItem
                    width: name.implicitWidth + 64 * Theme.s
                    height: bar.height
                    radius: height / 2
                    color: on ? Theme.text : Theme.surface
                    Text {
                        id: name
                        anchors.centerIn: parent
                        text: root.buttons[parent.index] ? root.buttons[parent.index].label : ""
                        color: parent.on ? Theme.background : Theme.text
                        font.pixelSize: 28 * Theme.s
                        font.weight: Font.DemiBold
                    }
                }
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Down && rows.count > 0) rows.forceActiveFocus()
                    else if (Theme.isPlayPause(event.key) && !root.album) root.playRequested(root.video, false)
                    else if (Theme.isSelect(event.key)) {
                        const key = root.buttons[currentIndex].key
                        if (key === "later") Videos.setLater(root.video, !root.later)
                        else if (key === "newest") root.playRequested(root.newest, false)
                        else root.playRequested(root.video, key === "start")
                    } else return
                    event.accepted = true
                }
            }
            Text {
                topPadding: 32 * Theme.s
                visible: !!root.details.from
                text: qsTr("From %1").arg(root.details.from || "")
                color: Theme.textDim
                textFormat: Text.PlainText
                font.pixelSize: 24 * Theme.s
            }
        }
        OutsideRows {
            id: rows
            y: 800 * Theme.s
            width: parent.width
            height: root.height - 60 * Theme.s
            onChosen: video => root.chosen(video)
            onActionsRequested: video => root.actionsRequested(video)
            onLeftUp: bar.forceActiveFocus()
        }
    }
}
