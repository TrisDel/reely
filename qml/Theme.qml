pragma Singleton
import QtQuick

// All sizes are designed for a 1920x1080 canvas and scale with the window,
// so the UI looks identical on 1080p and 4K outputs.
QtObject {
    property real s: 1 // set by Main from the window height

    readonly property color background: "#0b0c0f"
    readonly property color surface: "#1b1d23"
    readonly property color text: "#f2f2f4"
    readonly property color textDim: "#a0a3ab"
    readonly property color accent: "#e8b04b"

    readonly property real margin: 96 * s
    readonly property real posterWidth: 220 * s
    readonly property real posterHeight: 330 * s
    readonly property real landscapeWidth: 400 * s
    readonly property real landscapeHeight: 225 * s
    readonly property real squareSize: 260 * s
    readonly property real radius: 12 * s
    readonly property real focusScale: 1.08

    readonly property int fast: 160
    readonly property int normal: 260

    // "1 game" / "3 games"
    function count(n, one, many) { return n + " " + (n === 1 ? one : many) }

    // "1h 52m" / "48m"
    function fmtDuration(sec) {
        if (!(sec > 0)) return ""
        const m = Math.round(sec / 60), h = Math.floor(m / 60)
        return h > 0 ? h + "h " + (m % 60) + "m" : m + "m"
    }

    // "Ends at 22:41" for something of this many seconds starting now.
    function endsAt(sec) {
        if (!(sec > 0)) return ""
        return qsTr("Ends at %1").arg(Qt.formatTime(new Date(Date.now() + sec * 1000), "HH:mm"))
    }

    function fmtTime(sec) {
        if (!(sec > 0)) return "0:00"
        sec = Math.floor(sec)
        const h = Math.floor(sec / 3600), m = Math.floor(sec / 60) % 60, ss = sec % 60
        const pad = n => (n < 10 ? "0" : "") + n
        return h > 0 ? h + ":" + pad(m) + ":" + pad(ss) : m + ":" + pad(ss)
    }

    // Keys from the FLIRC (Kodi profile), a keyboard, or a CEC/media remote.
    // Long presses arrive as their own keys (see src/input/RemoteInput.h):
    // long Select = Menu, long Back = Home, long Play/Pause = Stop.
    function isBack(key) { return key === Qt.Key_Escape || key === Qt.Key_Backspace || key === Qt.Key_Back }
    function isMenu(key) { return key === Qt.Key_Menu || key === Qt.Key_Context1 }
    function isHome(key) { return key === Qt.Key_HomePage }
    function isStop(key) { return key === Qt.Key_MediaStop }
    function isSelect(key) { return key === Qt.Key_Return || key === Qt.Key_Enter || key === Qt.Key_Select }
    function isPlayPause(key) {
        return key === Qt.Key_Space || key === Qt.Key_MediaTogglePlayPause
            || key === Qt.Key_MediaPlay || key === Qt.Key_MediaPause || key === Qt.Key_P
    }
}
