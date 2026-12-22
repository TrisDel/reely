import QtQuick
import Reely

// Audio and subtitle choice during playback, Apple TV style: a panel that
// slides up over the video, two columns, the current track ticked.
//   Left/Right   switch column       Up/Down   move
//   Select       use this track      Back      close
FocusScope {
    id: root

    property var player: null         // the MpvPlayer
    property bool isOpen: false
    signal closed()

    function open(column) {
        isOpen = true
        for (const l of [audioList, subsList]) {
            l.currentIndex = Math.max(0, selectedIndex(l.model))
            l.keepId = l.count > 0 ? l.model[l.currentIndex].id : -1
        }
        ;(column === "subtitles" ? subsList : audioList).forceActiveFocus()
    }
    function close() {
        if (!isOpen) return
        isOpen = false
        closed()
    }
    function selectedIndex(tracks) {
        for (let i = 0; i < tracks.length; ++i)
            if (tracks[i].selected) return i
        return -1
    }

    readonly property var audioModel: player ? player.audioTracks : []
    // "Off" first; ticked when no subtitle track is selected.
    readonly property var subsModel: {
        const subs = player ? player.subtitleTracks : []
        const anySelected = subs.some(t => t.selected)
        return [{ id: 0, label: qsTr("Off"), detail: "", selected: !anySelected }].concat(subs)
    }

    visible: isOpen || panel.y < height
    enabled: isOpen

    Rectangle {
        id: panel
        width: parent.width
        height: 560 * Theme.s
        y: root.isOpen ? root.height - height : root.height
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00000000" }
            GradientStop { position: 0.18; color: "#e6101114" }
            GradientStop { position: 1.0; color: "#f2101114" }
        }

        Row {
            x: Theme.margin
            y: 90 * Theme.s
            spacing: 80 * Theme.s

            Column {
                spacing: 18 * Theme.s
                ColumnTitle { text: qsTr("Audio"); active: audioList.activeFocus }
                Item {
                    width: 720 * Theme.s
                    height: 372 * Theme.s
                    TrackList {
                        id: audioList
                        onCloseRequested: root.close()
                        model: root.audioModel
                        onChosen: t => root.player.pickAudioTrack(t.id)
                        onMoveAcross: subsList.forceActiveFocus()
                        acrossKey: Qt.Key_Right
                    }
                }
            }
            Column {
                spacing: 18 * Theme.s
                ColumnTitle { text: qsTr("Subtitles"); active: subsList.activeFocus }
                Item {
                    width: 720 * Theme.s
                    height: 372 * Theme.s
                    TrackList {
                        id: subsList
                        onCloseRequested: root.close()
                        model: root.subsModel
                        onChosen: t => root.player.pickSubtitleTrack(t.id)
                        onMoveAcross: audioList.forceActiveFocus()
                        acrossKey: Qt.Key_Left
                    }
                }
            }
        }
    }

    component ColumnTitle: Text {
        property bool active: false
        color: active ? Theme.text : Theme.textDim
        font.pixelSize: 26 * Theme.s
        font.weight: Font.DemiBold
        font.capitalization: Font.AllUppercase
        font.letterSpacing: 2 * Theme.s
    }

    component TrackList: ListView {
        id: lv
        signal chosen(var track)
        signal moveAcross()
        signal closeRequested()
        property int acrossKey: Qt.Key_Right
        // Choosing a track updates mpv's track list, which replaces this
        // model; stay on the same track rather than jumping to the top.
        property int keepId: -1
        onModelChanged: {
            for (let i = 0; i < count; ++i)
                if (model[i].id === keepId) { currentIndex = i; return }
        }
        anchors.fill: parent
        clip: true
        spacing: 6 * Theme.s
        interactive: false
        keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
        highlightMoveDuration: Theme.fast
        preferredHighlightBegin: 0
        preferredHighlightEnd: height - 90 * Theme.s
        highlightRangeMode: ListView.ApplyRange

        Keys.onPressed: event => {
            const t = model[currentIndex]
            if (Theme.isSelect(event.key) && t) { keepId = t.id; chosen(t) }
            else if (event.key === acrossKey) moveAcross()
            else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {}
            else if (Theme.isBack(event.key) || Theme.isMenu(event.key)) closeRequested()
            else return
            event.accepted = true
        }

        delegate: Rectangle {
            required property var modelData
            required property int index
            readonly property bool focused: lv.activeFocus && ListView.isCurrentItem
            width: lv.width
            height: 84 * Theme.s
            radius: 14 * Theme.s
            color: focused ? Theme.text : "transparent"
            Behavior on color { ColorAnimation { duration: Theme.fast } }

            Text {
                id: tick
                x: 22 * Theme.s
                anchors.verticalCenter: parent.verticalCenter
                text: "✓"
                visible: modelData.selected
                color: focused ? Theme.background : Theme.accent
                font.pixelSize: 26 * Theme.s
                font.bold: true
            }
            Column {
                x: 66 * Theme.s
                width: parent.width - x - 20 * Theme.s
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2 * Theme.s
                Text {
                    width: parent.width
                    text: modelData.label
                    color: focused ? Theme.background : Theme.text
                    font.pixelSize: 28 * Theme.s
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    visible: text.length > 0
                    text: modelData.detail || ""
                    color: focused ? "#444" : Theme.textDim
                    font.pixelSize: 21 * Theme.s
                    elide: Text.ElideRight
                }
            }
        }
    }
}
