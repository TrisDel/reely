import QtQuick
import Reely

// The artwork of an app. wide: the home screen's tiles (icons/wide, 13:8),
// otherwise the square icon the Install and Update pages show. The images
// carry their own rounded corners and backgrounds.
Item {
    id: icon

    property string kind: "tv"
    property bool wide: false
    property string own: ""          // an app from outside reely brings its own
    property string name: ""         // shown while its picture is on its way

    // Until the picture is there: a calm tile with the app's first letter.
    Rectangle {
        anchors.fill: parent
        visible: picture.status !== Image.Ready && icon.name.length > 0
        radius: height * 0.2
        color: "#2a2d35"
        Text {
            anchors.centerIn: parent
            text: icon.name.charAt(0).toUpperCase()
            color: "#9a9ea8"
            font.pixelSize: parent.height * 0.45
            font.weight: Font.Bold
        }
    }
    Image {
        id: picture
        anchors.fill: parent
        // QML files live in reely/qml/, resources at the module root
        source: icon.own ? icon.own
              : icon.wide ? "../icons/wide/" + icon.kind + ".png"
              : "../icons/" + icon.kind + ".png"
        fillMode: Image.PreserveAspectFit
        mipmap: true
        asynchronous: true
    }
}
