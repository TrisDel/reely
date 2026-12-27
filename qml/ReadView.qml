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
                                   : block.kind === "quote" ? quote : block.kind === "list" ? list : block.kind === "link" ? link : card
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
}
