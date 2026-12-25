import QtQuick
import Reely

// The bars that move with the music (Music.levels, see Spectrum.h). They
// rise at once and fall softly.
Item {
    id: eq
    property var values: []
    property real gap: 0.32         // of a bar's place
    property color high: Theme.accent
    property color low: "#ff7a1a"

    Timer {
        interval: 50
        repeat: true
        running: eq.visible && (Music.playing || eq.moving)
        onTriggered: {
            const now = Music.levels(), out = []
            let any = false
            for (let i = 0; i < now.length; ++i) {
                const v = Math.max(now[i], (eq.values[i] || 0) * 0.84 - 0.004)
                out.push(v)
                if (v > 0.01) any = true
            }
            eq.values = out
            eq.moving = any
        }
    }
    property bool moving: false

    Repeater {
        model: 32
        Rectangle {
            required property int index
            readonly property real place: eq.width / 32
            x: index * place + place * eq.gap / 2
            width: place * (1 - eq.gap)
            height: Math.max(width * 0.35, eq.height * (eq.values[index] || 0))
            y: eq.height - height
            radius: width * 0.25
            gradient: Gradient {
                GradientStop { position: 0; color: eq.high }
                GradientStop { position: 1; color: eq.low }
            }
        }
    }
}
