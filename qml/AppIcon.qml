import QtQuick
import Reely

// Full-bleed app-icon artwork for the launcher tiles. kind: "tv" | "nba" | "mlb" | "games" | "install" | "update";
// the images carry their own rounded corners and backgrounds.
Item {
    id: icon

    property string kind: "tv"

    Image {
        anchors.fill: parent
        visible: true
        source: icon.kind === "tv" ? "../icons/reely.png"
              : icon.kind === "nba" ? "../icons/nba.png"
              : icon.kind === "mlb" ? "../icons/mlb.png"
              : icon.kind === "install" ? "../icons/install.png"
              : icon.kind === "update" ? "../icons/update.png"
              : icon.kind === "youtube" ? "../icons/youtube.png"
              : "../icons/games.png"
        // QML files live in reely/qml/, resources at the module root
        fillMode: Image.PreserveAspectFit
        mipmap: true
        asynchronous: true
    }

}
