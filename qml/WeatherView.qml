import QtQuick
import QtQuick.Controls
import Reely

// The weather in one of your places: now, the next hours, the coming days.
// Left and Right go to the next place; OK (or hold) opens the menu.
FocusScope {
    id: root
    objectName: "weather"
    signal menuRequested()
    signal placeWanted()          // no place yet: which one?

    readonly property var place: Weather.places[Weather.index] || ({})
    readonly property var now: Weather.forecast
    readonly property bool known: now.temp !== undefined
    property bool asked: false

    StackView.onActivated: {
        forceActiveFocus()
        if (Weather.places.length === 0 && !asked) { asked = true; root.placeWanted() }
        else Weather.refresh()
    }
    Timer { interval: 60000; repeat: true; running: root.StackView.status === StackView.Active; onTriggered: Weather.refresh() }

    Keys.onPressed: event => {
        const n = Weather.places.length
        if (event.key === Qt.Key_Left && n > 1) Weather.index = (Weather.index + n - 1) % n
        else if (event.key === Qt.Key_Right && n > 1) Weather.index = (Weather.index + 1) % n
        else if (Theme.isSelect(event.key) || Theme.isMenu(event.key)) { if (n > 0) root.menuRequested(); else root.placeWanted() }
        else return
        event.accepted = true
    }

    // The page has the sky's colour.
    readonly property var sky: !known ? ["#1c2733", "#0f151c"]
        : !now.day ? ["#1b2a4e", "#0a1024"]
        : now.icon === "sun" ? ["#3f9be8", "#1c62b8"]
        : now.icon === "partly" ? ["#3b86cf", "#1d569c"]
        : now.icon === "snow" ? ["#6c8bab", "#3c5674"]
        : now.icon === "storm" ? ["#474a66", "#23243a"]
        : ["#54718f", "#2c4259"]
    readonly property color panel: "#2e000000"
    readonly property color soft: "#d5e4f3"
    Rectangle {
        id: air
        anchors.fill: parent
        property color high: root.sky[0]
        property color low: root.sky[1]
        Behavior on high { ColorAnimation { duration: Theme.normal } }
        Behavior on low { ColorAnimation { duration: Theme.normal } }
        gradient: Gradient {
            GradientStop { position: 0; color: air.high }
            GradientStop { position: 1; color: air.low }
        }
    }

    Column {
        x: Theme.margin
        y: 58 * Theme.s
        width: parent.width * 0.6
        Text {
            width: parent.width
            text: root.place.name || qsTr("Weather")
            textFormat: Text.PlainText
            color: "white"
            elide: Text.ElideRight
            font.pixelSize: 52 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            text: root.place.region || ""
            textFormat: Text.PlainText
            color: root.soft
            elide: Text.ElideRight
            font.pixelSize: 26 * Theme.s
        }
    }
    // The other places: which way they are.
    Text {
        anchors { right: parent.right; rightMargin: Theme.margin }
        y: 72 * Theme.s
        visible: Weather.places.length > 1
        text: Weather.places.length > 1 ? "‹  " + Weather.places[(Weather.index + 1) % Weather.places.length].name + "  ›" : ""
        textFormat: Text.PlainText
        color: root.soft
        font.pixelSize: 30 * Theme.s
    }

    Item {
        visible: root.known
        anchors.fill: parent

        WeatherIcon {
            id: big
            x: Theme.margin
            y: 190 * Theme.s
            width: Math.round(230 * Theme.s); height: width
            kind: root.now.icon || ""
        }
        Text {
            id: degrees
            anchors { left: big.right; leftMargin: 40 * Theme.s; verticalCenter: big.verticalCenter }
            text: root.known ? root.now.temp + "°" : ""
            color: "white"
            font.pixelSize: 190 * Theme.s
            font.weight: Font.DemiBold
        }
        Column {
            anchors { left: degrees.right; leftMargin: 60 * Theme.s; verticalCenter: big.verticalCenter }
            spacing: 8 * Theme.s
            Text { text: root.now.text || ""; color: "white"; font.pixelSize: 46 * Theme.s; font.weight: Font.DemiBold }
            Text {
                text: root.known ? qsTr("Feels like %1° · Wind %2").arg(root.now.feels).arg(root.now.wind) : ""
                color: root.soft
                font.pixelSize: 32 * Theme.s
            }
        }

        component Strip: Rectangle {
            id: strip
            property var cells: []
            property bool days: false
            x: Theme.margin
            width: root.width - 2 * Theme.margin
            radius: 28 * Theme.s
            color: root.panel
            Row {
                anchors { fill: parent; leftMargin: 20 * Theme.s; rightMargin: 20 * Theme.s }
                Repeater {
                    model: strip.cells
                    Item {
                        id: cell
                        required property var modelData
                        width: (strip.width - 40 * Theme.s) / Math.max(1, strip.cells.length)
                        height: strip.height
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 20 * Theme.s
                            text: cell.modelData.label
                            color: root.soft
                            font.pixelSize: 28 * Theme.s
                        }
                        WeatherIcon {
                            id: sign
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 64 * Theme.s
                            width: Math.round(92 * Theme.s); height: width
                            kind: cell.modelData.icon
                        }
                        Text {   // how likely rain is, when it matters
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 158 * Theme.s
                            text: cell.modelData.rain >= 20 ? cell.modelData.rain + "%" : ""
                            color: "#a9dcff"
                            font.pixelSize: 23 * Theme.s
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 190 * Theme.s
                            text: (strip.days ? cell.modelData.high : cell.modelData.temp) + "°"
                            color: "white"
                            font.pixelSize: 36 * Theme.s
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 238 * Theme.s
                            visible: strip.days
                            text: strip.days ? cell.modelData.low + "°" : ""
                            color: root.soft
                            font.pixelSize: 28 * Theme.s
                        }
                    }
                }
            }
        }
        Strip { y: 452 * Theme.s; height: 254 * Theme.s; cells: root.now.hours || [] }
        Strip { y: 730 * Theme.s; height: 292 * Theme.s; cells: root.now.days || []; days: true }
    }

    Text {
        anchors.centerIn: parent
        width: 1100 * Theme.s
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        visible: !root.known
        text: Weather.places.length === 0 ? qsTr("Press OK to choose a place") : Weather.error || qsTr("Loading…")
        color: "white"
        font.pixelSize: 34 * Theme.s
    }
    Text {
        x: Theme.margin
        anchors { bottom: parent.bottom; bottomMargin: 16 * Theme.s }
        visible: Weather.places.length > 0
        text: qsTr("Press OK to add a place and for more options")
        color: root.soft
        font.pixelSize: 21 * Theme.s
    }
    Text {   // asked for by their licence (CC BY 4.0)
        anchors { right: parent.right; rightMargin: Theme.margin; bottom: parent.bottom; bottomMargin: 16 * Theme.s }
        text: qsTr("Weather data by Open-Meteo.com")
        color: root.soft
        font.pixelSize: 21 * Theme.s
    }
}
