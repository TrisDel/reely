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
    // Down: more about today; Up: back.
    property bool more: false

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
        else if (event.key === Qt.Key_Down && root.known && !root.more) root.more = true
        else if (event.key === Qt.Key_Up && root.more) root.more = false
        else if (Theme.isBack(event.key) && root.more) root.more = false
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

    WeatherSky {
        anchors.fill: parent
        kind: root.known ? root.now.kind || "" : ""
        day: root.known ? !!root.now.day : true
        moon: root.now.moon !== undefined ? root.now.moon : 0.5
        running: root.StackView.status === StackView.Active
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
        id: first
        visible: root.known && opacity > 0
        width: parent.width; height: parent.height
        y: root.more ? -parent.height * 0.25 : 0
        opacity: root.more ? 0 : 1
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }

        Item { id: big; x: Theme.margin; y: 190 * Theme.s; width: 1; height: Math.round(230 * Theme.s) }
        Text {
            id: degrees
            anchors { left: big.right; verticalCenter: big.verticalCenter }
            text: root.known ? root.now.temp + "°" : ""
            color: "white"
            font.pixelSize: 210 * Theme.s
            font.weight: Font.Light
        }
        Column {
            anchors { left: degrees.right; leftMargin: 60 * Theme.s; verticalCenter: big.verticalCenter }
            spacing: 10 * Theme.s
            Text { text: root.now.text || ""; color: "white"; font.pixelSize: 46 * Theme.s; font.weight: Font.DemiBold }
            Text {
                text: !root.known ? "" : (root.now.high !== undefined ? qsTr("H %1°  L %2° · ").arg(root.now.high).arg(root.now.low) : "")
                      + qsTr("Feels like %1° · Wind %2").arg(root.now.feels).arg(root.now.wind)
                color: root.soft
                font.pixelSize: 30 * Theme.s
            }
            Rectangle {   // rain coming or going
                visible: !!root.now.soonText && (root.now.soonWet || root.now.rainNow > 0)
                width: soonLine.implicitWidth + 44 * Theme.s; height: 52 * Theme.s; radius: height / 2
                color: root.panel
                Text { id: soonLine; anchors.centerIn: parent; text: "☂  " + (root.now.soonText || ""); color: "white"; font.pixelSize: 27 * Theme.s }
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
        // The coming days: how warm each gets, on one scale for the week.
        Rectangle {
            id: week
            x: Theme.margin
            y: 730 * Theme.s
            width: root.width - 2 * Theme.margin
            height: 300 * Theme.s
            radius: 28 * Theme.s
            color: root.panel
            readonly property var days: root.now.days || []
            readonly property real lowest: days.length ? Math.min(...days.map(d => d.low)) : 0
            readonly property real highest: days.length ? Math.max(...days.map(d => d.high)) : 1
            Column {
                anchors { fill: parent; topMargin: 14 * Theme.s; leftMargin: 44 * Theme.s; rightMargin: 44 * Theme.s }
                Repeater {
                    model: week.days
                    Item {
                        id: dayRow
                        required property var modelData
                        width: parent.width
                        height: (week.height - 28 * Theme.s) / Math.max(1, week.days.length)
                        Text { width: 150 * Theme.s; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.label; color: "white"; font.pixelSize: 27 * Theme.s; font.weight: Font.DemiBold }
                        WeatherIcon { x: 170 * Theme.s; anchors.verticalCenter: parent.verticalCenter; width: Math.round(44 * Theme.s); height: width; kind: dayRow.modelData.icon }
                        Text { x: 240 * Theme.s; width: 90 * Theme.s; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.rain >= 20 ? dayRow.modelData.rain + "%" : ""; color: "#a9dcff"; font.pixelSize: 23 * Theme.s; font.weight: Font.DemiBold }
                        Text { x: 340 * Theme.s; width: 80 * Theme.s; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: dayRow.modelData.low + "°"; color: root.soft; font.pixelSize: 27 * Theme.s }
                        Rectangle {
                            id: track
                            x: 450 * Theme.s
                            width: parent.width - x - 120 * Theme.s
                            height: 8 * Theme.s; radius: height / 2
                            anchors.verticalCenter: parent.verticalCenter
                            color: "#38000000"
                            readonly property real span: Math.max(1, week.highest - week.lowest)
                            Rectangle {
                                x: (dayRow.modelData.low - week.lowest) / track.span * track.width
                                width: Math.max(height, (dayRow.modelData.high - dayRow.modelData.low) / track.span * track.width)
                                height: parent.height; radius: height / 2
                                gradient: Gradient {
                                    orientation: Gradient.Horizontal
                                    GradientStop { position: 0; color: "#7cc7ff" }
                                    GradientStop { position: 0.5; color: "#ffd166" }
                                    GradientStop { position: 1; color: "#ff9f43" }
                                }
                            }
                        }
                        Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: 90 * Theme.s; horizontalAlignment: Text.AlignRight; text: dayRow.modelData.high + "°"; color: "white"; font.pixelSize: 27 * Theme.s; font.weight: Font.DemiBold }
                    }
                }
            }
        }
    }

    // ---- More about today ----
    Item {
        id: details
        visible: root.known && opacity > 0
        width: parent.width; height: parent.height
        y: root.more ? 0 : parent.height * 0.25
        opacity: root.more ? 1 : 0
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: Theme.normal } }
        readonly property real tileW: (width - 2 * Theme.margin - 3 * 36 * Theme.s) / 4
        readonly property real tileH: 360 * Theme.s

        component Tile: Rectangle {
            id: tile
            property string title: ""
            property string big: ""
            property string small: ""
            default property alias inside: extra.data
            width: details.tileW; height: details.tileH
            radius: 26 * Theme.s
            color: root.panel
            Column {
                anchors { fill: parent; margins: 30 * Theme.s }
                spacing: 10 * Theme.s
                Text { text: tile.title.toUpperCase(); color: root.soft; opacity: 0.85; font.pixelSize: 21 * Theme.s; font.weight: Font.Bold; font.letterSpacing: 2 * Theme.s; width: parent.width; elide: Text.ElideRight }
                Text { visible: text.length > 0; text: tile.big; color: "white"; font.pixelSize: 54 * Theme.s; font.weight: Font.DemiBold }
                Item { id: extra; width: parent.width; height: childrenRect.height }
                Text { visible: text.length > 0; width: parent.width; text: tile.small; color: root.soft; font.pixelSize: 24 * Theme.s; wrapMode: Text.WordWrap; lineHeight: 1.2 }
            }
        }

        Text {
            x: Theme.margin
            y: 180 * Theme.s
            text: qsTr("Today in %1").arg(root.place.name || "")
            color: "white"
            font.pixelSize: 40 * Theme.s
            font.weight: Font.Bold
        }
        Grid {
            x: Theme.margin
            y: 256 * Theme.s
            columns: 4
            spacing: 36 * Theme.s
            Tile {
                title: qsTr("Rain, two hours")
                small: root.now.soonText || ""
                Row {
                    width: parent.width
                    height: 150 * Theme.s
                    spacing: 8 * Theme.s
                    Repeater {
                        model: root.now.soon || []
                        Rectangle {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            width: (parent.width - 7 * 8 * Theme.s) / 8
                            // Against the most there will be, and never less than a drizzle's worth.
                            height: Math.max(4 * Theme.s, modelData / Math.max(1, ...(root.now.soon || [1])) * 150 * Theme.s)
                            radius: 5 * Theme.s
                            color: "#9fd0ff"
                        }
                    }
                }
            }
            Tile {
                title: qsTr("Feels like")
                big: root.known ? root.now.feels + "°" : ""
                small: !root.known ? "" : root.now.feels < root.now.temp - 1 ? qsTr("The wind makes it feel colder than %1°").arg(root.now.temp)
                     : root.now.feels > root.now.temp + 1 ? qsTr("The humid air makes it feel warmer than %1°").arg(root.now.temp)
                     : qsTr("Much the same as it is")
            }
            Tile {
                title: qsTr("Wind")
                big: root.now.wind || ""
                small: qsTr("Gusts up to %1 · %2").arg(root.now.gusts || "").arg(root.now.windFromText || "")
                Item {
                    width: parent.width; height: 120 * Theme.s
                    Rectangle {
                        anchors.centerIn: parent
                        width: 110 * Theme.s; height: width; radius: width / 2
                        color: "transparent"; border.width: 3 * Theme.s; border.color: "#70ffffff"
                        Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.top; anchors.bottomMargin: 2 * Theme.s; text: "N"; color: root.soft; font.pixelSize: 18 * Theme.s }
                        // Where it blows to: the arrow points away from where it comes from.
                        Item {
                            anchors.fill: parent
                            rotation: (root.now.windFrom || 0) + 180
                            Rectangle { x: parent.width / 2 - width / 2; y: 8 * Theme.s; width: 6 * Theme.s; height: parent.height / 2 - 8 * Theme.s; radius: 3 * Theme.s; color: "white" }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; y: -6 * Theme.s; text: "▲"; color: "white"; font.pixelSize: 22 * Theme.s }
                        }
                    }
                }
            }
            Tile {
                title: qsTr("Humidity")
                big: root.now.humidity !== undefined ? root.now.humidity + "%" : ""
                small: root.now.dew !== undefined ? qsTr("The dew point is %1° right now").arg(root.now.dew) : ""
            }
            Tile {
                title: qsTr("UV index")
                big: root.now.uvMax !== undefined ? root.now.uvMax + " · " + root.now.uvText : ""
                small: root.now.uvAdvice || ""
                Item {
                    width: parent.width; height: 50 * Theme.s
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 10 * Theme.s; radius: height / 2
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: "#5fd068" }
                            GradientStop { position: 0.3; color: "#f2d43b" }
                            GradientStop { position: 0.55; color: "#f39c34" }
                            GradientStop { position: 0.8; color: "#e5534b" }
                            GradientStop { position: 1; color: "#a14bd8" }
                        }
                        Rectangle {
                            width: 22 * Theme.s; height: width; radius: width / 2; color: "white"
                            anchors.verticalCenter: parent.verticalCenter
                            x: Math.min(1, (root.now.uvMax || 0) / 11) * (parent.width - width)
                        }
                    }
                }
            }
            Tile {
                title: qsTr("Sunrise and sunset")
                big: root.now.sunAt !== undefined && root.now.sunAt > 0 && root.now.sunAt < 1 ? qsTr("Sets %1").arg(root.now.sunset) : qsTr("Rises %1").arg(root.now.sunrise || "")
                small: root.now.daylight || ""
                Canvas {
                    id: arc
                    width: parent.width; height: 110 * Theme.s
                    property real at: root.now.sunAt !== undefined ? root.now.sunAt : -1
                    onAtChanged: requestPaint()
                    onWidthChanged: requestPaint()
                    onPaint: {
                        const c = getContext("2d"), w = width, h = height
                        c.reset()
                        c.strokeStyle = "rgba(255,255,255,0.45)"; c.lineWidth = 3
                        c.beginPath(); c.moveTo(0, h - 4); c.quadraticCurveTo(w / 2, -h * 0.7, w, h - 4); c.stroke()
                        c.strokeStyle = "rgba(255,255,255,0.25)"; c.beginPath(); c.moveTo(0, h - 4); c.lineTo(w, h - 4); c.stroke()
                        if (at >= 0 && at <= 1) {
                            const t = at, x = 2 * (1 - t) * t * (w / 2) + t * t * w, y = (1 - t) * (1 - t) * (h - 4) + 2 * (1 - t) * t * (-h * 0.7) + t * t * (h - 4)
                            c.fillStyle = "#ffd166"; c.beginPath(); c.arc(x, y, 12, 0, Math.PI * 2); c.fill()
                        }
                    }
                }
            }
            Tile {
                title: qsTr("Air")
                big: root.now.air ? root.now.air.text : qsTr("Not known")
                small: root.now.air ? root.now.air.advice + " · " + qsTr("Fine particles %1 µg/m³").arg(root.now.air.pm25) : ""
            }
            Tile {
                title: qsTr("Pressure")
                big: root.now.pressure !== undefined ? root.now.pressure + " hPa" : ""
                small: (root.now.pressureText || "") + (root.now.visibility ? " · " + qsTr("You can see %1").arg(root.now.visibility.charAt(0).toLowerCase() + root.now.visibility.slice(1)) : "")
            }
        }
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
        text: root.more ? qsTr("Up: back to the hours and days") : qsTr("Down: more about today · OK: add a place and more options")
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
