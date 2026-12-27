import QtQuick
import Reely

// A page to read from an app ("reely": 6): a title, a lead, a picture and
// then blocks of text, headings, pictures, quotes, lists and links. Up and
// down scroll; when a link is in view they go to it first, and OK opens it.
FocusScope {
    id: root

    property string app: ""
    property var video: ({})
    property var details: ({})
    property bool loading: false
    property string problem: ""
    signal chosen(var video)

    // Everything below the picture, with the page's rows as links at the end.
    readonly property var blocks: {
        const out = (details.read || []).slice()
        for (const r of details.rows || []) {
            out.push({ kind: "heading", text: r.title, small: true })
            for (const v of (r.videos || []).slice(0, 12)) out.push({ kind: "card", video: v })
        }
        return out
    }
    readonly property bool canFocus: blocks.some(b => b.kind === "link" || b.kind === "card")
    property int current: -1
    onBlocksChanged: { current = -1; flick.contentY = 0 }

    readonly property real step: height * 0.42
    readonly property real deepest: Math.max(0, flick.contentHeight - flick.height)

    function itemOf(i) { const l = lines.itemAt(i); return l ? l : null }
    function visible_(i) {
        const it = itemOf(i)
        if (!it) return false
        const top = col.y + it.y, end = top + it.height
        return end > flick.contentY + 40 * Theme.s && top < flick.contentY + flick.height - 60 * Theme.s
    }
    function show(i) {
        const it = itemOf(i)
        if (!it) return
        const top = col.y + it.y, end = top + it.height, pad = 90 * Theme.s
        if (end > flick.contentY + flick.height - pad) flick.contentY = Math.min(deepest, end - flick.height + pad)
        else if (top < flick.contentY + pad) flick.contentY = Math.max(0, top - pad)
    }
    function move(down) {
        const n = blocks.length
        for (let i = current + (down ? 1 : -1); i >= 0 && i < n; i += down ? 1 : -1) {
            const k = blocks[i].kind
            if (k !== "link" && k !== "card") continue
            if (!visible_(i)) break
            current = i
            show(i)
            return
        }
        const was = flick.contentY
        flick.contentY = down ? Math.min(deepest, was + step) : Math.max(0, was - step)
        if (flick.contentY === was && current >= 0 && !down) { current = -1; return }
        if (current >= 0 && !visible_(current)) current = -1
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Down) move(true)
        else if (event.key === Qt.Key_Up) move(false)
        else if (event.key === Qt.Key_PageDown) flick.contentY = Math.min(deepest, flick.contentY + flick.height * 0.9)
        else if (event.key === Qt.Key_PageUp) flick.contentY = Math.max(0, flick.contentY - flick.height * 0.9)
        else if (Theme.isSelect(event.key) && current >= 0) {
            const b = blocks[current]
            if (b.kind === "card") root.chosen(b.video)
            else root.chosen({ app: b.app, id: b.id, key: b.key, title: b.text, page: true, read: true, channel: "" })
        } else return
        event.accepted = true
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.y + col.height + 160 * Theme.s
        interactive: false
        clip: true
        Behavior on contentY { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

        Column {
            id: col
            x: Theme.margin + 40 * Theme.s
            y: 70 * Theme.s
            width: Math.min(1400 * Theme.s, root.width - 2 * Theme.margin - 80 * Theme.s)
            spacing: 0

            Text {
                text: Videos.about(root.app).name || ""
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                font.weight: Font.DemiBold
                textFormat: Text.PlainText
            }
            Item { width: 1; height: 26 * Theme.s }
            Text {
                width: parent.width
                visible: text.length > 0
                text: (root.details.facts || "").toUpperCase()
                color: Theme.accent
                font.pixelSize: 22 * Theme.s
                font.weight: Font.Bold
                font.letterSpacing: 2 * Theme.s
                textFormat: Text.PlainText
                elide: Text.ElideRight
                bottomPadding: 10 * Theme.s
            }
            Text {
                width: parent.width
                text: root.details.title || root.video.title || ""
                color: Theme.text
                font.pixelSize: 64 * Theme.s
                font.weight: Font.Bold
                lineHeight: 1.08
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
            Text {
                width: parent.width
                visible: text.length > 0
                topPadding: 22 * Theme.s
                text: root.loading ? qsTr("Loading…") : root.problem || root.details.text || ""
                color: root.loading || root.problem ? Theme.textDim : "#dcdee3"
                font.pixelSize: 36 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
            Item {
                visible: !!root.details.art
                width: parent.width
                height: visible ? width * 9 / 16 + 50 * Theme.s : 0
                Rectangle {
                    y: 40 * Theme.s
                    width: parent.width
                    height: parent.width * 9 / 16
                    radius: 18 * Theme.s
                    color: Theme.surface
                    clip: true
                    Image {
                        anchors.fill: parent
                        source: root.details.art || ""
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        sourceSize.width: 1600
                    }
                }
            }
            Repeater {
                id: lines
                model: root.blocks.length
                delegate: Loader {
                    id: line
                    required property int index
                    readonly property var block: root.blocks[index] || ({})
                    readonly property bool on: root.current === index && root.activeFocus
                    width: col.width
                    sourceComponent: block.kind === "heading" ? heading : block.kind === "text" ? paragraph : block.kind === "picture" ? picture
                                   : block.kind === "quote" ? quote : block.kind === "list" ? list : block.kind === "link" ? link
                                   : block.kind === "chart" ? chart : block.kind === "map" ? map : card
                }
            }
            Text {
                visible: !!root.details.from
                topPadding: 50 * Theme.s
                text: qsTr("From %1").arg(root.details.from || "")
                color: Theme.textDim
                font.pixelSize: 24 * Theme.s
                textFormat: Text.PlainText
            }
        }
    }

    // How far down it is.
    Rectangle {
        visible: flick.contentHeight > flick.height * 1.05
        anchors { right: parent.right; rightMargin: 40 * Theme.s; top: parent.top; topMargin: 70 * Theme.s; bottom: parent.bottom; bottomMargin: 70 * Theme.s }
        width: 8 * Theme.s
        radius: width / 2
        color: "#22252c"
        Rectangle {
            width: parent.width
            radius: width / 2
            color: "#6b6f78"
            height: Math.max(40 * Theme.s, parent.height * flick.height / flick.contentHeight)
            y: (parent.height - height) * (root.deepest > 0 ? flick.contentY / root.deepest : 0)
            Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        }
    }

    Component {
        id: heading
        Text {
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            topPadding: (b.small ? 70 : 56) * Theme.s
            bottomPadding: 4 * Theme.s
            text: b.text || ""
            color: Theme.text
            font.pixelSize: (b.small ? 36 : 44) * Theme.s
            font.weight: Font.Bold
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
    }
    Component {
        id: paragraph
        Text {
            width: parent ? parent.width : 0
            topPadding: 26 * Theme.s
            text: parent ? parent.block.text : ""
            color: "#d5d7dc"
            font.pixelSize: 34 * Theme.s
            lineHeight: 1.45
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
    }
    Component {
        id: picture
        Column {
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            topPadding: 40 * Theme.s
            spacing: 14 * Theme.s
            Image {
                id: img
                width: parent.width
                height: status === Image.Ready ? Math.min(width * implicitHeight / Math.max(1, implicitWidth), 760 * Theme.s) : width * 9 / 16
                source: b.url || ""
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignLeft
                asynchronous: true
                sourceSize.width: 1600
                Rectangle { anchors.fill: parent; visible: img.status !== Image.Ready; radius: 18 * Theme.s; color: Theme.surface }
            }
            Text {
                visible: text.length > 0
                width: parent.width
                text: b.caption || ""
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
        }
    }
    Component {
        id: quote
        Item {
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            height: words.height + 50 * Theme.s
            Rectangle { y: 40 * Theme.s; width: 6 * Theme.s; height: words.height - 10 * Theme.s; radius: 3 * Theme.s; color: Theme.accent }
            Column {
                id: words
                x: 40 * Theme.s
                y: 40 * Theme.s
                width: parent.width - x
                spacing: 12 * Theme.s
                Text {
                    width: parent.width
                    text: b.text || ""
                    color: Theme.text
                    font.pixelSize: 38 * Theme.s
                    font.italic: true
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                }
                Text {
                    visible: !!b.by
                    text: "— " + (b.by || "")
                    color: Theme.textDim
                    font.pixelSize: 26 * Theme.s
                    textFormat: Text.PlainText
                }
            }
        }
    }
    Component {
        id: list
        Column {
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            topPadding: 22 * Theme.s
            spacing: 10 * Theme.s
            Repeater {
                model: b.items || []
                Row {
                    required property string modelData
                    spacing: 20 * Theme.s
                    Rectangle { y: 20 * Theme.s; width: 10 * Theme.s; height: width; radius: width / 2; color: Theme.accent }
                    Text {
                        width: col.width - 30 * Theme.s
                        text: modelData
                        color: "#d5d7dc"
                        font.pixelSize: 34 * Theme.s
                        lineHeight: 1.35
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }
    Component {
        id: link
        Item {
            id: linkItem
            readonly property var b: parent ? parent.block : ({})
            readonly property bool on: parent ? parent.on : false
            width: parent ? parent.width : 0
            height: pill.height + 34 * Theme.s
            Rectangle {
                id: pill
                y: 34 * Theme.s
                width: Math.min(linkItem.width, words.implicitWidth + 56 * Theme.s)
                height: words.implicitHeight + 30 * Theme.s
                radius: 16 * Theme.s
                color: linkItem.on ? Theme.text : Theme.surface
                Text {
                    id: words
                    x: 28 * Theme.s
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, linkItem.width - 56 * Theme.s)
                    text: (linkItem.b.text || "") + "  ›"
                    color: linkItem.on ? Theme.background : Theme.text
                    font.pixelSize: 30 * Theme.s
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }
        }
    }
    Component {
        id: card
        Item {
            readonly property var v: parent ? parent.block.video || ({}) : ({})
            readonly property bool on: parent ? parent.on : false
            width: parent ? parent.width : 0
            height: 190 * Theme.s
            Rectangle {
                y: 20 * Theme.s
                width: parent.width
                height: 160 * Theme.s
                radius: 18 * Theme.s
                color: on ? Theme.surface : "transparent"
                border.width: on ? 4 * Theme.s : 0
                border.color: Theme.text
                Rectangle {
                    id: thumb
                    x: 12 * Theme.s
                    anchors.verticalCenter: parent.verticalCenter
                    width: 240 * Theme.s
                    height: 136 * Theme.s
                    radius: 12 * Theme.s
                    color: Theme.surface
                    clip: true
                    Image { anchors.fill: parent; source: v.thumbUrl || ""; fillMode: Image.PreserveAspectCrop; asynchronous: true; sourceSize.width: 480 }
                }
                Column {
                    anchors { left: thumb.right; leftMargin: 30 * Theme.s; right: parent.right; rightMargin: 20 * Theme.s; verticalCenter: parent.verticalCenter }
                    spacing: 8 * Theme.s
                    Text { width: parent.width; text: v.title || ""; color: Theme.text; font.pixelSize: 32 * Theme.s; font.weight: Font.DemiBold; elide: Text.ElideRight; textFormat: Text.PlainText }
                    Text { width: parent.width; visible: text.length > 0; text: v.channel || ""; color: Theme.textDim; font.pixelSize: 24 * Theme.s; elide: Text.ElideRight; textFormat: Text.PlainText }
                }
            }
        }
    }

    // ---- A chart ("reely": 11): lines or bars, up to four series ----------
    readonly property var chartColors: ["#f2a93b", "#5ab0f0", "#7ed69b", "#e07bd8"]
    function niceNumber(v) {
        const a = Math.abs(v)
        const s = a >= 1e6 ? (v / 1e6).toFixed(a >= 1e7 ? 0 : 1) + "M" : a >= 1e4 ? (v / 1e3).toFixed(0) + "k"
                : a >= 100 || Number.isInteger(v) ? Math.round(v).toString() : v.toFixed(a >= 10 ? 1 : 2)
        return s.replace(/(\.\d*?)0+(?=[Mk]?$)/, "$1").replace(/\.(?=[Mk]?$)/, "")
    }
    Component {
        id: chart
        Column {
            id: chartBlock
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            topPadding: 46 * Theme.s
            spacing: 18 * Theme.s
            Text {
                visible: text.length > 0
                width: parent.width
                text: b.title || ""
                color: Theme.text
                font.pixelSize: 32 * Theme.s
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
            Row {   // which colour is which, for more than one series
                visible: (b.series || []).length > 1
                spacing: 34 * Theme.s
                Repeater {
                    model: b.series || []
                    Row {
                        required property var modelData
                        required property int index
                        spacing: 12 * Theme.s
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 26 * Theme.s; height: 8 * Theme.s; radius: 4 * Theme.s; color: root.chartColors[index] }
                        Text { text: modelData.name || ""; color: Theme.textDim; font.pixelSize: 24 * Theme.s; textFormat: Text.PlainText }
                    }
                }
            }
            Canvas {
                id: plot
                width: parent.width
                height: 520 * Theme.s
                renderStrategy: Canvas.Cooperative
                onWidthChanged: requestPaint()
                Component.onCompleted: requestPaint()
                onPaint: {
                    const c = getContext("2d"), s = Theme.s, b = chartBlock.b
                    c.reset()
                    const labels = b.labels || [], series = b.series || [], n = labels.length
                    if (n < 2 || !series.length) return
                    const left = 120 * s, right = 20 * s, top = 16 * s, bottom = 64 * s
                    const w = width - left - right, h = height - top - bottom
                    // Round steps for the lines across: 1, 2, 2.5 or 5 times a power of ten.
                    const raw = (b.high - b.low) / 4, power = Math.pow(10, Math.floor(Math.log10(raw)))
                    const stepY = [1, 2, 2.5, 5, 10].map(m => m * power).find(v => v >= raw * 0.999)
                    const low = Math.floor(b.low / stepY + 1e-9) * stepY, high = Math.ceil(b.high / stepY - 1e-9) * stepY
                    const lines = Math.round((high - low) / stepY), unit = b.unit ? " " + b.unit : ""
                    const yOf = v => top + h - (v - low) / (high - low) * h
                    c.font = Math.round(22 * s) + "px sans-serif"
                    c.textAlign = "right"; c.textBaseline = "middle"
                    for (let i = 0; i <= lines; ++i) {
                        const v = low + stepY * i, y = yOf(v)
                        c.strokeStyle = Math.abs(v) < stepY / 1000 || i === 0 ? "#4a4e58" : "#2a2d35"; c.lineWidth = 2 * s
                        c.beginPath(); c.moveTo(left, y); c.lineTo(left + w, y); c.stroke()
                        c.fillStyle = "#9a9ea8"; c.fillText(root.niceNumber(Math.round(v / stepY) * stepY) + (i === lines ? unit : ""), left - 16 * s, y)
                    }
                    // The labels under it, as many as fit.
                    const step = Math.max(1, Math.ceil(n / Math.max(1, Math.floor(w / (130 * s)))))
                    const bar = b.type === "bar"
                    const edge = 44 * s      // room for the first and last label of a line
                    const xOf = i => bar ? left + (i + 0.5) * w / n : left + edge + i * (w - 2 * edge) / (n - 1)
                    c.textAlign = "center"; c.textBaseline = "top"
                    for (let i = 0; i < n; i += step) { c.fillStyle = "#9a9ea8"; c.fillText(labels[i], xOf(i), top + h + 18 * s) }
                    if (bar) {
                        const group = w / n * 0.72, one = group / series.length
                        const zero = yOf(Math.max(low, Math.min(high, 0)))
                        series.forEach((sr, k) => {
                            c.fillStyle = root.chartColors[k]
                            sr.values.forEach((v, i) => {
                                if (v === null || v === undefined) return
                                const x = xOf(i) - group / 2 + k * one, y = yOf(v)
                                c.fillRect(x + one * 0.08, Math.min(y, zero), one * 0.84, Math.max(2 * s, Math.abs(zero - y)))
                            })
                        })
                    } else {
                        series.forEach((sr, k) => {
                            c.strokeStyle = root.chartColors[k]; c.lineWidth = 5 * s; c.lineJoin = "round"; c.lineCap = "round"
                            c.beginPath()
                            let drawing = false
                            sr.values.forEach((v, i) => {
                                if (v === null || v === undefined) { drawing = false; return }
                                if (drawing) c.lineTo(xOf(i), yOf(v)); else c.moveTo(xOf(i), yOf(v))
                                drawing = true
                            })
                            c.stroke()
                            if (n <= 24) {      // dots, when there's room
                                c.fillStyle = root.chartColors[k]
                                sr.values.forEach((v, i) => { if (v !== null && v !== undefined) { c.beginPath(); c.arc(xOf(i), yOf(v), 7 * s, 0, Math.PI * 2); c.fill() } })
                            }
                        })
                    }
                }
            }
            Text {
                visible: text.length > 0
                width: parent.width
                text: b.caption || ""
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
        }
    }

    // ---- A map ("reely": 11): OpenStreetMap's pictures, with pins ---------
    Component {
        id: map
        Column {
            id: mapBlock
            readonly property var b: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            topPadding: 46 * Theme.s
            spacing: 14 * Theme.s
            Rectangle {
                id: frame
                width: parent.width
                height: 620 * Theme.s
                radius: 18 * Theme.s
                color: "#aad3df"          // the sea, until the pictures come
                clip: true
                // Web Mercator: the world is tile × 2^zoom across.
                readonly property int zoom: mapBlock.b.zoom || 10
                readonly property real tile: 256 * 1.5 * Theme.s
                readonly property real world: tile * Math.pow(2, zoom)
                function px(lon) { return (lon + 180) / 360 * world }
                function py(lat) { const r = lat * Math.PI / 180; return (1 - Math.log(Math.tan(r) + 1 / Math.cos(r)) / Math.PI) / 2 * world }
                readonly property real cx: px(mapBlock.b.lon || 0)
                readonly property real cy: py(mapBlock.b.lat || 0)
                readonly property real ox: cx - width / 2   // where the frame starts on the world
                readonly property real oy: cy - height / 2
                readonly property var tiles: {
                    const out = [], n = Math.pow(2, zoom)
                    const x0 = Math.floor(ox / tile), x1 = Math.floor((ox + width) / tile)
                    const y0 = Math.max(0, Math.floor(oy / tile)), y1 = Math.min(n - 1, Math.floor((oy + height) / tile))
                    for (let ty = y0; ty <= y1; ++ty)
                        for (let tx = x0; tx <= x1; ++tx)
                            out.push({ x: tx * tile - ox, y: ty * tile - oy,
                                       url: (mapBlock.b.tiles || "https://tile.openstreetmap.org") + "/" + zoom + "/" + (((tx % n) + n) % n) + "/" + ty + ".png" })
                    return out
                }
                Repeater {
                    model: frame.tiles
                    Image {
                        required property var modelData
                        x: modelData.x; y: modelData.y
                        width: frame.tile; height: frame.tile
                        source: modelData.url
                        asynchronous: true
                        smooth: true
                    }
                }
                Repeater {
                    model: mapBlock.b.pins || []
                    Item {
                        required property var modelData
                        x: frame.px(modelData.lon) - frame.ox
                        y: frame.py(modelData.lat) - frame.oy
                        visible: x > -40 && x < frame.width + 40 && y > -40 && y < frame.height + 40
                        Rectangle {
                            anchors.centerIn: parent
                            width: 30 * Theme.s; height: width; radius: width / 2
                            color: Theme.accent
                            border { width: 5 * Theme.s; color: "white" }
                        }
                        Rectangle {
                            visible: !!modelData.label
                            x: 24 * Theme.s; y: -height / 2
                            width: pinName.implicitWidth + 24 * Theme.s; height: pinName.implicitHeight + 10 * Theme.s
                            radius: 10 * Theme.s
                            color: "#e6101218"
                            Text { id: pinName; anchors.centerIn: parent; text: modelData.label || ""; color: "white"; font.pixelSize: 22 * Theme.s; font.weight: Font.DemiBold; textFormat: Text.PlainText }
                        }
                    }
                }
                // OpenStreetMap asks to be named on every map of theirs.
                Rectangle {
                    anchors { right: parent.right; bottom: parent.bottom }
                    width: credit.implicitWidth + 24 * Theme.s; height: credit.implicitHeight + 10 * Theme.s
                    color: "#ccffffff"
                    Text { id: credit; anchors.centerIn: parent; text: qsTr("© OpenStreetMap contributors"); color: "#333"; font.pixelSize: 18 * Theme.s }
                }
            }
            Text {
                visible: text.length > 0
                width: parent.width
                text: mapBlock.b.caption || ""
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
        }
    }
}
