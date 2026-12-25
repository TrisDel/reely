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

    Image {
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
