import QtQuick
import Reely

// The cover of an album, artist, playlist or song. The media server's own,
// else one looked up (it appears when found); until then a note.
Rectangle {
    id: cover
    property var item: null
    property int pixels: 500
    readonly property string key: item ? item.kind + "/" + item.id + "/" + (item.artUrl || "") : ""
    property string source: ""

    function look() { source = item && item.id ? Music.cover(item) : "" }
    onKeyChanged: look()
    Component.onCompleted: look()
    Connections {
        target: Music
        enabled: cover.source === ""
        function onCoverFound(artist, album, url) {
            const i = cover.item
            if (i && (i.kind === "album" ? i.title : i.album) === album) cover.look()
        }
    }

    radius: 14 * Theme.s
    color: "#25272e"
    clip: true
    MusicIcon {
        anchors.centerIn: parent
        width: Math.round(parent.width * 0.34); height: width
        kind: "note"
        color: "#5b5f6a"
        visible: picture.status !== Image.Ready
    }
    Image {
        id: picture
        anchors.fill: parent
        source: cover.source
        sourceSize.width: cover.pixels
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.fast } }
    }
}
