import QtQuick
import Reely

// The music player's button signs, drawn here (no icon font on the box).
Canvas {
    id: icon
    property string kind: "play"
    property color color: Theme.text
    onKindChanged: requestPaint()
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onPaint: {
        const c = getContext("2d"), u = width / 24
        c.reset()
        c.scale(u, u)
        c.fillStyle = c.strokeStyle = icon.color
        c.lineWidth = 2; c.lineCap = "round"; c.lineJoin = "round"
        const tri = (x, dir) => { c.beginPath(); c.moveTo(x, 5); c.lineTo(x + 9 * dir, 12); c.lineTo(x, 19); c.closePath(); c.fill() }
        const line = pts => { c.beginPath(); c.moveTo(pts[0], pts[1]); for (let i = 2; i < pts.length; i += 2) c.lineTo(pts[i], pts[i + 1]); c.stroke() }
        if (kind === "play") { c.beginPath(); c.moveTo(7, 4); c.lineTo(20, 12); c.lineTo(7, 20); c.closePath(); c.fill() }
        else if (kind === "pause") { c.fillRect(6, 4, 4.5, 16); c.fillRect(13.5, 4, 4.5, 16) }
        else if (kind === "next") { tri(4, 1); tri(11, 1); c.fillRect(20, 5, 2, 14) }
        else if (kind === "previous") { tri(20, -1); tri(13, -1); c.fillRect(2, 5, 2, 14) }
        else if (kind === "stop") c.fillRect(5, 5, 14, 14)
        else if (kind === "shuffle") {
            line([3, 7, 7, 7, 15, 17, 21, 17]); line([3, 17, 7, 17, 9.5, 14]); line([12.5, 10, 15, 7, 21, 7])
            line([18.5, 4.5, 21, 7, 18.5, 9.5]); line([18.5, 14.5, 21, 17, 18.5, 19.5])
        } else if (kind === "repeat") {
            line([4, 11, 4, 7, 20, 7]); line([17.5, 4.5, 20, 7, 17.5, 9.5])
            line([20, 13, 20, 17, 4, 17]); line([6.5, 14.5, 4, 17, 6.5, 19.5])
        } else if (kind === "queue") {
            line([4, 6, 20, 6]); line([4, 12, 20, 12]); line([4, 18, 12, 18])
        } else if (kind === "note") {
            line([9, 18, 9, 5, 19, 3, 19, 15.5])
            for (const p of [[6.5, 18], [16.5, 15.5]]) { c.beginPath(); c.arc(p[0], p[1], 2.8, 0, 2 * Math.PI); c.fill() }
        }
    }
}
