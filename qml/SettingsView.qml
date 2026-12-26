import QtQuick
import QtQuick.Controls
import Reely

// The settings: what they're about on the left, the settings themselves on
// the right. Right or OK goes in, Left or Back returns. What needs more than
// a switch opens a menu; what the rest of reely does (standby, updates...)
// is asked of Main.qml with `requested`.
//
// A row: { label, detail, value, on (a switch), run, step(direction) }, or
// { head } for a title above the rows that follow.
FocusScope {
    id: root
    objectName: "settings"

    signal requested(string what)
    signal menuRequested(string title, var actions, string note)
    signal said(string message)

    property var facts: ({})        // from Main: { sleep }, a text it has already
    readonly property bool boxed: Updater.supported        // reely has the box to itself
    readonly property var pages: [
        { key: "bluetooth", name: qsTr("Controllers and Bluetooth") },
        { key: "power", name: qsTr("Standby and switching off") },
        { key: "sound", name: qsTr("Sound") },
        { key: "picture", name: qsTr("Picture") },
        { key: "servers", name: qsTr("Servers") },
        { key: "phone", name: qsTr("Phone") },
        { key: "voice", name: qsTr("Voice") },
        { key: "saver", name: qsTr("Screensaver") },
        { key: "updates", name: qsTr("Updates") },
        { key: "about", name: qsTr("About this box") },
    ]
    readonly property string page: pages[topics.currentIndex].key
    property var rows: []
    property int saverCount: 0
    // Through here, so what reads a setting is drawn again when one changes.
    // (A bare "Prefs.count" is dropped by the compiler.)
    readonly property int changes: Prefs.count
    function pref(key) { return changes >= 0 ? Prefs.value(key) : undefined }

    // Drawn again whenever something it shows changes. The rows stay the same
    // items, so the focus stays where it is.
    readonly property var wanted: {
        return page === "bluetooth" ? bluetoothRows() : page === "power" ? powerRows() : page === "sound" ? soundRows()
             : page === "picture" ? pictureRows() : page === "servers" ? serverRows() : page === "phone" ? phoneRows()
             : page === "voice" ? voiceRows() : page === "saver" ? saverRows() : page === "updates" ? updateRows() : aboutRows()
    }
    onWantedChanged: {
        rows = wanted
        if (list.currentIndex >= rows.length || !rows[list.currentIndex] || rows[list.currentIndex].head)
            list.first()
    }
    onPageChanged: Qt.callLater(list.first)
    property var sound: ({})
    Connections { target: Sound; function onChanged() { root.sound = Sound.status() } }

    StackView.onActivated: {
        sound = Sound.status()
        saverCount = ScreensaverClips.clips().length
        Library.checkServers()
        if (!sheet.isOpen && !list.activeFocus) topics.forceActiveFocus()
    }

    // ---- What the rows say -------------------------------------------------
    function toggle(key, label, detail) {
        return { label: label, detail: detail || "", on: pref(key), run: () => Prefs.set(key, !Prefs.value(key)) }
    }
    function pick(key, title, choices) {
        menuRequested(title, choices.map(c => ({ label: c[1], ticked: pref(key) === c[0], run: () => Prefs.set(key, c[0]) })), "")
    }
    function kindName(d) {
        return d.kind === "controller" ? (/dualsense/i.test(d.name) ? qsTr("PS5 controller, over Bluetooth") : qsTr("Controller, over Bluetooth"))
             : d.kind === "keyboard" ? qsTr("Keyboard, over Bluetooth") : d.kind === "mouse" ? qsTr("Mouse, over Bluetooth")
             : qsTr("Remote, over Bluetooth")
    }
    function bluetoothRows() {
        const out = [], state = Bluetooth.state
        out.push(state === "on" ? { label: qsTr("Pair a Bluetooth device"), detail: qsTr("A controller, a remote or a keyboard"), run: () => sheet.open() }
               : state === "off" ? { label: qsTr("Pair a Bluetooth device"), detail: qsTr("Press OK to switch Bluetooth on first"), run: () => Bluetooth.setOn(true) }
               : state === "stuck" ? { label: qsTr("Bluetooth doesn't start"), detail: qsTr("Take the dongle out and plug it in again. If that doesn't help, restart the box."), run: () => Bluetooth.setOn(true) }
               : { label: qsTr("There is no Bluetooth in this box"), detail: qsTr("Plug a USB Bluetooth dongle into the box, and reely finds it by itself") })
        if (Bluetooth.paired.length > 0) out.push({ head: qsTr("Paired") })
        for (const d of Bluetooth.paired)
            out.push({ label: d.name, detail: kindName(d),
                       value: !d.connected ? qsTr("Not connected") : d.battery >= 0 ? qsTr("Connected · battery %1%").arg(d.battery) : qsTr("Connected"),
                       run: () => root.deviceMenu(d) })
        if (state === "on" || state === "off") {
            out.push({ head: qsTr("With Bluetooth") })
            if (Standby.possible)
                out.push({ label: qsTr("Wake the box from standby"), detail: qsTr("With a button on what you paired, such as the PS button"),
                           on: Bluetooth.wake, run: () => Bluetooth.setWake(!Bluetooth.wake) })
            out.push({ label: qsTr("Bluetooth"), on: state === "on", run: () => Bluetooth.setOn(state !== "on") })
        }
        if (Gamepads.cabled.length > 0) out.push({ head: qsTr("On a cable") })
        for (const name of Gamepads.cabled) out.push({ label: name, value: qsTr("Connected") })
        out.push({ head: qsTr("Help") })
        if (state !== "none") out.push({ label: qsTr("It doesn't work"), detail: qsTr("Shows what the dongle does, so that you can take a photo of it"), run: () => Bluetooth.report() })
        out.push({ label: qsTr("How a controller works in reely"), run: () => root.requested("controllers") })
        return out
    }
    function deviceMenu(d) {
        const items = [d.connected ? { label: qsTr("Disconnect"), run: () => Bluetooth.disconnectFrom(d.path) }
                                   : { label: qsTr("Connect"), detail: qsTr("Switch the device on first"), run: () => Bluetooth.connectTo(d.path) },
                       { label: qsTr("Forget this device"), detail: qsTr("To use it again, you have to pair it again"), run: () => Bluetooth.forget(d.path) }]
        menuRequested(d.name, items, "")
    }
    function wokenBy() {
        const names = { usb: qsTr("Remote or keyboard"), bluetooth: qsTr("Bluetooth"), network: qsTr("Phone app") }
        return Standby.wakers.map(w => names[w]).join(", ") || qsTr("Not tested yet")
    }
    function powerRows() {
        if (!boxed) return [{ label: qsTr("reely can't switch this computer off") }]
        const ready = Standby.possible && Standby.works, hours = Power.idleHours, out = []
        if (ready) out.push({ label: qsTr("Go to standby now"), run: () => root.requested("standby") })
        out.push({ label: qsTr("Shut down"), run: () => root.requested("shutdown") })
        out.push({ label: qsTr("Restart the box"), run: () => root.requested("restart") })
        out.push({ head: qsTr("By itself") })
        out.push({ label: qsTr("Sleep timer"), value: facts.sleep || "", run: () => root.requested("sleep") })
        out.push({ label: qsTr("When nothing happens"), run: () => root.requested("idle"),
                   value: hours === 0 ? qsTr("The box stays on") : Standby.on ? qsTr("Standby after %1 hours").arg(hours) : qsTr("Shut down after %1 hours").arg(hours) })
        if (Standby.possible && !Installer.live) {
            out.push({ head: qsTr("Standby") })
            out.push(ready ? { label: qsTr("Test standby again"), value: qsTr("Works"), run: () => root.requested("tryStandby") }
                           : { label: qsTr("Try standby"), detail: qsTr("The box sleeps, and is back within seconds"), run: () => root.requested("tryStandby") })
            if (ready) out.push({ label: qsTr("Test what wakes the box"), value: wokenBy(), run: () => root.requested("tryButton") })
        }
        return out
    }
    function outputName(o) {
        return o.tv ? o.tv + " (" + o.name + ")" : o.name + " · " + o.cardName
    }
    function soundRows() {
        const outs = sound.outputs || [], now = outs.find(o => o.current), test = sound.test || ({}), use = sound.use || ({})
        const delay = pref("audio/delayMs"), speakers = pref("audio/maxChannels")
        const out = []
        if (now)
            out.push({ label: qsTr("Sound goes to"), detail: use.state === "failed" ? use.message : "",
                       value: use.state === "working" || use.state === "done" ? qsTr("Changing…") : outputName(now),
                       run: () => root.chooseOutput(outs) })
        if (now) out.push({ label: qsTr("Play a test sound"), value: test.state === "playing" ? qsTr("Playing…") : test.state === "failed" ? qsTr("That didn't work") : "",
                            run: () => { const e = Sound.test(now.card, now.dev); if (e) root.said(qsTr("The test sound didn't play: %1").arg(e)) } })
        const names = [[0, qsTr("Automatic")], [2, qsTr("Stereo")], [6, "5.1"], [8, "7.1"]]
        out.push({ label: qsTr("Speakers"), value: (names.find(n => n[0] === speakers) || [0, speakers])[1], run: () => root.pick("audio/maxChannels", qsTr("Speakers"), names) })
        const raw = pref("audio/passthrough") !== ""
        out.push({ label: qsTr("Send Dolby and DTS to the receiver"), detail: qsTr("Only if your receiver or soundbar can play them"), on: raw,
                   run: () => Prefs.set("audio/passthrough", raw ? "" : "ac3,eac3,dts") })
        out.push({ label: qsTr("Lip sync"), detail: qsTr("Move the sound with left and right. OK sets it back to zero."),
                   value: "‹  " + (delay === 0 ? qsTr("0 ms") : delay > 0 ? qsTr("%1 ms later").arg(delay) : qsTr("%1 ms earlier").arg(-delay)) + "  ›",
                   run: () => Prefs.set("audio/delayMs", 0),
                   step: d => Prefs.set("audio/delayMs", Math.max(-2000, Math.min(2000, Prefs.value("audio/delayMs") + d * 20))) })
        return out
    }
    function chooseOutput(outs) {
        menuRequested(qsTr("Where should the sound go?"), outs.map(o => ({
            label: o.tv || o.name, detail: o.tv ? o.name : o.cardName, ticked: o.current,
            run: () => {
                if (o.current) return
                const e = Sound.use(o.card, o.dev)
                if (e) root.said(qsTr("The sound couldn't be changed: %1").arg(e))
            } })), qsTr("reely starts again to use the new output."))
    }
    function pictureRows() {
        return [toggle("display/matchFrameRate", qsTr("Match the film's frame rate"), qsTr("Smoother, but the screen may go black for a moment when a film starts")),
                toggle("display/intro", qsTr("Start-up animation")),
                { head: qsTr("On the TV app's first page") },
                toggle("home/recentlyAdded", qsTr("Show what was added recently"))]
    }
    function serverRows() {
        const out = []
        for (const s of Library.servers)
            out.push({ label: s.name, detail: (s.kind === "plex" ? "Plex" : "Jellyfin") + (s.userName ? " · " + s.userName : ""),
                       value: s.active ? qsTr("In use") : s.state === "offline" ? qsTr("Can't be reached") : "", run: () => root.serverMenu(s) })
        out.push({ label: qsTr("Add a server"), detail: qsTr("Jellyfin or Plex"), run: () => root.requested("addServer") })
        return out
    }
    function serverMenu(s) {
        const items = s.active ? [] : [{ label: qsTr("Use this server"), run: () => Library.switchServer(s.id) }]
        items.push({ label: qsTr("Remove"), detail: qsTr("You can sign in again at any time"), run: () => root.menuRequested(qsTr("Remove %1 from reely?").arg(s.name), [
            { label: qsTr("Cancel"), run: () => {} }, { label: qsTr("Remove"), run: () => Library.removeServer(s.id) }], "") })
        menuRequested(s.name, items, "")
    }
    function phoneRows() {
        const url = Box.webUrl()
        return [{ label: qsTr("Connect a phone or laptop"), detail: qsTr("Shows a code to scan, and the password"), run: () => root.requested("connect") },
                { label: qsTr("Address"), value: url ? url.replace(/^http:\/\//, "").replace(/\/$/, "") : qsTr("No network yet") },
                { head: qsTr("On the phone you can also") },
                { label: qsTr("Add games and screensaver videos, make a backup, and set up a login for the box"), wrap: true, run: () => root.requested("connect") }]
    }
    function voiceRows() {
        const state = Voice.state, out = []
        out.push({ label: qsTr("Voice control"), on: state === "on" || state === "installing",
                   detail: state === "installing" ? qsTr("Downloading the speech software · %1%").arg(Voice.percent)
                         : state === "failed" ? Voice.error
                         : state === "on" ? qsTr("Hold the microphone button in the reely app, speak, and let go")
                         : qsTr("Speak to your phone, and the TV does it. The box downloads about 50 MB once."),
                   run: () => Voice.setOn(state === "off" || state === "failed") })
        if (state === "on") {
            out.push({ label: qsTr("The last answer took"), value: Voice.took < 0 ? qsTr("Not used yet") : qsTr("%1 seconds").arg((Voice.took / 1000).toFixed(1)) })
            out.push({ head: qsTr("What you can say, in English") })
            out.push({ label: qsTr("\"Pause\", \"Play\", \"Stop\", \"Back ten seconds\", \"Volume up\""), wrap: true })
            out.push({ label: qsTr("\"Open YouTube\", \"Home\", \"Back\", \"Settings\", \"What's the weather?\""), wrap: true })
            out.push({ label: qsTr("\"Play\" or \"Search for\" and the name of a film or series"), wrap: true })
            out.push({ label: qsTr("\"Play the next episode of\" and the name of a series, or \"Next episode\""), wrap: true })
            out.push({ label: qsTr("\"Search YouTube for\" and what you want to see"), wrap: true })
            out.push({ label: qsTr("\"Go to standby\", \"Sleep timer one hour\""), wrap: true })
        }
        out.push({ head: qsTr("Good to know") })
        out.push({ label: qsTr("The box understands you by itself. What you say isn't kept, and doesn't go to the internet."), wrap: true })
        return out
    }
    function saverRows() {
        const m = pref("screensaver/minutes")
        const names = [[2, qsTr("After 2 minutes")], [5, qsTr("After 5 minutes")], [10, qsTr("After 10 minutes")], [30, qsTr("After 30 minutes")], [0, qsTr("Never")]]
        return [{ label: qsTr("Show the screensaver now"), run: () => root.requested("saver") },
                { label: qsTr("Starts by itself"), value: (names.find(n => n[0] === m) || [0, qsTr("After %1 minutes").arg(m)])[1],
                  run: () => root.pick("screensaver/minutes", qsTr("When does the screensaver start?"), names) },
                { label: qsTr("Videos on the box"), detail: qsTr("Choose or add them on your phone, under Screensaver"),
                  value: saverCount === 0 ? qsTr("None") : String(saverCount), run: () => root.requested("connect") }]
    }
    function updateRows() {
        const out = []
        if (boxed && !Installer.live)
            out.push({ label: Updater.any ? qsTr("Install the update") : Updater.reboot ? qsTr("Restart to finish updating") : qsTr("Check for updates"),
                       detail: Updater.checked > 0 ? qsTr("Last checked on %1").arg(Qt.formatDateTime(new Date(Updater.checked * 1000), "d MMMM, HH:mm")) : "",
                       value: Updater.available ? qsTr("reely %1").arg(Updater.available) : Updater.others > 0 ? Theme.count(Updater.others, qsTr("update"), qsTr("updates"))
                            : Updater.state === "checking" ? qsTr("Checking…") : Updater.checked > 0 && !Updater.reboot ? qsTr("Up to date") : "",
                       run: () => root.requested("update") })
        else
            out.push({ label: qsTr("Updates aren't installed from here") , detail: Installer.live ? qsTr("Install reely on the box first") : "" })
        out.push({ label: qsTr("This version"), value: Updater.current ? "reely " + Updater.current : "reely" })
        return out
    }
    function aboutRows() {
        const url = Box.webUrl()
        return [{ label: "reely", value: Updater.current || "" }, { label: qsTr("Name of the box"), value: Box.hostName() },
                { label: qsTr("Network address"), value: url ? url.replace(/^http:\/\//, "").replace(/:.*$/, "") : qsTr("No network yet") },
                { label: qsTr("Free space"), value: qsTr("%1 GB").arg(Math.round(Box.freeGigabytes())) }]
    }

    // ---- On the screen -----------------------------------------------------
    Rectangle { anchors.fill: parent; color: Theme.background }
    Text {
        x: 92 * Theme.s; y: 60 * Theme.s
        text: qsTr("Settings")
        color: Theme.text
        font.pixelSize: 54 * Theme.s
        font.weight: Font.Bold
    }

    ListView {
        id: topics
        x: 60 * Theme.s; y: 170 * Theme.s
        width: 560 * Theme.s; height: contentHeight
        interactive: false
        keyNavigationEnabled: true
        model: root.pages
        focus: true
        delegate: Rectangle {
            required property var modelData
            readonly property bool here: ListView.isCurrentItem
            readonly property bool focused: here && topics.activeFocus
            width: topics.width; height: 78 * Theme.s
            radius: 16 * Theme.s
            color: focused ? Theme.text : here ? "#23262d" : "transparent"
            Text {
                anchors { left: parent.left; leftMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                text: modelData.name
                color: focused ? Theme.background : here ? Theme.text : Theme.textDim
                font.pixelSize: 32 * Theme.s
                font.weight: here ? Font.DemiBold : Font.Normal
            }
        }
        Keys.onPressed: event => {
            if (event.key !== Qt.Key_Right && !Theme.isSelect(event.key)) return
            list.first()
            list.forceActiveFocus()
            event.accepted = true
        }
    }

    ListView {
        id: list
        x: 690 * Theme.s; y: 148 * Theme.s
        width: 1150 * Theme.s; height: root.height - y - 40 * Theme.s
        clip: true
        interactive: false
        keyNavigationEnabled: false      // the titles are skipped: see go()
        spacing: 10 * Theme.s
        highlightMoveDuration: Theme.fast
        preferredHighlightBegin: 100 * Theme.s
        preferredHighlightEnd: height - 100 * Theme.s
        highlightRangeMode: ListView.ApplyRange
        model: root.rows.length
        function first() { currentIndex = Math.max(0, root.rows.findIndex(r => !r.head)) }
        function go(d) {
            let i = currentIndex + d
            while (root.rows[i] && root.rows[i].head) i += d
            if (root.rows[i]) currentIndex = i
        }
        delegate: Item {
            id: cell
            required property int index
            readonly property var row: root.rows[index] || ({})
            readonly property bool title: !!row.head
            readonly property bool focused: list.activeFocus && ListView.isCurrentItem
            width: list.width
            height: (title ? 64 * Theme.s : Math.max((row.detail ? 112 : 88) * Theme.s, words.implicitHeight + 28 * Theme.s))
            Text {
                visible: cell.title
                anchors { left: parent.left; leftMargin: 32 * Theme.s; bottom: parent.bottom; bottomMargin: 8 * Theme.s }
                text: cell.row.head || ""
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                font.weight: Font.DemiBold
            }
            Rectangle {
                visible: !cell.title
                anchors.fill: parent
                radius: 18 * Theme.s
                // What can't be pressed is only read: focused, but not lit up.
                color: cell.focused ? (cell.row.run ? Theme.text : "#2b2e36") : "#17191e"
                Behavior on color { ColorAnimation { duration: Theme.fast } }
                readonly property bool lit: cell.focused && !!cell.row.run
                id: plate
                Column {
                    id: words
                    anchors { left: parent.left; leftMargin: 32 * Theme.s; right: cell.row.on !== undefined ? knob.left : what.left; rightMargin: 24 * Theme.s; verticalCenter: parent.verticalCenter }
                    spacing: 4 * Theme.s
                    Text {
                        width: parent.width
                        text: cell.row.label || ""
                        textFormat: Text.PlainText
                        elide: cell.row.wrap ? Text.ElideNone : Text.ElideRight
                        wrapMode: cell.row.wrap ? Text.WordWrap : Text.NoWrap
                        color: plate.lit ? Theme.background : Theme.text
                        font.pixelSize: 32 * Theme.s
                        font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        visible: text.length > 0
                        text: cell.row.detail || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: plate.lit ? "#4a4d55" : Theme.textDim
                        font.pixelSize: 25 * Theme.s
                    }
                }
                Text {
                    id: what
                    anchors { right: parent.right; rightMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                    width: Math.min(implicitWidth, 640 * Theme.s)
                    horizontalAlignment: Text.AlignRight
                    text: cell.row.value || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: plate.lit ? "#4a4d55" : Theme.textDim
                    font.pixelSize: 28 * Theme.s
                }
                Rectangle {
                    id: knob
                    visible: cell.row.on !== undefined
                    anchors { right: parent.right; rightMargin: 32 * Theme.s; verticalCenter: parent.verticalCenter }
                    width: 76 * Theme.s; height: 42 * Theme.s; radius: height / 2
                    color: cell.row.on ? (plate.lit ? "#c98f25" : Theme.accent) : plate.lit ? "#9a9ca3" : "#4a4d55"
                    Rectangle {
                        width: 32 * Theme.s; height: width; radius: width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        x: cell.row.on ? parent.width - width - 5 * Theme.s : 5 * Theme.s
                        Behavior on x { NumberAnimation { duration: Theme.fast } }
                        color: "white"
                    }
                }
            }
        }
        Keys.onPressed: event => {
            const k = event.key, row = root.rows[currentIndex] || ({})
            if (k === Qt.Key_Down) go(1)
            else if (k === Qt.Key_Up) go(-1)
            else if ((k === Qt.Key_Left || k === Qt.Key_Right) && row.step) row.step(k === Qt.Key_Right ? 1 : -1)
            else if (k === Qt.Key_Left || Theme.isBack(k)) topics.forceActiveFocus()
            else if (Theme.isSelect(k)) { if (row.run) row.run() }
            else if (k !== Qt.Key_Right) return
            event.accepted = true
        }
    }

    PairSheet {
        id: sheet
        anchors.fill: parent
        onClosed: list.forceActiveFocus()
        onPaired: (name, connected) => root.said(connected ? qsTr("%1 is paired").arg(name)
            : qsTr("%1 is paired. Switch it on, and it connects by itself.").arg(name))
    }
    Connections {
        target: Bluetooth
        enabled: !sheet.isOpen
        function onFailed(message) { root.said(message) }
        function onReported(text) { root.menuRequested(qsTr("What Bluetooth does"), [{ label: qsTr("Close"), run: () => {} }], text) }
    }
}
