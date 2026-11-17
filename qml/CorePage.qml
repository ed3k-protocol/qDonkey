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
                    RowLayout {
                        Button { text: qsTr("Connect All"); onClicked: Status.connectAll(true) }
                        Button { text: qsTr("Disconnect All"); onClicked: Status.connectAll(false) }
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
                        Layout.fillWidth: true
                        onPressedChanged: if (!pressed) page.commitLimits()
                    }
                    Label { text: Status.maxDownKb > 0 ? qsTr("%1 KiB/s").arg(Math.round(downSlider.value)) : qsTr("unlimited"); Layout.preferredWidth: 90 }
                    Button {
                        text: qsTr("Unlimited")
                        Layout.columnSpan: 3
                        onClicked: Status.setLimits(0, 0)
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
                    Label { text: qsTr("Core running for") }
                    Label { text: Fmt.duration(Status.uptime) }
                    Label { text: qsTr("Core version") }
                    Label { text: Core.coreVersion }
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
