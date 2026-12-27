import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// tray-like controls of the connected core
Page {
    id: page
    implicitWidth: 320
    background: Rectangle { color: Theme.grouped }

    header: PageHeader {
        title: qsTr("Core")
        background: Rectangle { color: Theme.grouped }
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 20

            // the core's web interface in the phone's browser
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Button {
                    text: qsTr("Web UI")
                    enabled: !WebUi.checking
                    onClicked: WebUi.open()
                }
                BusyIndicator {
                    visible: WebUi.checking
                    running: visible
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                }
                Label {
                    text: WebUi.checking ? qsTr("Checking whether it can be reached...") : qsTr("Opens in the browser")
                    opacity: 0.7
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            GroupBox {
                title: qsTr("Networks")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                ColumnLayout {
                    anchors.fill: parent
                    SwitchRow {
                        text: qsTr("ed3k") + (Status.ed3kRunning ? "  ·  " + qsTr("%1 contacts").arg(Status.ed3kContacts)
                                              : Status.ed3kStarting ? "  ·  " + qsTr("starting") : "")
                        enabled: Status.ed3kAvailable
                        checked: Status.ed3kRunning || Status.ed3kStarting
                        onToggled: Status.connectEd3k(checked)
                    }
                    SwitchRow {
                        text: qsTr("eD2K") + (Status.ed2kConnected ? "  ·  " + Status.serverName + (Status.ed2kLowId ? " (" + qsTr("LowID") + ")" : "")
                                              : Status.ed2kConnecting ? "  ·  " + qsTr("connecting") : "")
                        // the server picks its name: never markup (every style's contentItem is a Text)
                        Component.onCompleted: contentItem.textFormat = Text.PlainText
                        checked: Status.ed2kConnected || Status.ed2kConnecting
                        onToggled: Status.connectEd2k(checked)
                    }
                    SwitchRow {
                        text: qsTr("Kad") + (Status.kadRunning && Status.kadFirewalled ? "  ·  " + qsTr("firewalled") : "")
                        checked: Status.kadRunning
                        onToggled: Status.connectKad(checked)
                    }
                    Label {
                        visible: Status.ed3kAvailable
                        text: qsTr("ed3k credits: %1").arg(Status.creditText)
                        opacity: 0.8
                        font.pixelSize: 13
                    }
                    RowLayout {
                        Button { text: qsTr("Connect All"); onClicked: Status.connectAll(true) }
                        Button { text: qsTr("Disconnect All"); onClicked: Status.connectAll(false) }
                    }
                    RowLayout {
                        Button {
                            text: qsTr("Test Ports...")
                            enabled: Status.portTesting === 0
                            onClicked: portMenu.open()
                            Menu {
                                id: portMenu
                                MenuItem { text: qsTr("eD2K"); onTriggered: Status.testPorts(Status.PortEd2k) }
                                MenuItem { text: qsTr("ed3k"); enabled: Status.ed3kRunning; onTriggered: Status.testPorts(Status.PortEd3k) }
                                MenuItem { text: qsTr("BitTorrent"); onTriggered: Status.testPorts(Status.PortBitTorrent) }
                            }
                        }
                        BusyIndicator {
                            visible: Status.portTesting !== 0
                            running: visible
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                        }
                        Label {
                            visible: Status.portTesting !== 0
                            text: qsTr("Testing, up to 20 s...")
                            opacity: 0.7
                        }
                    }
                }
            }

            GroupBox {
                // turtle on: the sliders show and set the turtle pair, the stored one waits
                title: Status.altSpeed ? qsTr("Speed Limits (Turtle Mode)") : qsTr("Speed Limits")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                GridLayout {
                    anchors.fill: parent
                    columns: 3
                    Label { text: qsTr("Upload") }
                    Slider {
                        id: upSlider
                        from: 1
                        to: Math.max(Status.capUpKb, page.editUpKb, 1)
                        stepSize: 1
                        value: page.editUpKb > 0 ? page.editUpKb : to
                        Layout.fillWidth: true
                        onPressedChanged: if (!pressed) page.commitLimits()
                    }
                    Label { text: page.editUpKb > 0 || upSlider.pressed ? qsTr("%1 KiB/s").arg(Math.round(upSlider.value)) : qsTr("unlimited"); Layout.preferredWidth: 90 }
                    Label { text: qsTr("Download") }
                    Slider {
                        id: downSlider
                        from: 1
                        to: Math.max(Status.capDownKb, page.editDownKb, 1)
                        stepSize: 1
                        value: page.editDownKb > 0 ? page.editDownKb : to
                        Layout.fillWidth: true
                        onPressedChanged: if (!pressed) page.commitLimits()
                    }
                    Label { text: page.editDownKb > 0 || downSlider.pressed ? qsTr("%1 KiB/s").arg(Math.round(downSlider.value)) : qsTr("unlimited"); Layout.preferredWidth: 90 }
                    Button {
                        text: qsTr("Unlimited")
                        Layout.columnSpan: 3
                        onClicked: Status.altSpeed ? Status.setAltLimits(0, 0) : Status.setLimits(0, 0)
                    }
                    // alternative speed: the turtle limits replace the ones above (and schedules)
                    SwitchRow {
                        id: turtle
                        text: qsTr("Turtle mode")
                        checked: Status.altSpeed
                        Layout.columnSpan: 2
                        onToggled: Status.setAltSpeed(checked)
                    }
                    ToolButton {
                        text: qsTr("Limits...")
                        onClicked: turtleDialog.open()
                    }
                    Label {
                        Layout.columnSpan: 3
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        text: Status.altSpeed
                              ? qsTr("Normal limits when off: upload %1, download %2")
                                    .arg(page.kbText(Status.maxUpKb)).arg(page.kbText(Status.maxDownKb))
                              : qsTr("Turtle limits when on: upload %1, download %2")
                                    .arg(page.kbText(Status.altUpKb)).arg(page.kbText(Status.altDownKb))
                    }
                    // a schedule or the UL:DL ratio rule can make the core apply other values
                    Label {
                        Layout.columnSpan: 3
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        visible: Status.inForceUpKb >= 0
                                 && (Status.inForceUpKb !== page.editUpKb || Status.inForceDownKb !== page.editDownKb)
                        text: qsTr("In force now: upload %1, download %2")
                                  .arg(page.kbText(Status.inForceUpKb)).arg(page.kbText(Status.inForceDownKb))
                    }
                }
            }

            GroupBox {
                title: qsTr("Playback")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                ColumnLayout {
                    anchors.fill: parent
                    SwitchRow {
                        text: qsTr("Seeking in downloads")
                        checked: Status.downloadSeeking
                        onToggled: Status.setDownloadSeeking(checked)
                    }
                    Label {
                        text: qsTr("Playing an unfinished download fetches the part you watch first.")
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }
                }
            }

            GroupBox {
                title: qsTr("Session")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                GridLayout {
                    anchors.fill: parent
                    columns: 2
                    Label { text: qsTr("Downloaded") }
                    Label { text: Fmt.size(Status.sessionDown) }
                    Label { text: qsTr("Uploaded") }
                    Label { text: Fmt.size(Status.sessionUp) }
                    Label { id: freeTitle; text: qsTr("Free space") }
                    Label {
                        text: Status.freeSpace >= 0 ? Fmt.size(Status.freeSpace) : qsTr("n/a")
                        // the style's text colour (Material ignores palette.text)
                        color: Status.freeSpace >= 0 && Status.freeSpace < 2 * 1073741824 ? Theme.error : freeTitle.color
                        ToolTip.visible: freeHover.hovered && Status.freeSpacePath.length > 0
                        ToolTip.text: Status.freeSpacePath
                        HoverHandler { id: freeHover }
                    }
                    Label { text: qsTr("Core running for") }
                    Label { text: Fmt.duration(Status.uptime) }
                    Label { text: qsTr("Core version") }
                    Label { textFormat: Text.PlainText; text: Core.coreVersion }
                }
            }

            GroupBox {
                title: qsTr("App")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                ColumnLayout {
                    anchors.fill: parent
                    RowLayout {
                        Label { text: qsTr("Battery saving"); Layout.fillWidth: true }
                        ComboBox {
                            model: [qsTr("Off"), qsTr("On"), qsTr("Like the phone")]
                            currentIndex: Settings.batteryMode
                            onActivated: (i) => Settings.batteryMode = i
                            Layout.preferredWidth: 170
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        text: (Settings.saving ? qsTr("Saving now: lists refresh less often, no live list updates, "
                                                      + "room pictures load on a tap, the ed3k node sleeps on a direct link.")
                                               : qsTr("Not saving now."))
                              + (Settings.batteryMode === 2 ? " " + (Settings.systemSaving ? qsTr("The phone saves power.")
                                                                                          : qsTr("The phone does not save power."))
                                                            : "")
                    }
                    SwitchRow {
                        text: qsTr("Tell me when a download finishes")
                        checked: Settings.notifyFinished
                        onToggled: Settings.notifyFinished = checked
                    }
                    SwitchRow {
                        text: qsTr("Tell me about chat messages")
                        checked: Settings.notifyMessages
                        onToggled: Settings.notifyMessages = checked
                    }
                    SwitchRow {
                        text: qsTr("Show who wrote and the text")
                        enabled: Settings.notifyMessages
                        checked: Settings.notifyText
                        onToggled: Settings.notifyText = checked
                        Layout.leftMargin: 24
                    }
                    // closed-app check: Android job, iOS background refresh (FinishCheck)
                    SwitchRow {
                        text: qsTr("Also while the app is closed")
                        enabled: Settings.notifyFinished || Settings.notifyMessages
                        checked: Settings.notifyClosed
                        onToggled: Settings.notifyClosed = checked
                    }
                    Label {
                        visible: (Settings.notifyFinished || Settings.notifyMessages) && Settings.notifyClosed
                        Layout.fillWidth: true
                        Layout.leftMargin: 24
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        text: qsTr("The app looks at the core about every 30 minutes for finished downloads and friends' "
                                   + "messages; the phone may wait longer. Not while battery saving is on. "
                                   + "Room messages come only while the app runs.")
                    }
                    SwitchRow {
                        text: qsTr("Load room pictures by themselves")
                        checked: Settings.roomMedia
                        onToggled: Settings.roomMedia = checked
                    }
                    // room.md §2.7, an option of the core
                    SwitchRow {
                        text: qsTr("Allow room members to send me private messages")
                        enabled: Rooms.running
                        checked: Rooms.privateMessages
                        onToggled: Rooms.setPrivateMessages(checked)
                    }
                }
            }

            GroupBox {
                title: qsTr("Core")
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                ColumnLayout {
                    anchors.fill: parent
                    Button { text: qsTr("Switch Core / Disconnect"); onClicked: Core.disconnectFromCore() }
                    // reach the core from anywhere without the tunnel: a router mapping of its
                    // IPC port (TLS and the token guard it)
                    SwitchRow {
                        text: qsTr("Open the app port on the router (UPnP)")
                        checked: Status.ipcUPnP
                        onToggled: Status.setIpcUPnP(checked)
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.7
                        font.pixelSize: 12
                        text: !Status.ipcUPnP ? qsTr("Off: from outside, the ed3k tunnel or a VPN reaches the core.")
                              : !Status.portMapping ? qsTr("Port mapping (UPnP) is off in the core's settings: nothing is opened.")
                              : !Status.ipcListensOut ? qsTr("The core listens on its computer only: nothing is opened. "
                                                             + "Set its listen address (Create Connect Script) first.")
                              : qsTr("Opened while the router allows it. Encrypted, and the token is still needed.")
                    }
                    Button { text: qsTr("Restart Core..."); onClicked: restartDialog.open() }
                    Button {
                        text: qsTr("App Log")
                        onClicked: { Status.refreshLog(); logDrawer.open() }
                    }
                }
            }
            Item { Layout.preferredHeight: Theme.barSpace }
        }
    }

    // the pair the sliders edit: turtle while it is on
    readonly property int editUpKb: Status.altSpeed ? Status.altUpKb : Status.maxUpKb
    readonly property int editDownKb: Status.altSpeed ? Status.altDownKb : Status.maxDownKb

    function kbText(kb) { return kb > 0 ? qsTr("%1 KiB/s").arg(kb) : qsTr("unlimited") }
    function commitLimits() {
        const up = Math.round(upSlider.value) >= upSlider.to && editUpKb === 0 ? 0 : Math.round(upSlider.value)
        const down = Math.round(downSlider.value) >= downSlider.to && editDownKb === 0 ? 0 : Math.round(downSlider.value)
        if (Status.altSpeed)
            Status.setAltLimits(up, down)
        else
            Status.setLimits(up, down)
    }

    Dialog {
        id: turtleDialog
        anchors.centerIn: parent
        title: qsTr("Turtle Limits")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAboutToShow: {
            altUp.value = Status.altUpKb
            altDown.value = Status.altDownKb
        }
        GridLayout {
            columns: 2
            Label { text: qsTr("Upload (KiB/s, 0 = unlimited)") }
            SpinBox { id: altUp; from: 0; to: 1000000; editable: true }
            Label { text: qsTr("Download (KiB/s, 0 = unlimited)") }
            SpinBox { id: altDown; from: 0; to: 1000000; editable: true }
        }
        onAccepted: Status.setAltLimits(altUp.value, altDown.value)
    }

    Connections {
        target: Status
        function onPortTestDone(network, ok, text) {
            portResult.title = ok ? qsTr("Port Test: %1").arg(network === Status.PortEd2k ? "eD2K"
                                                             : network === Status.PortEd3k ? "ed3k" : "BitTorrent")
                                  : qsTr("Port Test Failed")
            portResultText.text = text
            portResult.open()
        }
    }
    Connections {
        target: WebUi
        function onReady(url) { Qt.openUrlExternally(url) }
        function onFailed(text) {
            webUiText.text = text
            webUiFailed.open()
        }
    }
    Dialog {
        id: webUiFailed
        anchors.centerIn: parent
        title: qsTr("Web UI Not Reachable")
        standardButtons: Dialog.Ok
        width: Math.min(page.width - 32, 400)
        Label {
            id: webUiText
            textFormat: Text.PlainText
            width: parent.width
            wrapMode: Text.WordWrap
        }
    }
    Dialog {
        id: portResult
        anchors.centerIn: parent
        standardButtons: Dialog.Ok
        width: Math.min(page.width - 32, 400)
        Label {
            id: portResultText
            textFormat: Text.PlainText
            width: parent.width
            wrapMode: Text.WordWrap
            font.family: Fmt.monoFont()
            font.pixelSize: 12
        }
    }

    Dialog {
        id: restartDialog
        anchors.centerIn: parent
        title: qsTr("Restart the core?")
        standardButtons: Dialog.Yes | Dialog.No
        Label { text: qsTr("Transfers pause for a moment; the app reconnects by itself."); wrapMode: Text.WordWrap; width: Math.min(290, page.width - 100) }
        onAccepted: Status.restartCore()
    }

    Drawer {
        id: logDrawer
        edge: Qt.BottomEdge
        width: page.width
        height: page.height * 0.7
        ScrollView {
            anchors.fill: parent
            TextArea {
                readOnly: true
                font.family: Fmt.monoFont()
                font.pixelSize: 11
                wrapMode: TextEdit.Wrap
                text: Status.appLog.join("\n")
            }
        }
    }
}
