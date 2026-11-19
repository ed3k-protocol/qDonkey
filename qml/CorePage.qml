import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// tray-like controls of the connected core
Page {
    id: page

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 8

            GroupBox {
                title: qsTr("Networks")
                Layout.fillWidth: true
                Layout.margins: 12
                ColumnLayout {
                    anchors.fill: parent
                    Switch {
                        text: qsTr("ed3k") + (Status.ed3kRunning ? "  ·  " + qsTr("%1 contacts").arg(Status.ed3kContacts) : "")
                        enabled: Status.ed3kAvailable
                        checked: Status.ed3kRunning
                        onToggled: Status.connectEd3k(checked)
                    }
                    Switch {
                        text: qsTr("eD2K") + (Status.ed2kConnected ? "  ·  " + Status.serverName + (Status.ed2kLowId ? " (" + qsTr("LowID") + ")" : "")
                                              : Status.ed2kConnecting ? "  ·  " + qsTr("connecting") : "")
                        checked: Status.ed2kConnected || Status.ed2kConnecting
                        onToggled: Status.connectEd2k(checked)
                    }
                    Switch {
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
                title: qsTr("Speed Limits")
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                GridLayout {
                    anchors.fill: parent
                    columns: 3
                    Label { text: qsTr("Upload") }
                    Slider {
                        id: upSlider
                        from: 1
                        to: Math.max(Status.capUpKb, Status.maxUpKb, 1)
                        stepSize: 1
                        value: Status.maxUpKb > 0 ? Status.maxUpKb : to
                        enabled: !Status.altSpeed
                        Layout.fillWidth: true
                        onPressedChanged: if (!pressed) page.commitLimits()
                    }
                    Label { text: Status.maxUpKb > 0 ? qsTr("%1 KiB/s").arg(Math.round(upSlider.value)) : qsTr("unlimited"); Layout.preferredWidth: 90 }
                    Label { text: qsTr("Download") }
                    Slider {
                        id: downSlider
                        from: 1
                        to: Math.max(Status.capDownKb, Status.maxDownKb, 1)
                        stepSize: 1
                        value: Status.maxDownKb > 0 ? Status.maxDownKb : to
                        enabled: !Status.altSpeed
                        Layout.fillWidth: true
                        onPressedChanged: if (!pressed) page.commitLimits()
                    }
                    Label { text: Status.maxDownKb > 0 ? qsTr("%1 KiB/s").arg(Math.round(downSlider.value)) : qsTr("unlimited"); Layout.preferredWidth: 90 }
                    Button {
                        text: qsTr("Unlimited")
                        Layout.columnSpan: 3
                        enabled: !Status.altSpeed
                        onClicked: Status.setLimits(0, 0)
                    }
                    // alternative speed: the turtle limits replace the ones above (and schedules)
                    Switch {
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
                        text: (Status.altSpeed ? qsTr("In force: ") : qsTr("When on: "))
                              + qsTr("upload %1, download %2")
                                    .arg(Status.altUpKb > 0 ? qsTr("%1 KiB/s").arg(Status.altUpKb) : qsTr("unlimited"))
                                    .arg(Status.altDownKb > 0 ? qsTr("%1 KiB/s").arg(Status.altDownKb) : qsTr("unlimited"))
                    }
                }
            }

            GroupBox {
                title: qsTr("Playback")
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                ColumnLayout {
                    anchors.fill: parent
                    Switch {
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
                Layout.leftMargin: 12
                Layout.rightMargin: 12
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
                        color: Status.freeSpace >= 0 && Status.freeSpace < 2 * 1073741824 ? "tomato" : freeTitle.color
                        ToolTip.visible: freeHover.hovered && Status.freeSpacePath.length > 0
                        ToolTip.text: Status.freeSpacePath
                        HoverHandler { id: freeHover }
                    }
                    Label { text: qsTr("Core running for") }
                    Label { text: Fmt.duration(Status.uptime) }
                    Label { text: qsTr("Core version") }
                    Label { text: Core.coreVersion }
                }
            }

            GroupBox {
                title: qsTr("App")
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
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
                    Switch {
                        text: qsTr("Tell me when a download finishes")
                        checked: Settings.notifyFinished
                        onToggled: Settings.notifyFinished = checked
                    }
                    Switch {
                        text: qsTr("Load room pictures by themselves")
                        checked: Settings.roomMedia
                        onToggled: Settings.roomMedia = checked
                    }
                }
            }

            GroupBox {
                title: qsTr("Core")
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                ColumnLayout {
                    anchors.fill: parent
                    Button { text: qsTr("Switch Core / Disconnect"); onClicked: Core.disconnectFromCore() }
                    Button { text: qsTr("Restart Core..."); onClicked: restartDialog.open() }
                    Button {
                        text: qsTr("App Log")
                        onClicked: { Status.refreshLog(); logDrawer.open() }
                    }
                }
            }
            Item { Layout.preferredHeight: 16 }
        }
    }

    function commitLimits() {
        const up = Math.round(upSlider.value) >= upSlider.to && Status.maxUpKb === 0 ? 0 : Math.round(upSlider.value)
        const down = Math.round(downSlider.value) >= downSlider.to && Status.maxDownKb === 0 ? 0 : Math.round(downSlider.value)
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
    Dialog {
        id: portResult
        anchors.centerIn: parent
        standardButtons: Dialog.Ok
        width: Math.min(page.width - 32, 400)
        Label {
            id: portResultText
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
        Label { text: qsTr("Transfers pause for a moment; the app reconnects by itself."); wrapMode: Text.WordWrap; width: 260 }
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
