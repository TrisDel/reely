import QtQuick
import QtQuick.Effects
import Reely

// The start-up animation, over everything else while reely starts. Drawn
// by reely itself (no video: a video started while reely is still starting
// up sometimes showed nothing), from layers of the approved design in
// intro/ and one clock, `t`, in seconds:
//   - the boot picture (the box showed the same one while starting)
//   0.32-0.88  the dial's ticks light up clockwise, each flashing warm and
//              cooling to grey
//   0.82-1.22  the ring draws itself clockwise with a spark at its head, and
//              flares when it closes; warm light spills into the room
//   1.18-1.62  the play button rises in with a small settle
//   2.0-2.6    it settles on the icon itself; then a fade into reely
// Any key skips it. Off with display/intro=false (the phone's settings).
FocusScope {
    id: root
    anchors.fill: parent
    focus: true

    signal done()

    readonly property int fadeMs: 450
    readonly property real tStart: 0.25    // the boot picture is this moment
    readonly property real tFade: 2.75     // the fade into reely starts here
    property real t: tStart
    property bool finishing: false
    property bool started: false

    function finish() {
        if (finishing)
            return
        finishing = true
        clock.stop()
        fadeOut.start()
    }
    function begin() {
        if (started || finishing)
            return
        started = true
        clock.start()
    }

    // ---- timing helpers (as in the design) ----
    function clamp(x) { return Math.min(1, Math.max(0, x)) }
    function prog(a, b) { return clamp((t - a) / (b - a)) }
    function easeOut(x) { return 1 - Math.pow(1 - x, 3) }
    function easeInOut(x) { return x < .5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2 }
    function mix(a, b, x) { return a + (b - a) * x }

    readonly property real ringP: easeInOut(prog(0.82, 1.22))                  // drawn so far
    readonly property real flare: prog(1.18, 1.32) * (1 - prog(1.32, 1.75))
    readonly property real restMix: easeInOut(prog(1.40, 2.10))                // flare -> calm
    readonly property real playP: prog(1.18, 1.62)
    readonly property real endMix: easeInOut(prog(2.0, 2.6))                   // -> the icon itself

    NumberAnimation on t {
        id: clock
        running: false
        from: root.tStart
        to: root.tFade
        duration: (root.tFade - root.tStart) * 1000
        onFinished: root.finish()
    }

    Rectangle { anchors.fill: parent; color: "black" }

    // Warm light in the room, behind the tile.
    Image {
        anchors.fill: parent
        source: "../intro/bloom.png"
        fillMode: Image.PreserveAspectFit
        smooth: true
        opacity: Math.min(1, root.ringP * 0.7 + root.flare * 0.5) * root.mix(1, 0.75, root.prog(1.75, 2.4))
        visible: opacity > 0
    }

    // The icon's area: 620 of 1080 lines, centred (the design's own frame).
    Item {
        id: stage
        readonly property real k: width / 1254          // the design's units
        width: Math.min(parent.width / 1920, parent.height / 1080) * 620
        height: width
        anchors.centerIn: parent

        // The tile, its ring still dark: the boot picture, in layers.
        Image {
            anchors.fill: parent
            source: "../intro/tile.png"
            smooth: true
        }

        // The dial: 60 marks, a dot every quarter.
        Repeater {
            model: 60
            Rectangle {
                required property int index
                readonly property bool dot: index % 15 === 0
                readonly property real a: index / 60 * 2 * Math.PI - Math.PI / 2
                readonly property real r: dot ? 447 : 445
                readonly property real t0: 0.32 + index * (0.56 / 60)
                readonly property real on: root.easeOut(root.prog(t0, t0 + 0.08))
                readonly property real cool: root.easeInOut(root.prog(t0 + 0.05, t0 + 0.45))
                width: (dot ? 20 : 26) * stage.k
                height: (dot ? 20 : 4) * stage.k
                radius: height / 2
                x: (626 + Math.cos(a) * r) * stage.k - width / 2
                y: (605 + Math.sin(a) * r * 0.945) * stage.k - height / 2
                rotation: dot ? 0 : Math.atan2(Math.sin(a) * 0.945, Math.cos(a)) * 180 / Math.PI
                antialiasing: true
                color: Qt.rgba(root.mix(255, 200, cool) / 255, root.mix(176, 200, cool) / 255,
                               root.mix(60, 206, cool) / 255, 1)
                opacity: on * root.mix(1, dot ? 0.8 : 0.5, cool)
                visible: on > 0
            }
        }

        // The ring, at its flare, revealed clockwise from the top...
        Image {
            id: ringHot
            anchors.fill: parent
            source: "../intro/ring-hot.png"
            smooth: true
            visible: false
        }
        Canvas {
            id: wedge
            anchors.fill: parent
            visible: false
            layer.enabled: true
            property real sweep: root.ringP
            onSweepChanged: requestPaint()
            onPaint: {
                const c = getContext("2d")
                c.reset()
                if (sweep <= 0)
                    return
                const cx = width / 2, cy = height / 2
                c.fillStyle = "white"
                c.beginPath()
                c.moveTo(cx, cy)
                c.arc(cx, cy, width, -Math.PI / 2, -Math.PI / 2 + sweep * 2 * Math.PI, false)
                c.closePath()
                c.fill()
            }
        }
        MultiEffect {
            anchors.fill: parent
            source: ringHot
            maskEnabled: root.ringP < 1
            maskSource: wedge
            visible: root.ringP > 0 && root.restMix < 1
            opacity: 1 - root.restMix
        }
        // ...settling to its calm glow.
        Image {
            anchors.fill: parent
            source: "../intro/ring-rest.png"
            smooth: true
            opacity: root.restMix
            visible: opacity > 0
        }
        // The spark at the ring's head while it's drawn.
        Image {
            readonly property real a: root.ringP * 2 * Math.PI - Math.PI / 2
            source: "../intro/spark.png"
            width: 160 * stage.k
            height: width
            smooth: true
            x: (626 + Math.cos(a) * 320) * stage.k - width / 2
            y: (605 + Math.sin(a) * 320 * 0.945) * stage.k - height / 2
            visible: root.ringP > 0 && root.ringP < 1
        }

        // The play button, rising in with a small settle.
        Image {
            id: play
            anchors.fill: parent
            source: "../intro/play.png"
            smooth: true
            opacity: root.easeOut(root.prog(1.18, 1.42))
            visible: opacity > 0
            readonly property real spring: root.playP < 1
                ? 1 - Math.cos(root.playP * Math.PI * 1.5) * Math.exp(-root.playP * 5) : 1
            transform: Scale {
                origin.x: 640 * stage.k
                origin.y: 614 * stage.k
                xScale: root.mix(0.78, 1, play.spring)
                yScale: root.mix(0.78, 1, play.spring)
            }
        }
    }

    // It settles on the icon itself.
    Image {
        anchors.fill: parent
        source: "../intro/end.png"
        fillMode: Image.PreserveAspectFit
        smooth: true
        opacity: root.endMix
        visible: opacity > 0
    }

    // Two things before it plays: the TV shows reely's own mode (reely may
    // switch it as it starts, and the TV is dark for a moment then), and
    // reely's window has been on screen for a moment.
    property bool windowShown: false
    function maybeBegin() { if (Display.screenReady && windowShown) startSoon.restart() }
    Connections {
        target: Display
        function onScreenReadyChanged() { root.maybeBegin() }
    }
    Connections {
        target: root.Window.window
        enabled: !root.windowShown && !shownSoon.running
        function onFrameSwapped() { shownSoon.start() }
    }
    Timer { id: shownSoon; interval: 300; onTriggered: { root.windowShown = true; root.maybeBegin() } }
    Timer { id: startSoon; interval: 100; onTriggered: root.begin() }
    Timer { interval: 6000; running: true; onTriggered: root.begin() }        // TV never "ready"
    Timer { interval: 14000; running: true; onTriggered: root.finish() }      // a safety net

    Component.onCompleted: forceActiveFocus()

    NumberAnimation {
        id: fadeOut
        target: root
        property: "opacity"
        to: 0
        duration: root.fadeMs
        easing.type: Easing.InOutQuad
        onFinished: root.done()
    }

    Keys.onPressed: event => {
        event.accepted = true
        root.finish()
    }
}
