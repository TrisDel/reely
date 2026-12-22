import QtQuick
import QtQuick.Controls
import Reely

// The page for one movie or series, Apple TV style:
//
//   logo (or title), facts line, quality badges, summary
//   [ ▶ Resume S2:E3 ]  [ ↺ ]  [ ✓ ]  [ ♥ ]
//   Season 1   Season 2   Season 3            (series)
//   [ep] [ep] [ep] [ep] ...                    (series)
//   Cast & Crew   (o) (o) (o) (o)
//   More Like This [poster] [poster] ...
//
// Up/Down moves between these sections; the page slides so the focused
// one sits in view, Apple TV style.
FocusScope {
    id: root

    property string itemId
    property var preview: ({})          // what we already know, shown while loading
    property ItemDetails details: null  // owned by this page

    signal playItem(var item, bool fromStart)
    signal actionsRequested(var item, string context)
    signal openItem(var item)          // a person, or a similar title

    readonly property var item: details && !details.loading ? details.item : preview
    readonly property bool isSeries: item && item.type === "Series"
    readonly property var nextUp: details ? details.nextUp : ({})
    // ---- Sections and moving between them ---------------------------------
    // Which section has focus, by `focus` (within this page) rather than
    // `activeFocus`, so the page stays put while a menu is open on top.
    readonly property Item current: episodes.focus ? episodes : seasons.focus ? seasons
                                  : castRow.focus ? castRow : similarRow.focus ? similarRow : buttons
    function sections() {
        const list = [buttons]
        if (isSeries && seasons.count > 0) list.push(seasons)
        if (isSeries && episodes.count > 0) list.push(episodes)
        if (castRow.visible) list.push(castRow)
        if (similarRow.visible) list.push(similarRow)
        return list
    }
    function move(step) {
        const list = sections()
        const i = list.indexOf(current) + step
        if (i < 0 || i >= list.length) return false
        if (current === seasons) seasons.applyPick()
        list[i].forceActiveFocus()
        return true
    }
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Down && move(1)) event.accepted = true
        else if (event.key === Qt.Key_Up && move(-1)) event.accepted = true
    }

    StackView.onActivated: current.forceActiveFocus()

    // ---- What the buttons do --------------------------------------------

    // The episode the big button plays: next up, else the selected one in the row.
    function seriesTarget() {
        if (nextUp && nextUp.itemId) return nextUp
        if (details && details.episodes.count > 0) return details.episodes.get(details.nextUpEpisodeIndex)
        return null
    }

    function buildButtons() {
        const b = []
        const it = root.item
        if (!it || !it.itemId) return b
        if (isSeries) {
            const ep = seriesTarget()
            if (ep) {
                const tag = "S" + ep.parentIndexNumber + ":E" + ep.indexNumber
                b.push({ icon: "▶", primary: true,
                         label: (ep.resumeSeconds > 5 ? qsTr("Resume %1") : qsTr("Play %1")).arg(tag),
                         run: () => root.playItem(ep, false) })
                if (ep.resumeSeconds > 5)
                    b.push({ icon: "↺", label: "", run: () => root.playItem(ep, true) })
            }
        } else if (it.resumeSeconds > 5) {
            b.push({ icon: "▶", primary: true, label: qsTr("Resume %1").arg(Theme.fmtTime(it.resumeSeconds)),
                     run: () => root.playItem(it, false) })
            b.push({ icon: "↺", label: qsTr("From Beginning"), run: () => root.playItem(it, true) })
        } else {
            b.push({ icon: "▶", primary: true, label: qsTr("Play"), run: () => root.playItem(it, true) })
        }
        b.push({ icon: "✓", label: "", active: it.played,
                 run: () => Library.setPlayed(it.itemId, !it.played) })
        if (Library.canFavorite)   // Plex has no favorites
            b.push({ icon: it.favorite ? "♥" : "♡", label: "", active: it.favorite,
                     run: () => Library.setFavorite(it.itemId, !it.favorite) })
        return b
    }

    property var buttonModel: []
    function refreshButtons() {
        const keep = buttons.currentIndex
        buttonModel = buildButtons()
        buttons.currentIndex = Math.max(0, Math.min(keep, buttonModel.length - 1))
    }
    onItemChanged: refreshButtons()
    onNextUpChanged: refreshButtons()
    Connections {
        target: root.details
        function onEpisodesLoaded() {
            root.refreshButtons()
            if (!episodes.activeFocus) {
                episodes.currentIndex = root.details.nextUpEpisodeIndex
                episodes.positionViewAtIndex(episodes.currentIndex, ListView.Beginning)
            }
        }
    }

    // ---- Facts line: 2021 · TV-MA · 2h 35m · ★ 8.1 · Drama, Sci-Fi ---------
    function facts() {
        const it = root.item
        if (!it) return ""
        const parts = []
        if (it.productionYear > 0) parts.push(it.productionYear)
        if (it.officialRating) parts.push(it.officialRating)
        if (!isSeries && it.runtimeSeconds > 0) {
            parts.push(Theme.fmtDuration(it.runtimeSeconds))
        }
        if (it.communityRating > 0) parts.push("★ " + it.communityRating.toFixed(1))
        if (it.genres && it.genres.length > 0) parts.push(it.genres.slice(0, 3).join(", "))
        return parts.join("   ·   ")
    }

    // ---- Layout ----------------------------------------------------------

    Backdrop {
        anchors.fill: parent
        source: root.item ? (root.item.backdropUrl || "") : ""
    }

    Item {
        id: content
        width: parent.width
        height: parent.height
        // Slide so the focused section sits in view: seasons + episodes
        // together, rows near the middle.
        y: root.current === buttons ? 0
         : root.current === seasons || root.current === episodes ? -(seasons.y - 530 * Theme.s)
         : -(root.current.y - 420 * Theme.s)
        Behavior on y { NumberAnimation { duration: Theme.normal + 80; easing.type: Easing.OutCubic } }

        Column {
            id: hero
            x: Theme.margin
            y: 100 * Theme.s
            width: 1000 * Theme.s
            spacing: 22 * Theme.s
            opacity: root.current === buttons ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }

            // Title logo when the library has one, otherwise the name.
            Item {
                width: parent.width
                height: 170 * Theme.s
                Image {
                    id: logo
                    anchors { left: parent.left; bottom: parent.bottom }
                    width: Math.min(parent.width * 0.7, implicitWidth)
                    height: parent.height
                    source: root.item ? (root.item.logoUrl || "") : ""
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    verticalAlignment: Image.AlignBottom
                    asynchronous: true
                    sourceSize.height: 240
                }
                Text {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                    visible: logo.status !== Image.Ready
                    text: root.item ? (root.item.name || "") : ""
                    color: Theme.text
                    font.pixelSize: 76 * Theme.s
                    font.weight: Font.Bold
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }

            Text {
                text: root.facts()
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
            }

            Row {
                spacing: 12 * Theme.s
                visible: badgeRepeater.count > 0
                Repeater {
                    id: badgeRepeater
                    model: root.item && root.item.badges ? root.item.badges : []
                    Rectangle {
                        required property string modelData
                        height: 38 * Theme.s
                        width: badgeText.implicitWidth + 24 * Theme.s
                        radius: 6 * Theme.s
                        color: "transparent"
                        border.color: "#80ffffff"
                        border.width: 2 * Theme.s
                        Text {
                            id: badgeText
                            anchors.centerIn: parent
                            text: parent.modelData
                            color: Theme.text
                            font.pixelSize: 20 * Theme.s
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }

            Text {
                width: parent.width
                text: root.item ? (root.item.overview || "") : ""
                color: Theme.text
                opacity: 0.88
                font.pixelSize: 26 * Theme.s
                lineHeight: 1.15
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                elide: Text.ElideRight
            }

            Text {
                visible: !root.isSeries && root.item && root.item.runtimeSeconds > 0
                text: root.item ? Theme.endsAt(root.item.runtimeSeconds - (root.item.resumeSeconds || 0)) : ""
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
        }

        // Buttons
        ListView {
            id: buttons
            x: Theme.margin - 6 * Theme.s
            y: 690 * Theme.s
            width: parent.width - x
            height: 90 * Theme.s
            orientation: ListView.Horizontal
            spacing: 22 * Theme.s
            focus: true
            interactive: false
            keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
            model: root.buttonModel
            delegate: Item {
                required property var modelData
                required property int index
                width: b.width
                height: buttons.height
                DetailButton {
                    id: b
                    anchors.verticalCenter: parent.verticalCenter
                    icon: modelData.icon
                    label: modelData.label
                    primary: modelData.primary === true
                    active: modelData.active === true
                    focused: buttons.activeFocus && index === buttons.currentIndex
                }
            }
            Keys.onPressed: event => {
                const b = root.buttonModel[currentIndex]
                if (Theme.isSelect(event.key) && b) b.run()
                else if (Theme.isMenu(event.key)) root.actionsRequested(root.item, "details")
                else if (Theme.isPlayPause(event.key) && root.buttonModel.length > 0) root.buttonModel[0].run()
                else return
                event.accepted = true
            }
        }

        // Seasons (series only)
        ListView {
            id: seasons
            visible: root.isSeries
            x: Theme.margin - 18 * Theme.s
            y: 830 * Theme.s
            width: parent.width - x
            height: 64 * Theme.s
            orientation: ListView.Horizontal
            spacing: 12 * Theme.s
            interactive: false
            keyNavigationEnabled: true   // interactive:false would also turn off arrow keys
            model: root.details ? root.details.seasons : null
            delegate: Rectangle {
                required property string name
                required property int index
                readonly property bool selected: root.details && index === root.details.seasonIndex
                readonly property bool focused: seasons.activeFocus && ListView.isCurrentItem
                width: seasonLabel.implicitWidth + 36 * Theme.s
                height: seasons.height
                radius: height / 2
                color: focused ? Theme.text : "transparent"
                Text {
                    id: seasonLabel
                    anchors.centerIn: parent
                    text: name
                    color: focused ? Theme.background : selected ? Theme.text : Theme.textDim
                    font.pixelSize: 28 * Theme.s
                    font.weight: selected ? Font.Bold : Font.Normal
                }
            }
            // Moving across seasons shows their episodes (after a short pause,
            // so skimming past several seasons doesn't fire a request for each).
            onCurrentIndexChanged: if (activeFocus) seasonPick.restart()
            Timer { id: seasonPick; interval: 250; onTriggered: root.details.selectSeason(seasons.currentIndex) }
            onActiveFocusChanged: if (activeFocus && root.details) currentIndex = Math.max(0, root.details.seasonIndex)
            // Leaving the tabs right after moving: show that season now.
            function applyPick() {
                if (seasonPick.running) { seasonPick.stop(); root.details.selectSeason(currentIndex) }
            }

            Keys.onPressed: event => {
                if (Theme.isSelect(event.key) && episodes.count > 0) {
                    applyPick()
                    root.details.selectSeason(currentIndex)
                    episodes.forceActiveFocus()
                    event.accepted = true
                }
            }
        }

        // Episodes of the selected season (series only)
        ListView {
            id: episodes
            visible: root.isSeries
            y: 920 * Theme.s
            width: parent.width
            height: Theme.landscapeHeight + 90 * Theme.s
            orientation: ListView.Horizontal
            spacing: 32 * Theme.s
            cacheBuffer: 1600 * Theme.s
            highlightRangeMode: ListView.StrictlyEnforceRange
            preferredHighlightBegin: Theme.margin
            preferredHighlightEnd: Theme.margin + Theme.landscapeWidth
            highlightMoveDuration: Theme.normal
            highlightMoveVelocity: -1
            boundsBehavior: Flickable.StopAtBounds
            model: root.details ? root.details.episodes : null

            delegate: PosterCard {
                landscape: true
                focused: episodes.activeFocus && ListView.isCurrentItem
                alwaysShowCaption: true
                imageUrl: model.thumbUrl
                title: model.title
                caption: (model.indexNumber >= 0 ? model.indexNumber + ". " : "") + model.title
                progress: model.progress
                played: model.played
            }

            Keys.onPressed: event => {
                const ep = root.details.episodes.get(currentIndex)
                if (Theme.isSelect(event.key) || Theme.isPlayPause(event.key)) root.playItem(ep, false)
                else if (Theme.isMenu(event.key)) root.actionsRequested(ep, "details")
                else return
                event.accepted = true
            }
        }

        // The focused episode's summary.
        Column {
            visible: root.current === episodes
            x: Theme.margin
            y: episodes.y + episodes.height + 10 * Theme.s
            width: 1100 * Theme.s
            spacing: 8 * Theme.s
            readonly property var ep: root.details && episodes.count > 0 ? root.details.episodes.get(episodes.currentIndex) : null
            Text {
                text: parent.ep ? [Theme.fmtDuration(parent.ep.runtimeSeconds),
                                   parent.ep.played ? qsTr("Watched") : ""].filter(s => s).join("   ·   ") : ""
                color: Theme.textDim
                font.pixelSize: 22 * Theme.s
            }
            Text {
                width: parent.width
                text: parent.ep ? (parent.ep.overview || "") : ""
                color: Theme.text
                opacity: 0.85
                font.pixelSize: 24 * Theme.s
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }

        // Cast & Crew
        PeopleRow {
            id: castRow
            visible: root.details !== null && root.details.people.count > 0
            width: parent.width
            y: root.isSeries ? episodes.y + episodes.height + 200 * Theme.s
                             : buttons.y + buttons.height + 90 * Theme.s
            items: root.details ? root.details.people : null
            onPersonActivated: person => root.openItem(person)
        }

        // More Like This
        MediaRow {
            id: similarRow
            visible: root.details !== null && root.details.similar.count > 0
            width: parent.width
            y: castRow.visible ? castRow.y + castRow.height + 30 * Theme.s : castRow.y
            title: qsTr("More Like This")
            items: root.details ? root.details.similar : null
            onItemActivated: item => root.openItem(item)
            onItemPlay: item => root.openItem(item)
            onItemMenu: item => root.actionsRequested(item, "")
        }
    }
}
