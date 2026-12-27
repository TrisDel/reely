import QtQuick
import Reely

// The sky behind the weather, moving with it: the sun's glow, clouds that
// drift, rain or snow that falls, lightning now and then, and at night the
// stars and the moon as it is tonight. kind: sun, partly, cloud, fog,
// drizzle, rain, pour, snow, storm.
Item {
    id: sky
    property string kind: ""
    property bool day: true
    property real moon: 0.5          // 0 new, 0.5 full
    property bool running: true
    clip: true

    readonly property bool wet: ["drizzle", "rain", "pour", "storm"].includes(kind)
    readonly property int drops: kind === "drizzle" ? 45 : kind === "rain" ? 90 : kind === "pour" || kind === "storm" ? 150 : 0
    readonly property int clouds: kind === "sun" ? 0 : kind === "partly" ? 3 : 6
    readonly property real cloudLight: kind === "partly" ? 0.5 : kind === "fog" ? 0.55 : wet || kind === "storm" ? 0.32 : 0.42
    readonly property bool clear: kind === "sun" || kind === "partly"

    // ---- The sun ----
    Image {
        visible: sky.day && sky.clear
        source: "../icons/weather/glow.png"
        width: 900 * Theme.s; height: width
        x: sky.width - width * 0.72; y: -height * 0.3
        opacity: 0.75
        SequentialAnimation on scale {
            running: sky.running && sky.day && sky.clear
            loops: Animation.Infinite
            NumberAnimation { from: 1; to: 1.08; duration: 5000; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1.08; to: 1; duration: 5000; easing.type: Easing.InOutSine }
        }
    }

    // ---- The night: stars, and the moon as it is ----
    Repeater {
        model: !sky.day && (sky.clear || sky.kind === "cloud") ? 90 : 0
        Rectangle {
            required property int index
            readonly property real seed: Math.sin(index * 12.9898) * 43758.5453
            readonly property real r: seed - Math.floor(seed)
            x: (index * 211 % 1000) / 1000 * sky.width
            y: (index * 137 % 1000) / 1000 * sky.height * 0.75
            width: (r > 0.85 ? 4 : r > 0.5 ? 3 : 2) * Theme.s; height: width; radius: width / 2
            color: "white"
            SequentialAnimation on opacity {
                running: sky.running
                loops: Animation.Infinite
                NumberAnimation { to: 0.25; duration: 1500 + r * 3000; easing.type: Easing.InOutSine }
                NumberAnimation { to: 0.95; duration: 1500 + r * 3000; easing.type: Easing.InOutSine }
            }
        }
    }
    Item {
        id: moonItem
        visible: !sky.day && sky.clear
        width: 120 * Theme.s; height: width
        x: sky.width - width - 220 * Theme.s; y: 120 * Theme.s
        // The lit part: a full disc, with the night's colour over the dark part.
        readonly property real lit: 1 - Math.abs(sky.moon - 0.5) * 2        // 0 new … 1 full
        readonly property bool waxing: sky.moon < 0.5
        Rectangle { anchors.fill: parent; radius: width / 2; color: "#f3edd8" }
        Rectangle {
            width: parent.width; height: parent.height; radius: width / 2
            color: "#1b2a4e"
            x: (moonItem.waxing ? -1 : 1) * parent.width * moonItem.lit
            opacity: moonItem.lit > 0.97 ? 0 : 1
        }
        clip: true
    }

    // ---- Clouds, drifting ----
    Repeater {
        model: sky.clouds
        Image {
            id: cloud
            required property int index
            source: "../icons/weather/cloud.png"
            width: (700 + (index * 173) % 500) * Theme.s
            height: width * 0.42
            y: ((index * 97) % 5) * sky.height * 0.09 - height * 0.25
            opacity: sky.cloudLight * (0.7 + (index % 3) * 0.15)
            smooth: true
            // Where along its way it starts, so they don't all come in together.
            readonly property real phase: (index * 0.37) % 1
            readonly property int crossing: 120000 + index * 23000
            x: -width + phase * (sky.width + width)
            NumberAnimation on x {
                id: first
                running: sky.running
                to: sky.width
                duration: cloud.crossing * (1 - cloud.phase)
                onFinished: again.start()
            }
            NumberAnimation {
                id: again
                target: cloud; property: "x"
                from: -cloud.width; to: sky.width
                duration: cloud.crossing
                loops: Animation.Infinite
            }
        }
    }
    // Fog: wide, soft banks of haze that move slowly.
    Repeater {
        model: sky.kind === "fog" ? 4 : 0
        Image {
            required property int index
            source: "../icons/weather/cloud.png"
            width: sky.width * 1.8; height: sky.height * 0.5
            y: sky.height * (index * 0.22 - 0.05)
            opacity: 0.32
            SequentialAnimation on x {
                running: sky.running
                loops: Animation.Infinite
                NumberAnimation { from: -sky.width * 0.6; to: -sky.width * 0.1; duration: 40000 + index * 9000; easing.type: Easing.InOutSine }
                NumberAnimation { from: -sky.width * 0.1; to: -sky.width * 0.6; duration: 40000 + index * 9000; easing.type: Easing.InOutSine }
            }
        }
    }
    // ---- Rain ----
    Repeater {
        model: sky.drops
        Rectangle {
            required property int index
            readonly property real r: ((index * 0.6180339887) % 1)
            width: (sky.kind === "pour" ? 3 : 2) * Theme.s
            height: (sky.kind === "drizzle" ? 22 : 34 + r * 30) * Theme.s
            radius: width / 2
            rotation: 12
            gradient: Gradient { GradientStop { position: 0; color: "#00dcebff" } GradientStop { position: 1; color: "#a0dcebff" } }
            x: r * (sky.width + 200 * Theme.s) - 100 * Theme.s
            NumberAnimation on y {
                running: sky.running
                loops: Animation.Infinite
                from: -100 * Theme.s - (index % 7) * sky.height / 7
                to: sky.height + 60 * Theme.s
                duration: (sky.kind === "drizzle" ? 1700 : 900) + (index % 5) * 120
            }
        }
    }
    // ---- Snow ----
    Repeater {
        model: sky.kind === "snow" ? 80 : 0
        Rectangle {
            id: flake
            required property int index
            readonly property real r: ((index * 0.6180339887) % 1)
            width: (5 + r * 7) * Theme.s; height: width; radius: width / 2
            color: "#e6ffffff"
            property real home: r * sky.width
            x: home
            NumberAnimation on y {
                running: sky.running
                loops: Animation.Infinite
                from: -20 * Theme.s - (index % 9) * sky.height / 9
                to: sky.height + 20 * Theme.s
                duration: 9000 + (index % 6) * 1400
            }
            SequentialAnimation on x {
                running: sky.running
                loops: Animation.Infinite
                NumberAnimation { from: flake.home - 30 * Theme.s; to: flake.home + 30 * Theme.s; duration: 2400 + (flake.index % 4) * 500; easing.type: Easing.InOutSine }
                NumberAnimation { from: flake.home + 30 * Theme.s; to: flake.home - 30 * Theme.s; duration: 2400 + (flake.index % 4) * 500; easing.type: Easing.InOutSine }
            }
        }
    }
    // ---- Lightning ----
    Rectangle {
        id: flash
        anchors.fill: parent
        color: "white"
        opacity: 0
        SequentialAnimation {
            id: strike
            NumberAnimation { target: flash; property: "opacity"; to: 0.55; duration: 60 }
            NumberAnimation { target: flash; property: "opacity"; to: 0.05; duration: 90 }
            NumberAnimation { target: flash; property: "opacity"; to: 0.4; duration: 50 }
            NumberAnimation { target: flash; property: "opacity"; to: 0; duration: 700; easing.type: Easing.OutQuad }
        }
        Timer {
            running: sky.running && sky.kind === "storm"
            repeat: true
            interval: 6000
            onTriggered: { interval = 4000 + Math.random() * 9000; strike.restart() }
        }
    }
}
