import QtQuick
import QtQuick.Controls
import Reely

// Setting Games up from the TV: choose the consoles, then the installer's
// progress, then how to add games from the phone (a QR code to the phone
// remote's Games page). The same page changes the consoles later ("Add or
// remove consoles"), shows the QR code again, and follows removing Games.
//
// The installing itself is the box's Games installer (Games.setUp); it
// carries on when this page is left, and the Games tile shows how far it is.
FocusScope {
    id: root
    objectName: "gamesSetup"

    // "choose" | "working" | "ready" | "failed"; a page opened for the QR
    // code only starts at "ready".
    property string phase: Games.setupState === "working" ? "working"
                         : Games.setupState === "failed" ? "failed" : "choose"
    property string failMessage: Games.setupState === "failed" ? Games.setupMessage : ""
    property string readyNote: ""
    // What the last request was, for the progress page's title.
    property string job: Games.available ? "change" : "install"

    signal openGames()
    signal finished(string message)       // Games removed: back home, with this note

    readonly property bool managing: Games.available
    property var picked: ({})             // console id -> ticked
    readonly property var pickedIds: Games.consoles.filter(c => picked[c.id]).map(c => c.id)
    readonly property bool changedPick: Games.consoles.some(c => !!picked[c.id] !== c.installed)
    readonly property bool canGo: managing ? changedPick : pickedIds.length > 0

    function resetPicks() {
        const p = {}
        for (const c of Games.consoles) p[c.id] = managing ? c.installed : c.suggested
        picked = p
    }
    function toggle(id) {
        const p = Object.assign({}, picked)
        p[id] = !p[id]
        picked = p
    }
    function go() {
        if (!canGo) return
        job = pickedIds.length === 0 ? "remove" : managing ? "change" : "install"
        if (Games.setUp(pickedIds)) phase = "working"
    }
    function leave() { if (root.StackView.view) root.StackView.view.pop() }
    function placeFocus() {
        if (phase === "choose") consoleList.forceActiveFocus()
        else if (phase === "working") workingBack.forceActiveFocus()
        else if (phase === "ready") openBtn.forceActiveFocus()
        else retryBtn.forceActiveFocus()
    }
    function settle() {
        // A finished run: show it, then forget it (the tile goes back to normal).
        // A run that finished while nobody watched is just forgotten.
        if (Games.setupState === "done" && phase !== "working") {
            Games.clearSetup()
        } else if (Games.setupState === "done") {
            if (Games.setupStep === "removed") {
                Games.clearSetup()
                root.finished(qsTr("Games removed. Your game files stay on the box."))
                return
            }
            readyNote = Games.setupMessage
            phase = "ready"
            Games.clearSetup()
        } else if (Games.setupState === "failed") {
            failMessage = Games.setupMessage
            phase = "failed"
            Games.clearSetup()
        } else if (Games.setupState === "working") {
            phase = "working"
        }
    }

    onPhaseChanged: {
        if (phase === "choose") resetPicks()
        if (phase === "ready") phoneUrl = Box.webUrl()
        Qt.callLater(placeFocus)
    }
    property string phoneUrl: ""

    Component.onCompleted: {
        resetPicks()
        if (phase === "ready") phoneUrl = Box.webUrl()
        settle()
    }
    StackView.onActivated: placeFocus()

    Connections {
        target: Games
        function onSetupChanged() { root.settle() }
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ------------------------------------------------------------ choose
    Item {
        anchors.fill: parent
        visible: root.phase === "choose"

        Column {
            id: intro
            x: 132 * Theme.s
            y: 138 * Theme.s
            width: 640 * Theme.s
            spacing: 32 * Theme.s

            AppIcon { kind: "games"; width: 144 * Theme.s; height: width }
            Text {
                width: parent.width
                text: root.managing ? qsTr("Add or remove consoles") : qsTr("Set up Games")
                color: Theme.text
                font.pixelSize: 64 * Theme.s
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                text: root.managing
                      ? qsTr("The consoles you tick are installed, and the others are removed. Your game files and saves are always kept.")
                      : qsTr("Play classic console games on your TV. Choose the consoles you want; you can change this later.")
                color: Theme.textDim
                font.pixelSize: 32 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                visible: !root.managing
                text: qsTr("Everything comes from Debian: RetroArch and one player per console. SNES and Mega Drive come from Debian's non-free section, which reely switches on for you.")
                color: Theme.textDim
                font.pixelSize: 25 * Theme.s
                lineHeight: 1.4
                wrapMode: Text.WordWrap
            }
        }

        Column {
            x: 880 * Theme.s
            y: 118 * Theme.s
            width: parent.width - x - 132 * Theme.s
            spacing: 18 * Theme.s

            Text {
                text: qsTr("CONSOLES")
                color: Theme.textDim
                font.pixelSize: 23 * Theme.s
                font.weight: Font.DemiBold
                font.letterSpacing: 2.2 * Theme.s
                leftPadding: 6 * Theme.s
            }

            ListView {
                id: consoleList
                width: parent.width
                height: contentHeight
                interactive: false
                keyNavigationEnabled: true
                spacing: 16 * Theme.s
                model: Games.consoles
                focus: true

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool focused: consoleList.activeFocus && ListView.isCurrentItem
                    readonly property bool ticked: !!root.picked[modelData.id]
                    width: consoleList.width
                    height: 104 * Theme.s
                    radius: 24 * Theme.s
                    color: focused ? "#262932" : Theme.surface
                    border.width: focused ? 4 * Theme.s : 0
                    border.color: Theme.accent
                    Behavior on color { ColorAnimation { duration: Theme.fast } }

                    // the tick box
                    Rectangle {
                        id: box
                        x: 34 * Theme.s
                        anchors.verticalCenter: parent.verticalCenter
                        width: 38 * Theme.s; height: width
                        radius: 9 * Theme.s
                        color: row.ticked ? Theme.accent : "transparent"
                        border.width: row.ticked ? 0 : 3 * Theme.s
                        border.color: "#6b6f7a"
                        Item {
                            anchors.fill: parent
                            visible: row.ticked
                            // a check mark from two strokes
                            Rectangle { x: parent.width * 0.2; y: parent.height * 0.5; width: parent.width * 0.3; height: 5 * Theme.s
                                        radius: height / 2; color: Theme.background; rotation: 45; transformOrigin: Item.Left }
                            Rectangle { x: parent.width * 0.38; y: parent.height * 0.71; width: parent.width * 0.52; height: 5 * Theme.s
                                        radius: height / 2; color: Theme.background; rotation: -50; transformOrigin: Item.Left }
                        }
                    }
                    Column {
                        anchors { left: box.right; leftMargin: 30 * Theme.s; right: tag.left; rightMargin: 20 * Theme.s
                                  verticalCenter: parent.verticalCenter }
                        spacing: 4 * Theme.s
                        Text {
                            width: parent.width
                            text: row.modelData.name
                            color: Theme.text
                            font.pixelSize: 34 * Theme.s
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: row.modelData.installed && root.managing && !row.ticked
                                  ? qsTr("Will be removed")
                                  : row.modelData.romCount > 0
                                    ? row.modelData.detail + " · " + Theme.count(row.modelData.romCount, qsTr("game"), qsTr("games"))
                                    : row.modelData.detail
                            color: row.modelData.installed && root.managing && !row.ticked ? "#f08a7a" : Theme.textDim
                            font.pixelSize: 24 * Theme.s
                            elide: Text.ElideRight
                        }
                    }
                    Rectangle {
                        id: tag
                        anchors { right: parent.right; rightMargin: 34 * Theme.s; verticalCenter: parent.verticalCenter }
                        visible: row.modelData.nonfree
                        width: visible ? tagText.implicitWidth + 28 * Theme.s : 0
                        height: 40 * Theme.s
                        radius: 12 * Theme.s
                        color: "transparent"
                        border.width: 2 * Theme.s
                        border.color: "#3a3d47"
                        Text { id: tagText; anchors.centerIn: parent; text: "non-free"; color: Theme.textDim; font.pixelSize: 21 * Theme.s }
                    }
                }

                Keys.onPressed: event => {
                    const c = Games.consoles[currentIndex]
                    if (Theme.isSelect(event.key) && c) root.toggle(c.id)
                    else if (event.key === Qt.Key_Down && currentIndex === count - 1) goBtn.forceActiveFocus()
                    else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {}
                    else return
                    event.accepted = true
                }
            }

            Row {
                topPadding: 26 * Theme.s
                spacing: 24 * Theme.s
                SetupButton {
                    id: goBtn
                    primary: true
                    dimmed: !root.canGo
                    label: root.pickedIds.length === 0 && root.managing ? qsTr("Uninstall Games")
                         : root.managing ? qsTr("Save changes")
                         : qsTr("Set up %1").arg(Theme.count(root.pickedIds.length, qsTr("console"), qsTr("consoles")))
                    KeyNavigation.right: laterBtn
                    Keys.onUpPressed: consoleList.forceActiveFocus()
                    onClicked: root.go()
                }
                SetupButton {
                    id: laterBtn
                    label: root.managing ? qsTr("Cancel") : qsTr("Not now")
                    KeyNavigation.left: goBtn
                    Keys.onUpPressed: consoleList.forceActiveFocus()
                    onClicked: root.leave()
                }
            }
        }
    }

    // ------------------------------------------------------------ working
    Column {
        anchors.centerIn: parent
        visible: root.phase === "working"
        spacing: 44 * Theme.s

        AppIcon { kind: "games"; width: 180 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.job === "remove" ? qsTr("Removing Games")
                : root.job === "change" ? qsTr("Changing consoles")
                : qsTr("Setting up Games")
            color: Theme.text
            font.pixelSize: 66 * Theme.s
            font.weight: Font.Bold
        }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 960 * Theme.s
            spacing: 18 * Theme.s
            Rectangle {
                width: parent.width; height: 18 * Theme.s; radius: height / 2
                color: Theme.surface
                Rectangle {
                    width: Math.max(height, parent.width * Games.setupPercent / 100); height: parent.height; radius: height / 2
                    color: Theme.accent
                    Behavior on width { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                }
            }
            Item {
                width: parent.width; height: stepText.implicitHeight
                Text {
                    id: stepText
                    text: {
                        switch (Games.setupStep) {
                        case "waiting": return qsTr("Starting…")
                        case "preparing": return qsTr("Getting the package lists from Debian…")
                        case "removing": return qsTr("Removing…")
                        case "downloading": return qsTr("Downloading from Debian…")
                        case "installing": return qsTr("Installing…")
                        default: return qsTr("Working…")
                        }
                    }
                    color: Theme.textDim
                    font.pixelSize: 27 * Theme.s
                }
                Text {
                    anchors.right: parent.right
                    text: Games.setupPercent + "%"
                    color: Theme.textDim
                    font.pixelSize: 27 * Theme.s
                    font.features: { "tnum": 1 }
                }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.job !== "remove"
            spacing: 54 * Theme.s
            topPadding: 6 * Theme.s
            Repeater {
                model: [qsTr("Debian sources"), qsTr("Downloading"), qsTr("Installing"), qsTr("Ready")]
                delegate: Row {
                    required property string modelData
                    required property int index
                    readonly property int current: ({ waiting: 0, preparing: 0, removing: 0, downloading: 1,
                                                      installing: 2, ready: 3 })[Games.setupStep] ?? 0
                    readonly property bool past: index < current
                    readonly property bool now: index === current
                    spacing: 14 * Theme.s
                    Item {
                        width: 30 * Theme.s; height: 30 * Theme.s
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle {
                            anchors.centerIn: parent
                            visible: !parent.parent.past
                            width: 18 * Theme.s; height: width; radius: width / 2
                            color: parent.parent.now ? Theme.accent : "transparent"
                            border.width: parent.parent.now ? 0 : 3 * Theme.s
                            border.color: "#5b5f6a"
                        }
                        Item {
                            anchors.fill: parent
                            visible: parent.parent.past
                            Rectangle { x: parent.width * 0.12; y: parent.height * 0.5; width: parent.width * 0.32; height: 4 * Theme.s
                                        radius: height / 2; color: Theme.accent; rotation: 45; transformOrigin: Item.Left }
                            Rectangle { x: parent.width * 0.33; y: parent.height * 0.73; width: parent.width * 0.62; height: 4 * Theme.s
                                        radius: height / 2; color: Theme.accent; rotation: -50; transformOrigin: Item.Left }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.modelData
                        color: parent.past || parent.now ? Theme.text : Theme.textDim
                        font.pixelSize: 27 * Theme.s
                        font.weight: parent.now ? Font.DemiBold : Font.Normal
                    }
                }
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("You can go back and watch something in the meantime. The Games tile shows the progress.")
            color: Theme.textDim
            font.pixelSize: 27 * Theme.s
        }
        SetupButton {
            id: workingBack
            anchors.horizontalCenter: parent.horizontalCenter
            label: qsTr("Back to home")
            onClicked: root.leave()
        }
    }

    // ------------------------------------------------------------ ready
    Item {
        anchors.fill: parent
        visible: root.phase === "ready"

        Column {
            anchors { left: parent.left; leftMargin: 180 * Theme.s; verticalCenter: parent.verticalCenter }
            width: 840 * Theme.s
            spacing: 34 * Theme.s

            Row {
                spacing: 20 * Theme.s
                Rectangle {
                    width: 44 * Theme.s; height: width; radius: width / 2
                    color: "transparent"; border.width: 4 * Theme.s; border.color: Theme.accent
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle { x: parent.width * 0.24; y: parent.height * 0.5; width: parent.width * 0.24; height: 4 * Theme.s
                                radius: height / 2; color: Theme.accent; rotation: 45; transformOrigin: Item.Left }
                    Rectangle { x: parent.width * 0.4; y: parent.height * 0.67; width: parent.width * 0.42; height: 4 * Theme.s
                                radius: height / 2; color: Theme.accent; rotation: -50; transformOrigin: Item.Left }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Games is ready")
                    color: Theme.accent
                    font.pixelSize: 30 * Theme.s
                    font.weight: Font.DemiBold
                }
            }
            Text {
                width: parent.width
                text: qsTr("Add your games\nfrom your phone")
                color: Theme.text
                font.pixelSize: 76 * Theme.s
                font.weight: Font.Bold
                lineHeight: 1.08
            }
            Text {
                width: parent.width
                text: root.phoneUrl
                      ? qsTr("Scan the code with your phone's camera. It opens the remote, where you can pick game files to send to the TV.")
                      : qsTr("Open reely's page on your phone and go to Settings › Games to send game files to the TV.")
                color: Theme.textDim
                font.pixelSize: 32 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Flow {
                width: parent.width
                spacing: 14 * Theme.s
                Repeater {
                    model: Games.consoles.filter(c => c.installed)
                    delegate: Rectangle {
                        required property var modelData
                        width: chip.implicitWidth + 40 * Theme.s; height: 52 * Theme.s; radius: 14 * Theme.s
                        color: Theme.surface
                        Text { id: chip; anchors.centerIn: parent; text: parent.modelData.name; color: Theme.text; font.pixelSize: 24 * Theme.s }
                    }
                }
            }
            Text {
                width: parent.width
                visible: root.readyNote.length > 0
                text: root.readyNote
                color: Theme.textDim
                font.pixelSize: 24 * Theme.s
                wrapMode: Text.WordWrap
            }
            Row {
                topPadding: 20 * Theme.s
                spacing: 24 * Theme.s
                SetupButton {
                    id: openBtn
                    primary: true
                    label: qsTr("Open Games")
                    KeyNavigation.right: doneBtn
                    onClicked: root.openGames()
                }
                SetupButton {
                    id: doneBtn
                    label: qsTr("Done")
                    KeyNavigation.left: openBtn
                    onClicked: root.leave()
                }
            }
        }

        Column {
            visible: root.phoneUrl.length > 0
            anchors { right: parent.right; rightMargin: 200 * Theme.s; verticalCenter: parent.verticalCenter }
            spacing: 24 * Theme.s
            Rectangle {
                width: 420 * Theme.s; height: width; radius: 34 * Theme.s
                color: "#f2f2f4"
                QrCode {
                    anchors.fill: parent
                    anchors.margins: 34 * Theme.s
                    text: root.phoneUrl ? root.phoneUrl + "#games" : ""
                    color: Theme.background
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("or go to %1").arg("<b><font color=\"#f2f2f4\">" + root.phoneUrl.replace(/^http:\/\//, "").replace(/\/$/, "") + "</font></b>")
                textFormat: Text.StyledText
                color: Theme.textDim
                font.pixelSize: 26 * Theme.s
            }
        }
    }

    // ------------------------------------------------------------ failed
    Column {
        anchors.centerIn: parent
        visible: root.phase === "failed"
        width: 1100 * Theme.s
        spacing: 36 * Theme.s
        AppIcon { kind: "games"; width: 160 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter; opacity: 0.6 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("That didn't work")
            color: Theme.text
            font.pixelSize: 64 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.failMessage || qsTr("Setting up Games failed.")
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
            lineHeight: 1.35
            wrapMode: Text.WordWrap
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 24 * Theme.s
            topPadding: 10 * Theme.s
            SetupButton {
                id: retryBtn
                primary: true
                label: qsTr("Try again")
                KeyNavigation.right: failBack
                onClicked: root.phase = "choose"
            }
            SetupButton {
                id: failBack
                label: qsTr("Back")
                KeyNavigation.left: retryBtn
                onClicked: root.leave()
            }
        }
    }

    // A wide pill: solid yellow when it's the main one; focus turns it white,
    // like the buttons on the detail pages.
    component SetupButton: Rectangle {
        id: btn
        property string label
        property bool primary: false
        property bool dimmed: false
        signal clicked()
        height: 88 * Theme.s
        width: btnText.implicitWidth + 104 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? Theme.text : primary && !dimmed ? Theme.accent : Theme.surface
        opacity: dimmed && !activeFocus ? 0.55 : 1
        scale: activeFocus ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Text {
            id: btnText
            anchors.centerIn: parent
            text: btn.label
            color: btn.activeFocus || (btn.primary && !btn.dimmed) ? Theme.background : Theme.text
            font.pixelSize: 32 * Theme.s
            font.weight: Font.DemiBold
        }
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { if (!btn.dimmed) btn.clicked(); event.accepted = true }
        }
    }
}
