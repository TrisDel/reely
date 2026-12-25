import QtQuick
import QtQuick.Controls
import Reely

// Updates, from the Update tile (it shows when there's something new): what
// the new reely brings and how many Debian updates come along; Update now
// installs all of it (reely restarts by itself at the end); a new kernel
// asks for a restart of the box.
FocusScope {
    id: root
    objectName: "update"

    // "overview" | "working" | "done" | "failed"
    readonly property string phase: Updater.state === "working" ? "working"
                                  : Updater.state === "failed" ? "failed"
                                  : Updater.state === "done" ? "done" : "overview"

    function leave() { if (root.StackView.view) root.StackView.view.pop() }
    function placeFocus() {
        if (phase === "overview") (Updater.any ? updateBtn : laterBtn).forceActiveFocus()
        else if (phase === "done") (Updater.reboot ? restartBtn : doneBtn).forceActiveFocus()
        else if (phase === "failed") retryBtn.forceActiveFocus()
        else working.forceActiveFocus()
    }
    function ago(secs) {
        if (!secs) return qsTr("not yet")
        const m = Math.round((Date.now() / 1000 - secs) / 60)
        return m < 2 ? qsTr("just now") : m < 90 ? qsTr("%1 minutes ago").arg(m)
             : m < 36 * 60 ? qsTr("%1 hours ago").arg(Math.round(m / 60)) : qsTr("%1 days ago").arg(Math.round(m / 1440))
    }
    onPhaseChanged: Qt.callLater(placeFocus)
    StackView.onActivated: placeFocus()

    Rectangle { anchors.fill: parent; color: Theme.background }

    // ------------------------------------------------------------ overview
    Item {
        anchors.fill: parent
        visible: root.phase === "overview"

        Column {
            id: overviewText
            x: 132 * Theme.s
            y: 120 * Theme.s
            width: 700 * Theme.s
            spacing: 28 * Theme.s

            AppIcon { kind: "update"; width: 144 * Theme.s; height: width }
            Text {
                width: parent.width
                text: Updater.available ? qsTr("reely %1 is available").arg(Updater.available)
                    : Updater.others > 0 ? qsTr("Updates are available")
                    : qsTr("reely is up to date")
                color: Theme.text
                font.pixelSize: 60 * Theme.s
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width
                text: {
                    const parts = []
                    parts.push(qsTr("This box has reely %1.").arg(Updater.current))
                    if (Updater.others > 0)
                        parts.push(Updater.others === 1 ? qsTr("This also installs 1 Debian update.")
                                                        : qsTr("This also installs %1 Debian updates.").arg(Updater.others))
                    if (Updater.any)
                        parts.push(qsTr("reely restarts by itself when it's done; it takes a few minutes."))
                    parts.push(qsTr("Last checked %1.").arg(root.ago(Updater.checked)))
                    return parts.join(" ")
                }
                color: Theme.textDim
                font.pixelSize: 29 * Theme.s
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Row {
                id: overviewButtons
                spacing: 24 * Theme.s
                topPadding: 12 * Theme.s
                Pill {
                    id: updateBtn
                    visible: Updater.any
                    primary: true
                    label: qsTr("Update now")
                    KeyNavigation.right: laterBtn
                    onClicked: Updater.install()
                }
                Pill {
                    id: laterBtn
                    label: Updater.any ? qsTr("Later") : qsTr("Back")
                    KeyNavigation.left: updateBtn.visible ? updateBtn : null
                    KeyNavigation.right: lookBtn
                    onClicked: root.leave()
                }
                Pill {
                    id: lookBtn
                    label: Updater.state === "checking" ? qsTr("Looking…") : qsTr("Look again")
                    KeyNavigation.left: laterBtn
                    onClicked: Updater.check()
                }
            }
        }

        // What's new.
        Rectangle {
            // Right of the text, or of the buttons where those are wider
            // (their text doesn't shrink as far on small screens).
            x: overviewText.x + Math.max(overviewText.width, overviewButtons.width) + 68 * Theme.s
            y: 118 * Theme.s
            width: parent.width - x - 132 * Theme.s
            height: parent.height - y - 120 * Theme.s
            radius: 28 * Theme.s
            color: Theme.surface
            visible: Updater.notes.length > 0 || Updater.others > 0
            clip: true
            Flickable {
                id: notesView
                anchors.fill: parent
                anchors.margins: 40 * Theme.s
                contentHeight: notesText.implicitHeight
                interactive: false
                Text {
                    id: notesText
                    width: notesView.width
                    text: (Updater.notes || "") + (Updater.others > 0
                          ? (Updater.notes ? "\n\n" : "") + qsTr("Debian updates: %1").arg(Updater.others) : "")
                    color: Theme.text
                    font.pixelSize: 25 * Theme.s
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                }
            }
        }
        // Up/Down scroll what's new.
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
                const step = 200 * Theme.s * (event.key === Qt.Key_Down ? 1 : -1)
                notesView.contentY = Math.max(0, Math.min(notesView.contentHeight - notesView.height, notesView.contentY + step))
                event.accepted = true
            }
        }
    }

    // ------------------------------------------------------------ working
    FocusScope {
        id: working
        anchors.fill: parent
        visible: root.phase === "working"

        Column {
            anchors.centerIn: parent
            spacing: 44 * Theme.s
            AppIcon { kind: "update"; width: 180 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Updating")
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
                        width: Math.max(height, parent.width * Updater.percent / 100); height: parent.height; radius: height / 2
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
                    }
                }
                Item {
                    width: parent.width; height: stepText.implicitHeight
                    Text {
                        id: stepText
                        text: Updater.step === "downloading" ? qsTr("Downloading…")
                            : Updater.step === "installing" ? qsTr("Installing…")
                            : qsTr("Checking for updates…")
                        color: Theme.textDim
                        font.pixelSize: 27 * Theme.s
                    }
                    Text {
                        anchors.right: parent.right
                        text: Updater.percent + "%"
                        color: Theme.textDim
                        font.pixelSize: 27 * Theme.s
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("reely restarts by itself when it's done. Keep the box on.")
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
        AppIcon { kind: "update"; width: 160 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Up to date: reely %1").arg(Updater.current)
            color: Theme.text
            font.pixelSize: 62 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: Updater.reboot ? qsTr("A new Linux kernel has been installed. Restart the box to start using it.")
                                 : qsTr("Everything is installed.")
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
            wrapMode: Text.WordWrap
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 24 * Theme.s
            Pill {
                id: restartBtn
                visible: Updater.reboot
                primary: true
                label: qsTr("Restart the box")
                KeyNavigation.right: doneBtn
                onClicked: Updater.restartBox()
            }
            Pill {
                id: doneBtn
                primary: !Updater.reboot
                label: Updater.reboot ? qsTr("Later") : qsTr("Done")
                KeyNavigation.left: restartBtn.visible ? restartBtn : null
                onClicked: root.leave()
            }
        }
    }

    // ------------------------------------------------------------ failed
    Column {
        anchors.centerIn: parent
        visible: root.phase === "failed"
        width: 1100 * Theme.s
        spacing: 34 * Theme.s
        AppIcon { kind: "update"; width: 160 * Theme.s; height: width; anchors.horizontalCenter: parent.horizontalCenter; opacity: 0.6 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("That didn't work")
            color: Theme.text
            font.pixelSize: 62 * Theme.s
            font.weight: Font.Bold
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: (Updater.message || qsTr("Updating failed.")) + "\n" + qsTr("reely keeps working the way it did.")
            color: Theme.textDim
            font.pixelSize: 30 * Theme.s
            lineHeight: 1.35
            wrapMode: Text.WordWrap
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 24 * Theme.s
            Pill {
                id: retryBtn
                primary: true
                label: qsTr("Try again")
                KeyNavigation.right: failBack
                onClicked: Updater.install()
            }
            Pill {
                id: failBack
                label: qsTr("Back")
                KeyNavigation.left: retryBtn
                onClicked: root.leave()
            }
        }
    }

    component Pill: Rectangle {
        id: btn
        property string label
        property bool primary: false
        signal clicked()
        height: 86 * Theme.s
        width: t.implicitWidth + 100 * Theme.s
        radius: 22 * Theme.s
        color: activeFocus ? Theme.text : primary ? Theme.accent : Theme.surface
        scale: activeFocus ? 1.05 : 1
        Behavior on scale { NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic } }
        Text {
            id: t
            anchors.centerIn: parent
            text: btn.label
            color: btn.activeFocus || btn.primary ? Theme.background : Theme.text
            font.pixelSize: 31 * Theme.s
            font.weight: Font.DemiBold
        }
        Keys.onPressed: event => {
            if (Theme.isSelect(event.key)) { btn.clicked(); event.accepted = true }
        }
    }
}
