import QtQuick
import Reely

// Audio and subtitle choice during playback, Apple TV style: a panel that
// slides up over the video: audio, subtitles and the sleep timer, what's
// chosen ticked.
//   Left/Right   switch column       Up/Down   move
//   Select       use this track      Back      close
FocusScope {
    id: root

    property var player: null         // the MpvPlayer
    property bool isOpen: false
    signal closed()

    function open(column) {
        isOpen = true
        for (const l of [audioList, subsList, sleepList]) {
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
    // The sleep timer (ids: minutes; -1 at the end of this).
    readonly property var sleepModel: {
        const mode = Power.sleepMode
        const left = Power.sleepMinutesLeft
        return [
            { id: 0, label: qsTr("Off"), detail: "", selected: mode === "" },
            { id: 30, label: qsTr("30 minutes"), detail: "", selected: false },
            { id: 60, label: qsTr("1 hour"), detail: "", selected: false },
            { id: 90, label: qsTr("1½ hours"), detail: "", selected: false },
            { id: 120, label: qsTr("2 hours"), detail: "", selected: false },
            { id: -1, label: qsTr("At the end of this"), detail: "", selected: mode === "end" },
        ].concat(mode === "timer" ? [{ id: -2, label: qsTr("%1 min left").arg(left), detail: qsTr("Set"), selected: true }] : [])
    }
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
            spacing: 64 * Theme.s

            Column {
                spacing: 18 * Theme.s
                ColumnTitle { text: qsTr("Audio"); active: audioList.activeFocus }
                Item {
                    width: 600 * Theme.s
                    height: 372 * Theme.s
                    TrackList {
                        id: audioList
                        onCloseRequested: root.close()
                        model: root.audioModel
                        onChosen: t => root.player.pickAudioTrack(t.id)
                        rightList: subsList
                    }
                }
            }
            Column {
                spacing: 18 * Theme.s
                ColumnTitle { text: qsTr("Subtitles"); active: subsList.activeFocus }
                Item {
                    width: 600 * Theme.s
                    height: 372 * Theme.s
                    TrackList {
                        id: subsList
                        onCloseRequested: root.close()
                        model: root.subsModel
                        onChosen: t => root.player.pickSubtitleTrack(t.id)
                        leftList: audioList
                        rightList: Updater.supported ? sleepList : null
                    }
                }
            }
            Column {
                spacing: 18 * Theme.s
                visible: Updater.supported   // switching off goes through the updater's helper
                ColumnTitle { text: qsTr("Sleep timer"); active: sleepList.activeFocus }
                Item {
                    width: 420 * Theme.s
                    height: 372 * Theme.s
                    TrackList {
                        id: sleepList
                        onCloseRequested: root.close()
                        model: root.sleepModel
                        onChosen: t => {
                            if (t.id === -1) Power.setSleepAtEnd()
                            else if (t.id >= 0) Power.setSleepMinutes(t.id)
                        }
                        leftList: subsList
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
        signal closeRequested()
        property Item leftList: null
        property Item rightList: null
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
            else if (event.key === Qt.Key_Left) { if (leftList) leftList.forceActiveFocus() }
            else if (event.key === Qt.Key_Right) { if (rightList) rightList.forceActiveFocus() }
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
