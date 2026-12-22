import QtQuick
import QtQuick.Effects
import Reely

// "Cast & Crew": round portraits with name and role, scrolling like a row.
FocusScope {
    id: row

    property alias items: list.model
    property string title: qsTr("Cast & Crew")
    signal personActivated(var person)

    readonly property real photo: 170 * Theme.s
    height: header.height + 24 * Theme.s + photo + 100 * Theme.s

    Text {
        id: header
        x: Theme.margin
        text: row.title
        color: row.activeFocus ? Theme.text : Theme.textDim
        font.pixelSize: 30 * Theme.s
        font.weight: Font.DemiBold
    }

    ListView {
        id: list
        y: header.height + 24 * Theme.s
        width: parent.width
        height: row.photo + 100 * Theme.s
        orientation: ListView.Horizontal
        focus: true
        spacing: 36 * Theme.s
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: Theme.margin
        preferredHighlightEnd: Theme.margin + row.photo
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: cell
            readonly property bool focused: list.activeFocus && ListView.isCurrentItem
            width: row.photo
            height: list.height

            Rectangle {
                id: circle
                width: row.photo; height: width; radius: width / 2
                color: Theme.surface
                scale: cell.focused ? 1.08 : 1
                Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }

                // Initials when there's no photo.
                Text {
                    anchors.centerIn: parent
                    visible: photoImg.status !== Image.Ready
                    text: model.name.split(" ").map(w => w.charAt(0)).slice(0, 2).join("")
                    color: Theme.textDim
                    font.pixelSize: 48 * Theme.s
                    font.weight: Font.DemiBold
                }
                Image {
                    id: photoImg
                    anchors.fill: parent
                    source: model.posterUrl
                    sourceSize.width: width
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: false // drawn through the round mask below
                }
                MultiEffect {
                    anchors.fill: photoImg
                    source: photoImg
                    visible: photoImg.status === Image.Ready
                    maskEnabled: true
                    maskSource: roundMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
                Item {
                    id: roundMask
                    anchors.fill: parent
                    layer.enabled: true
                    visible: false
                    Rectangle { anchors.fill: parent; radius: width / 2 }
                }
                // Focus ring drawn over the photo.
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: "transparent"
                    border.width: 3 * Theme.s
                    border.color: "#e6ffffff"
                    visible: cell.focused
                }
            }
            Text {
                anchors { top: circle.bottom; topMargin: 18 * Theme.s }
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: model.name
                color: cell.focused ? Theme.text : Theme.textDim
                font.pixelSize: 22 * Theme.s
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                anchors { top: circle.bottom; topMargin: 48 * Theme.s }
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: model.subtitle
                color: Theme.textDim
                opacity: 0.8
                font.pixelSize: 19 * Theme.s
                elide: Text.ElideRight
            }
        }

        Keys.onPressed: event => {
            if (Theme.isSelect(event.key) && currentIndex >= 0) {
                row.personActivated(list.model.get(currentIndex))
                event.accepted = true
            }
        }
    }
}
