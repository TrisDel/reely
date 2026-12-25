import QtQuick
import Reely

// The weather signs, drawn here: sun, moon, partly, partly-night, cloud,
// fog, rain, snow, storm.
Canvas {
    id: icon
    property string kind: ""
    onKindChanged: requestPaint()
    onWidthChanged: requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.reset()
        c.translate(width / 2, height / 2)
        c.scale(width / 120, width / 120)
        c.lineCap = "round"; c.lineJoin = "round"
        const disc = (x, y, r, color) => { c.fillStyle = color; c.beginPath(); c.arc(x, y, r, 0, 2 * Math.PI); c.fill() }
        const line = (x1, y1, x2, y2) => { c.beginPath(); c.moveTo(x1, y1); c.lineTo(x2, y2); c.stroke() }
        const cloud = y => {
            c.fillStyle = "#f3f1ec"
            for (const p of [[-34, 2 + y, 22], [-4, -10 + y, 32], [30, -1 + y, 25]]) { c.beginPath(); c.arc(p[0], p[1], p[2], 0, 2 * Math.PI); c.fill() }
            c.fillRect(-34, y, 64, 24)
        }
        const moon = (x, y, r) => {
            c.fillStyle = "#f6e7b0"
            c.beginPath(); c.arc(x, y, r, 0.35 * Math.PI, 1.65 * Math.PI)
            c.quadraticCurveTo(x - r * 0.35, y, x + r * Math.cos(0.35 * Math.PI), y + r * Math.sin(0.35 * Math.PI)); c.fill()
        }
        if (kind === "sun") {
            disc(0, 0, 27, "#ffcc38")
            c.strokeStyle = "#ffcc38"; c.lineWidth = 7
            for (let i = 0; i < 8; ++i) { const a = i * Math.PI / 4; line(39 * Math.cos(a), 39 * Math.sin(a), 49 * Math.cos(a), 49 * Math.sin(a)) }
        } else if (kind === "moon") moon(6, 0, 40)
        else if (kind === "partly") { disc(22, -20, 25, "#ffcc38"); cloud(10) }
        else if (kind === "partly-night") { moon(28, -20, 25); cloud(10) }
        else if (kind === "cloud") cloud(2)
        else if (kind === "fog") {
            cloud(-14)
            c.strokeStyle = "#c9d3db"; c.lineWidth = 6
            line(-46, 24, 40, 24); line(-32, 38, 50, 38)
        } else if (kind === "rain") {
            cloud(-14)
            c.strokeStyle = "#8fd0ff"; c.lineWidth = 7
            line(-26, 24, -33, 42); line(2, 24, -5, 42); line(30, 24, 23, 42)
        } else if (kind === "snow") {
            cloud(-14)
            for (const p of [[-28, 26], [0, 34], [28, 26], [-14, 44], [14, 47]]) disc(p[0], p[1], 5, "#ffffff")
        } else if (kind === "storm") {
            cloud(-14)
            c.fillStyle = "#ffcc38"
            c.beginPath(); c.moveTo(4, 14); c.lineTo(-16, 36); c.lineTo(-2, 36); c.lineTo(-8, 56); c.lineTo(16, 29); c.lineTo(2, 29); c.closePath(); c.fill()
        }
    }
}
