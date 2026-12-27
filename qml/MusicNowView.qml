import QtQuick
import QtQuick.Controls
import Reely

// What plays now: the cover, the song, the equalizer and the buttons. The
// page takes its colour from the cover. Up: only the equalizer, big.
FocusScope {
    id: root
    objectName: "musicNow"
    signal queueRequested()
    signal actionsRequested(var item)
    property bool big: false

    StackView.onActivated: controls.forceActiveFocus()
    // A radio station: nothing to skip or repeat, and no end.
    readonly property bool live: !!Music.track.live
    // Radio or a podcast: one thing, not a queue of songs. Left and right
    // skip in a podcast.
    readonly property bool single: !!Music.track.outside
    onSingleChanged: controls.currentIndex = single ? 0 : 2
    Component.onCompleted: controls.currentIndex = single ? 0 : 2

    Rectangle { anchors.fill: parent; color: Theme.background }
    Image {   // the cover's colours: a few pixels of it, stretched
        anchors.fill: parent
        source: cover.source
        sourceSize: Qt.size(8, 8)
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        opacity: 0.42
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#550b0c0f" }
            GradientStop { position: 1; color: "#e60b0c0f" }
        }
    }

    MusicCover {
        id: cover
        x: 140 * Theme.s
        anchors.verticalCenter: parent.verticalCenter
        width: 700 * Theme.s; height: width
        radius: 20 * Theme.s
        pixels: 900
        item: Music.track
        opacity: root.big ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
    }

    Column {
        id: words
        x: root.big ? 140 * Theme.s : cover.x + cover.width + 90 * Theme.s
        y: root.big ? 100 * Theme.s : cover.y + 20 * Theme.s
        width: parent.width - x - 140 * Theme.s
        spacing: 10 * Theme.s
        Text {
            width: parent.width
            text: Music.track.title || ""
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: 58 * Theme.s
            font.weight: Font.Bold
            wrapMode: Text.WordWrap
            maximumLineCount: root.big ? 1 : 2
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: Music.track.artist || ""
            textFormat: Text.PlainText
            color: "#dcdde1"
            font.pixelSize: 36 * Theme.s
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: Music.track.album || ""
            textFormat: Text.PlainText
            color: Theme.textDim
            font.pixelSize: 28 * Theme.s
            elide: Text.ElideRight
        }
    }

    Equalizer {
        x: words.x
        width: words.width
        height: root.big ? 640 * Theme.s : 190 * Theme.s
        anchors { bottom: time.top; bottomMargin: 40 * Theme.s }
    }

    Item {
        id: time
        x: words.x
        width: words.width
        height: 50 * Theme.s
        y: root.big ? parent.height - 130 * Theme.s : cover.y + cover.height - 210 * Theme.s
        Rectangle {   // on the air
            visible: root.live
            width: onAir.implicitWidth + 28 * Theme.s; height: 40 * Theme.s; radius: 8 * Theme.s
            color: "#c62828"
            Text { id: onAir; anchors.centerIn: parent; text: qsTr("Live"); color: Theme.text; font.pixelSize: 24 * Theme.s; font.weight: Font.DemiBold }
        }
        Rectangle {
            visible: !root.live
            width: parent.width; height: 8 * Theme.s; radius: height / 2
            color: "#40ffffff"
            Rectangle {
                width: parent.width * (Music.duration > 0 ? Math.min(1, Music.position / Music.duration) : 0)
                height: parent.height; radius: height / 2
                color: Theme.accent
            }
        }
        Text { visible: !root.live; y: 18 * Theme.s; text: Theme.fmtTime(Music.position); color: Theme.textDim; font.pixelSize: 24 * Theme.s }
        Text { visible: !root.live; y: 18 * Theme.s; anchors.right: parent.right; text: Theme.fmtTime(Music.duration); color: Theme.textDim; font.pixelSize: 24 * Theme.s }
    }

    ListView {
        id: controls
        x: words.x
        width: contentWidth
        height: 104 * Theme.s
        anchors { bottom: cover.bottom; bottomMargin: 10 * Theme.s }
        visible: !root.big
        focus: true
        orientation: ListView.Horizontal
        interactive: false
        keyNavigationEnabled: true
        spacing: 24 * Theme.s
        model: root.single ? ["play"] : ["shuffle", "previous", "play", "next", "repeat", "queue"]
        delegate: Rectangle {
            required property string modelData
            readonly property bool on: controls.activeFocus && ListView.isCurrentItem
            readonly property bool lit: modelData === "shuffle" ? Music.shuffled : modelData === "repeat" ? Music.repeat !== "" : false
            width: controls.height; height: width; radius: width / 2
            color: on ? Theme.text : "#26ffffff"
            MusicIcon {
                anchors.centerIn: parent
                width: Math.round(46 * Theme.s); height: width
                kind: parent.modelData === "play" && Music.playing ? "pause" : parent.modelData
                color: parent.on ? (parent.lit ? "#b5680a" : Theme.background) : parent.lit ? Theme.accent : Theme.text
            }
            Text {   // repeating this one song
                visible: parent.modelData === "repeat" && Music.repeat === "one"
                anchors { right: parent.right; bottom: parent.bottom; margins: 14 * Theme.s }
                text: "1"
                color: parent.on ? "#b5680a" : Theme.accent
                font.pixelSize: 24 * Theme.s
                font.weight: Font.Bold
            }
        }
    }
    Text {
        anchors { left: controls.right; leftMargin: 34 * Theme.s; right: words.right; verticalCenter: controls.verticalCenter }
        visible: controls.visible
        text: {
            switch (controls.model[controls.currentIndex]) {
            case "shuffle": return Music.shuffled ? qsTr("Shuffle is on") : qsTr("Shuffle")
            case "repeat": return Music.repeat === "one" ? qsTr("Repeating this song") : Music.repeat === "all" ? qsTr("Repeating all") : qsTr("Repeat")
            case "queue": return qsTr("Queue")
            case "previous": return qsTr("Previous")
            case "next": return qsTr("Next")
            }
            if (root.single && !root.live)
                return (Music.playing ? qsTr("Pause") : qsTr("Play")) + "  ·  " + qsTr("Left: 15 seconds back. Right: 30 seconds ahead.")
            return Music.playing ? qsTr("Pause") : qsTr("Play")
        }
        color: Theme.textDim
        elide: Text.ElideRight
        font.pixelSize: 24 * Theme.s
    }

    Keys.onPressed: event => {
        if (big && (event.key === Qt.Key_Down || Theme.isBack(event.key))) big = false
        else if (big && event.key === Qt.Key_Left) Music.previous()
        else if (big && event.key === Qt.Key_Right) Music.next()
        else if (big && Theme.isSelect(event.key)) Music.togglePause()
        else if (single && !live && event.key === Qt.Key_Left) Music.seek(-15)
        else if (single && !live && event.key === Qt.Key_Right) Music.seek(30)
        else if (event.key === Qt.Key_Up) big = true
        else if (event.key === Qt.Key_Down) { }
        else if (Theme.isMenu(event.key)) root.actionsRequested(Music.track)
        else if (Theme.isSelect(event.key)) {
            switch (controls.model[controls.currentIndex]) {
            case "shuffle": Music.setShuffled(!Music.shuffled); break
            case "previous": Music.previous(); break
            case "play": Music.togglePause(); break
            case "next": Music.next(); break
            case "repeat": Music.cycleRepeat(); break
            case "queue": root.queueRequested(); break
            }
        } else return
        event.accepted = true
    }
}
