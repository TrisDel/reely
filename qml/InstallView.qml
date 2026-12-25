import QtQuick
import QtQuick.Controls
import Reely

// Installing reely on the box, from its live USB stick: pick the disk, hold
// OK to confirm erasing it, follow the copying, then restart without the
// stick. The admin login (SSH) is set here too, or on the phone or laptop
// page (shown here with its sign-in, which only this screen knows), which
// can also add an SSH key and do all of this.
//
// The work is the stick's installer (Installer.install); leaving this page
// doesn't stop it, and coming back shows how far it is.
FocusScope {
    id: root
    objectName: "install"

    // "choose" | "admin" | "confirm" | "working" | "done" | "failed"
    property string phase: Installer.state === "working" ? "working"
                         : Installer.state === "done" ? "done"
                         : Installer.state === "failed" ? "failed" : "choose"
    property var chosen: null            // the disk being confirmed
    property bool holdHint: false        // a short OK on "confirm": say to hold it
    property string phoneUrl: ""
    property bool backFromAdmin: false   // back on "choose": focus where it was

    function leave() { if (root.StackView.view) root.StackView.view.pop() }
    function placeFocus() {
        if (phase === "choose") { (backFromAdmin ? adminRow : diskList).forceActiveFocus(); backFromAdmin = false }
        else if (phase === "admin") adminForm.open()
        else if (phase === "confirm") confirmArea.forceActiveFocus()
        else if (phase === "working") workingArea.forceActiveFocus()
        else if (phase === "done") restartBtn.forceActiveFocus()
        else retryBtn.forceActiveFocus()
    }
    function follow() {
        if (Installer.state === "working") phase = "working"
        else if (Installer.state === "done") phase = "done"
        else if (Installer.state === "failed") phase = "failed"
    }
    function describe(d) {
        if (!d) return ""
        return d.contents === "Windows" ? qsTr("Has Windows on it")
             : d.contents === "reely" ? qsTr("Has reely on it")
             : d.contents === "Linux" ? qsTr("Has Linux on it")
             : d.contents === "data" ? qsTr("Has data on it")
             : qsTr("Empty")
    }
    function title(d) { return d ? d.kind + " · " + d.sizeText : "" }

    onPhaseChanged: {
        holdHint = false
        if (phase === "choose" && !backFromAdmin) Installer.refreshDisks()
        Qt.callLater(placeFocus)
    }
    Component.onCompleted: {
        phoneUrl = Box.webUrl()
        follow()
        if (phase === "choose") Installer.refreshDisks()
    }
    StackView.onActivated: placeFocus()

    Connections {
        target: Installer
        function onChanged() { root.follow() }
    }
    // The address can come a little after the network.
    Timer {
        interval: 3000; repeat: true
        running: root.phoneUrl.length === 0 && root.visible
        onTriggered: root.phoneUrl = Box.webUrl()
    }

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ------------------------------------------------------------ choose
    Item {
        anchors.fill: parent
        visible: root.phase === "choose"

        Column {
            x: 132 * Theme.s
            y: 120 * Theme.s
            width: 700 * Theme.s
            spacing: 30 * Theme.s

            AppIcon { kind: "install"; width: 144 * Theme.s; height: width }
            Text {
                width: parent.width
                text: qsTr("Install reely on this box")
                color: Theme.text
                font.pixelSize: 62 * Theme.s
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                text: qsTr("reely is running from the USB stick. Installing copies it onto the box's own disk, with your sign-ins and settings, in a few minutes. After that the stick isn't needed.")
                color: Theme.textDim
                font.pixelSize: 30 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }

            // The phone or laptop page: its address and sign-in.
            Row {
                visible: root.phoneUrl.length > 0
                spacing: 30 * Theme.s
                topPadding: 14 * Theme.s
                Rectangle {
                    width: 200 * Theme.s; height: width; radius: 22 * Theme.s
                    color: "#f2f2f4"
                    QrCode {
                        anchors.fill: parent
                        anchors.margins: 18 * Theme.s
                        text: root.phoneUrl ? root.phoneUrl + "#install" : ""
                        color: Theme.background
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 470 * Theme.s
                    spacing: 8 * Theme.s
                    Text {
                        width: parent.width
                        text: qsTr("On your phone or laptop")
                        color: Theme.text
                        font.pixelSize: 27 * Theme.s
                        font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        text: root.phoneUrl.replace(/^http:\/\//, "").replace(/\/$/, "")
                        color: Theme.text
                        font.pixelSize: 25 * Theme.s
                    }
                    Text {
                        width: parent.width
                        text: qsTr("User %1 · password %2").arg("<b><font color=\"#f2f2f4\">" + Installer.webUser() + "</font></b>")
                                                         .arg("<b><font color=\"#f2f2f4\">" + Box.webPassword() + "</font></b>")
                        textFormat: Text.StyledText
                        color: Theme.textDim
                        font.pixelSize: 25 * Theme.s
                    }
                    Text {
                        width: parent.width
                        text: qsTr("There you can also add an SSH key to the admin login.")
                        color: Theme.textDim
                        font.pixelSize: 22 * Theme.s
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }

        Column {
            x: 900 * Theme.s
            y: 118 * Theme.s
            width: parent.width - x - 132 * Theme.s
            spacing: 18 * Theme.s

            Text {
                text: qsTr("INSTALL ON")
                color: Theme.textDim
                font.pixelSize: 23 * Theme.s
                font.weight: Font.DemiBold
                font.letterSpacing: 2.2 * Theme.s
                leftPadding: 6 * Theme.s
            }

            ListView {
                id: diskList
                width: parent.width
                height: contentHeight
                interactive: false
                keyNavigationEnabled: true
                spacing: 16 * Theme.s
                model: Installer.disks
                focus: true

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool focused: diskList.activeFocus && ListView.isCurrentItem
                    readonly property bool hasStuff: modelData.contents !== "empty"
                    width: diskList.width
                    height: 112 * Theme.s
                    radius: 24 * Theme.s
                    color: focused ? "#262932" : Theme.surface
                    border.width: focused ? 4 * Theme.s : 0
                    border.color: Theme.accent
                    Behavior on color { ColorAnimation { duration: Theme.fast } }
                    Column {
                        anchors { left: parent.left; leftMargin: 36 * Theme.s; right: parent.right; rightMargin: 36 * Theme.s
                                  verticalCenter: parent.verticalCenter }
                        spacing: 4 * Theme.s
                        Text {
                            width: parent.width
                            text: root.title(row.modelData)
                            color: Theme.text
                            font.pixelSize: 34 * Theme.s
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: (row.modelData.model ? row.modelData.model + " · " : "") + root.describe(row.modelData)
                            color: row.hasStuff ? "#f0b27a" : Theme.textDim
                            font.pixelSize: 24 * Theme.s
                            elide: Text.ElideRight
                        }
                    }
                }

                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Down && currentIndex >= count - 1) {
                        adminRow.forceActiveFocus()
                    } else if (Theme.isSelect(event.key) && currentIndex >= 0 && Installer.disks[currentIndex]) {
                        root.chosen = Installer.disks[currentIndex]
                        root.phase = "confirm"
                    } else if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                    } else return
                    event.accepted = true
                }
            }

            Text {
                width: parent.width
                visible: Installer.disks.length === 0
                topPadding: 10 * Theme.s
                text: Installer.disksLoading ? qsTr("Looking for the box's disks…")
                    : Installer.disksError ? Installer.disksError
                    : qsTr("There's no disk to install reely on. It needs one of at least 8 GB. (The USB stick itself isn't an option.)")
                color: Theme.textDim
                font.pixelSize: 28 * Theme.s
                lineHeight: 1.3
                wrapMode: Text.WordWrap
            }

            // The admin login: OK sets it up here (or the phone page does).
            Rectangle {
                id: adminRow
                width: parent.width
                height: Math.max(112 * Theme.s, adminColumn.implicitHeight + 44 * Theme.s)
                radius: 24 * Theme.s
                color: activeFocus ? "#262932" : "transparent"
                border.width: activeFocus ? 4 * Theme.s : 2 * Theme.s
                border.color: activeFocus ? Theme.accent : "#2c2f38"
                Behavior on color { ColorAnimation { duration: Theme.fast } }
                Column {
                    id: adminColumn
                    anchors { left: parent.left; leftMargin: 36 * Theme.s; right: adminAction.left; rightMargin: 24 * Theme.s
                              verticalCenter: parent.verticalCenter }
                    spacing: 4 * Theme.s
                    Text {
                        width: parent.width
                        text: Installer.adminName
                              ? qsTr("Admin login: %1").arg(Installer.adminName)
                              : qsTr("Admin login")
                        color: Theme.text
                        font.pixelSize: 34 * Theme.s
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: Installer.adminName
                              ? (Installer.adminHasKey ? qsTr("For SSH and sudo · with an SSH key") : qsTr("For SSH and sudo"))
                              : qsTr("Not set · optional, to log in to the box later (SSH)")
                        color: Theme.textDim
                        font.pixelSize: 24 * Theme.s
                        wrapMode: Text.WordWrap
                    }
                }
                Text {
                    id: adminAction
                    anchors { right: parent.right; rightMargin: 36 * Theme.s; verticalCenter: parent.verticalCenter }
                    text: Installer.adminName ? qsTr("Change ›") : qsTr("Set up ›")
                    color: adminRow.activeFocus ? Theme.text : Theme.textDim
                    font.pixelSize: 26 * Theme.s
                    font.weight: Font.DemiBold
                }
                Keys.onPressed: event => {
                    if (Theme.isSelect(event.key)) {
                        root.phase = "admin"
                    } else if (event.key === Qt.Key_Up) {
                        if (Installer.disks.length > 0) diskList.forceActiveFocus()
                    } else if (event.key === Qt.Key_Down || event.key === Qt.Key_Left || event.key === Qt.Key_Right) {
                    } else return
                    event.accepted = true
                }
            }
        }
    }

    // ------------------------------------------------------------ admin
    AdminLoginForm {
        id: adminForm
        anchors.fill: parent
        visible: root.phase === "admin"
        onFinished: {
            root.backFromAdmin = true
            root.phase = "choose"
        }
    }

    // ------------------------------------------------------------ confirm
    FocusScope {
        id: confirmArea
        anchors.fill: parent
        visible: root.phase === "confirm"

        Column {
            anchors.centerIn: parent
            width: 1160 * Theme.s
            spacing: 34 * Theme.s

            AppIcon { kind: "install"; width: 150 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Erase %1?").arg(root.title(root.chosen))
                color: Theme.text
                font.pixelSize: 64 * Theme.s
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: (root.chosen && root.chosen.contents === "Windows"
                       ? qsTr("Everything on it is deleted, Windows too.")
                       : root.chosen && root.chosen.contents !== "empty"
                         ? qsTr("Everything on it is deleted.")
                         : qsTr("It's empty."))
                      + " " + qsTr("reely is copied onto it with your sign-ins and settings from the stick.")
                color: Theme.textDim
                font.pixelSize: 30 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Rectangle {
                id: holdPill
                anchors.horizontalCenter: parent.horizontalCenter
                width: holdRow.implicitWidth + 80 * Theme.s
                height: 96 * Theme.s
                radius: height / 2
                color: "#3a1f1f"
                border.width: 3 * Theme.s
                border.color: confirmArea.activeFocus ? "#ff8a8a" : "transparent"
                Row {
                    id: holdRow
                    anchors.centerIn: parent
                    spacing: 22 * Theme.s
                    // fills once the hold registers, then installing starts
                    Item {
                        width: 46 * Theme.s; height: width
                        anchors.verticalCenter: parent.verticalCenter
                        Canvas {
                            id: ring
                            anchors.fill: parent
                            property real fill: 0
                            onFillChanged: requestPaint()
                            onPaint: {
                                const c = getContext("2d"), r = width / 2 - 4 * Theme.s
                                c.reset()
                                c.lineWidth = 6 * Theme.s
                                c.strokeStyle = "#5a2e2e"
                                c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
                                c.strokeStyle = "#ff8a8a"
                                c.lineCap = "round"
                                c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * fill); c.stroke()
                            }
                            NumberAnimation on fill {
                                id: fillAnim
                                running: false
                                from: 0; to: 1; duration: 350
                                onFinished: {
                                    if (root.chosen && Installer.install(root.chosen.path)) root.phase = "working"
                                    else { ring.fill = 0; root.phase = "failed" }
                                }
                            }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Hold OK to erase and install")
                        color: "#ffc4c4"
                        font.pixelSize: 32 * Theme.s
                        font.weight: Font.DemiBold
                    }
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: root.holdHint ? qsTr("Keep OK pressed for a moment: a short press doesn't erase anything.")
                                    : qsTr("Back: choose another disk")
                color: root.holdHint ? "#ffc4c4" : Theme.textDim
                font.pixelSize: 26 * Theme.s
            }
        }

        // A held OK arrives as Menu (RemoteInput); a short one as Enter.
        Keys.onPressed: event => {
            if (Theme.isMenu(event.key)) {
                if (!fillAnim.running) { ring.fill = 0; fillAnim.start() }
            } else if (Theme.isSelect(event.key)) {
                root.holdHint = true
            } else if (Theme.isBack(event.key)) {
                if (!fillAnim.running) root.phase = "choose"
            } else return
            event.accepted = true
        }
    }

    // ------------------------------------------------------------ working
    FocusScope {
        id: workingArea
        anchors.fill: parent
        visible: root.phase === "working"
        // Back leaves (the installing goes on; the Install tile shows it).
        Keys.onPressed: event => { event.accepted = !Theme.isBack(event.key) }

        Column {
            anchors.centerIn: parent
            spacing: 44 * Theme.s

            AppIcon { kind: "install"; width: 180 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Installing reely")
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
                        width: Math.max(height, parent.width * Installer.percent / 100); height: parent.height; radius: height / 2
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                    }
                }
                Item {
                    width: parent.width; height: stepText.implicitHeight
                    Text {
                        id: stepText
                        text: {
                            switch (Installer.step) {
                            case "waiting": return qsTr("Starting…")
                            case "preparing": return qsTr("Preparing the disk…")
                            case "copying": return qsTr("Copying reely and your settings…")
                            case "setting up": return qsTr("Setting up how the box starts…")
                            default: return qsTr("Working…")
                            }
                        }
                        color: Theme.textDim
                        font.pixelSize: 27 * Theme.s
                    }
                    Text {
                        anchors.right: parent.right
                        text: Installer.percent + "%"
                        color: Theme.textDim
                        font.pixelSize: 27 * Theme.s
                        font.features: { "tnum": 1 }
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Leave the stick in and the box on. This takes a few minutes.")
                color: Theme.textDim
                font.pixelSize: 27 * Theme.s
            }
        }
    }

    // ------------------------------------------------------------ done
    Column {
        anchors.centerIn: parent
        visible: root.phase === "done"
        width: 1100 * Theme.s
        spacing: 34 * Theme.s

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 120 * Theme.s; height: width; radius: width / 2
            color: "transparent"; border.width: 7 * Theme.s; border.color: Theme.accent
            Rectangle { x: parent.width * 0.25; y: parent.height * 0.52; width: parent.width * 0.22; height: 7 * Theme.s
                        radius: height / 2; color: Theme.accent; rotation: 45; transformOrigin: Item.Left }
            Rectangle { x: parent.width * 0.4; y: parent.height * 0.67; width: parent.width * 0.42; height: 7 * Theme.s
                        radius: height / 2; color: Theme.accent; rotation: -50; transformOrigin: Item.Left }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("reely is installed")
            color: Theme.text
            font.pixelSize: 66 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Take the USB stick out, then restart. The box starts into reely by itself from now on.")
            color: Theme.textDim
            font.pixelSize: 32 * Theme.s
            lineHeight: 1.35
            wrapMode: Text.WordWrap
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: Installer.adminName.length > 0
            text: qsTr("Admin login: ssh %1@%2.local").arg(Installer.adminName).arg(Installer.hostName())
            color: Theme.textDim
            font.pixelSize: 26 * Theme.s
        }
        SetupButton {
            id: restartBtn
            anchors.horizontalCenter: parent.horizontalCenter
            primary: true
            label: qsTr("Restart")
            onClicked: Installer.restart()
        }
    }

    // ------------------------------------------------------------ failed
    Column {
        anchors.centerIn: parent
        visible: root.phase === "failed"
        width: 1100 * Theme.s
        spacing: 36 * Theme.s
        AppIcon { kind: "install"; width: 160 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter; opacity: 0.6 }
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
            text: (Installer.message || qsTr("Installing failed.")) + "\n" + qsTr("The box still starts from the stick as before.")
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
                onClicked: { Installer.clear(); root.phase = "choose" }
            }
            SetupButton {
                id: failBack
                label: qsTr("Back")
                KeyNavigation.left: retryBtn
                onClicked: { Installer.clear(); root.leave() }
            }
        }
    }

    component SetupButton: Rectangle {
        id: btn
        property string label
        property bool primary: false
        signal clicked()
        height: 88 * Theme.s
        width: btnText.implicitWidth + 104 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? Theme.text : primary ? Theme.accent : Theme.surface
        scale: activeFocus ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        Behavior on color { ColorAnimation { duration: Theme.fast } }
        Text {
            id: btnText
            anchors.centerIn: parent
            text: btn.label
            color: btn.activeFocus || btn.primary ? Theme.background : Theme.text
            font.pixelSize: 32 * Theme.s
            font.weight: Font.DemiBold
        }
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { btn.clicked(); event.accepted = true }
        }
    }
}
