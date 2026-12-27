import QtQuick
import QtQuick.Controls
import Reely

// One photo or video, full screen. Left and right go to the one before or
// after; OK shows what's known about it, or plays a video. As a slideshow
// it goes on by itself.
FocusScope {
    id: root
    property var items: []
    property int index: 0
    property bool info: false
    property var details: ({})
    readonly property var current: items[index] || ({})
    readonly property bool slideshow: !!(items[0] && items[0].slideshow)
    signal playVideo(string url, string title)

    function go(step) {
        const next = index + step
        if (next < 0 || next >= items.length) return
        index = next
        if (info) ask()
    }
    function ask() { details = {}; Moments.details(current.id) }
    Connections {
        target: Moments
        function onDetailsReady(id, d) { if (id === root.current.id) root.details = d }
    }
    Timer { running: root.slideshow && root.activeFocus; interval: 6000; repeat: true; onTriggered: root.index = (root.index + 1) % root.items.length }
    StackView.onActivated: forceActiveFocus()

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left) go(-1)
        else if (event.key === Qt.Key_Right) go(1)
        else if (Theme.isSelect(event.key)) {
            if (current.video && !info) root.playVideo(Moments.videoUrl(current.id), current.when)
            else { info = !info; if (info) ask() }
        } else if (event.key === Qt.Key_Down && info) info = false
        else if (event.key === Qt.Key_Up && !info) { info = true; ask() }
        else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: "black" }
    // Two pictures: the new one fades in over the old one.
    property bool flip: false
    // items[index], not current: this handler can run before current is worked out again.
    onIndexChanged: { flip = !flip; (flip ? b : a).source = (items[index] || {}).big || "" }
    Image { id: a; anchors.fill: parent; fillMode: Image.PreserveAspectFit; asynchronous: true; sourceSize.width: 1920; opacity: !root.flip && status === Image.Ready ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 400 } } }
    Image { id: b; anchors.fill: parent; fillMode: Image.PreserveAspectFit; asynchronous: true; sourceSize.width: 1920; opacity: root.flip && status === Image.Ready ? 1 : 0; Behavior on opacity { NumberAnimation { duration: 400 } } }
    Component.onCompleted: a.source = current.big || ""
    // Its small picture, until the big one is there.
    Image {
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit
        source: root.current.thumb || ""
        visible: (root.flip ? b : a).status !== Image.Ready
        asynchronous: true
    }

    Rectangle {   // a video: OK plays it
        visible: !!root.current.video
        anchors.centerIn: parent
        width: 150 * Theme.s; height: width; radius: width / 2
        color: "#a0000000"
        border.width: 3 * Theme.s; border.color: "#c0ffffff"
        Text { anchors.centerIn: parent; anchors.horizontalCenterOffset: 6 * Theme.s; text: "▶"; color: "white"; font.pixelSize: 70 * Theme.s }
    }
    Rectangle {
        anchors { right: parent.right; top: parent.top; margins: 50 * Theme.s }
        width: count.implicitWidth + 40 * Theme.s; height: 50 * Theme.s; radius: height / 2
        color: "#90000000"
        Text { id: count; anchors.centerIn: parent; text: qsTr("%1 of %2").arg(root.index + 1).arg(root.items.length); color: "white"; font.pixelSize: 24 * Theme.s }
    }

    // What's known about it.
    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 330 * Theme.s
        opacity: root.info ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: "#e0000000" } }
        Column {
            anchors { left: parent.left; leftMargin: 96 * Theme.s; bottom: parent.bottom; bottomMargin: 70 * Theme.s; right: parent.right; rightMargin: 96 * Theme.s }
            spacing: 10 * Theme.s
            Text { text: root.current.when || ""; color: "white"; font.pixelSize: 44 * Theme.s; font.weight: Font.Bold; textFormat: Text.PlainText }
            Text {
                visible: text.length > 0
                text: [root.details.place || root.current.place || "", root.details.people || ""].filter(x => x).join(" · ")
                color: "#e3e6ea"; font.pixelSize: 30 * Theme.s; textFormat: Text.PlainText
            }
            Text {
                text: [root.details.camera || "", root.details.from ? qsTr("from %1").arg(root.details.from) : "", root.details.name || ""].filter(x => x).join(" · ")
                color: "#aab0ba"; font.pixelSize: 24 * Theme.s; textFormat: Text.PlainText
            }
        }
    }
    Text {
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 30 * Theme.s }
        visible: !root.info && hint.running
        Timer { id: hint; interval: 5000; running: true }
        text: root.current.video ? qsTr("OK plays it · Up: what's known about it") : qsTr("Left and right: the one before and after · OK: what's known about it")
        color: "#c0ffffff"; font.pixelSize: 22 * Theme.s
        style: Text.Outline; styleColor: "#80000000"
    }
}
