import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// pick or add a core; shows why a connect failed
Page {
    id: page
    signal chatOnlyRequested()

    title: qsTr("Connect to eMule Qt")
    background: Rectangle { color: Theme.grouped }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 14

            Item { Layout.preferredHeight: 24 + page.SafeArea.margins.top }

            Label {
                text: "qDonkey"
                font.pixelSize: 30
                font.bold: true
                Layout.alignment: Qt.AlignHCenter
            }
            Label {
                text: qsTr("Remote for your eMule Qt core")
                opacity: 0.7
                Layout.alignment: Qt.AlignHCenter
            }

            // state of the last try
            Frame {
                visible: Core.state !== Core.Disconnected || Core.stateText !== qsTr("Not connected")
                Layout.fillWidth: true
                Layout.margins: 16
                ColumnLayout {
                    anchors.fill: parent
                    RowLayout {
                        BusyIndicator {
                            running: Core.state === Core.Connecting || Core.state === Core.Handshaking
                            visible: running
                            Layout.preferredHeight: 32
                            Layout.preferredWidth: 32
                        }
                        Label {
                            text: Core.stateText
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        visible: text.length > 0
                        text: Core.stepText
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        opacity: 0.7
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: Core.state === Core.CertMismatch
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("The certificate of %1 is not the one this phone knows. "
                                   + "If you reinstalled or moved the core, trust the new one. "
                                   + "Otherwise someone may be in between.").arg(Core.host)
                    }
                    Label {
                        visible: Core.state === Core.CertMismatch
                        text: Core.pendingFingerprint
                        textFormat: Text.PlainText
                        font.family: Fmt.monoFont()
                        font.pixelSize: 11
                        wrapMode: Text.WrapAnywhere
                        Layout.fillWidth: true
                    }
                    Button {
                        visible: Core.state === Core.CertMismatch
                        text: qsTr("Trust New Certificate")
                        onClicked: Core.trustNewCertificate()
                    }
                    Label {
                        visible: Core.state === Core.AuthFailed
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        text: qsTr("Check the token: eMule Qt › Options › General › Core.")
                    }
                    Button {
                        visible: Core.state === Core.Connecting || Core.state === Core.Disconnected
                        text: qsTr("Stop")
                        onClicked: Core.disconnectFromCore()
                    }
                }
            }

            Label {
                text: qsTr("Saved cores")
                font.bold: true
                visible: Profiles.profiles.length > 0
                Layout.leftMargin: 16
            }
            Repeater {
                model: Profiles.profiles
                delegate: CoreRow {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    name: modelData.name
                    address: modelData.address
                    onConnectRequested: Core.connectProfile(index)
                    onRenameRequested: renameDialog.ask(index, modelData.name)
                    onForgetRequested: removeDialog.ask(index, modelData.name)
                }
            }

            Label {
                text: qsTr("Add a core")
                font.bold: true
                Layout.leftMargin: 16
                Layout.topMargin: 8
            }
            Label {
                text: qsTr("On the computer: eMule Qt › Options › General › Core › Pair Phone. "
                           + "Scan the QR code, paste the link, or enter the address by hand.")
                wrapMode: Text.WordWrap
                opacity: 0.75
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                InputField {
                    id: pairField
                    placeholderText: "qdonkey://pair?..."
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                    Layout.fillWidth: true
                }
                Button {
                    text: qsTr("Paste")
                    onClicked: { pairField.clear(); pairField.paste() }
                }
                Button {
                    text: qsTr("Pair")
                    enabled: pairField.text.length > 0
                    onClicked: {
                        if (!Core.connectPairLink(pairField.text))
                            pairError.visible = true
                    }
                }
            }
            Button {
                text: qsTr("Scan QR Code")
                highlighted: true
                Layout.leftMargin: 16
                onClicked: scan.open()
            }
            Label {
                id: pairError
                visible: false
                text: qsTr("That is not a qDonkey pair link.")
                color: Theme.error
                Layout.leftMargin: 16
            }

            GridLayout {
                columns: 2
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Label { text: qsTr("Address") }
                InputField {
                    id: hostField
                    placeholderText: qsTr("IP address or name")
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                    Layout.fillWidth: true
                }
                Label { text: qsTr("Port") }
                InputField {
                    id: portField
                    text: "4712"
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 1; top: 65535 }
                    Layout.fillWidth: true
                }
                Label { text: qsTr("Token") }
                InputField {
                    id: tokenField
                    echoMode: TextInput.Password
                    placeholderText: qsTr("core token")
                    Layout.fillWidth: true
                }
            }
            Button {
                text: qsTr("Connect")
                highlighted: true
                enabled: hostField.text.length > 0
                Layout.alignment: Qt.AlignHCenter
                onClicked: Core.connectTo(hostField.text, parseInt(portField.text), tokenField.text)
            }

            Label {
                text: qsTr("Not at home? A paired core is found through the ed3k network. With an address entered "
                           + "by hand it must be reachable: same Wi-Fi, a VPN such as Tailscale or "
                           + "WireGuard on both devices, or a forwarded port.")
                wrapMode: Text.WordWrap
                opacity: 0.6
                font.pixelSize: 12
                Layout.fillWidth: true
                Layout.margins: 16
            }

            Rectangle { implicitHeight: 1; color: Theme.line; Layout.fillWidth: true; Layout.leftMargin: 16; Layout.rightMargin: 16 }
            Button {
                text: qsTr("Chat Only (no own core)")
                flat: true
                Layout.alignment: Qt.AlignHCenter
                onClicked: page.chatOnlyRequested()
            }
            Item { Layout.preferredHeight: 24 + page.SafeArea.margins.bottom }
        }
    }

    Dialog {
        id: removeDialog
        property int index: -1
        function ask(i, name) { index = i; title = qsTr("Forget %1?").arg(name); open() }
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.No
        Component.onCompleted: header.textFormat = Text.PlainText   // names a core
        onAccepted: Profiles.remove(index)
    }

    Dialog {
        id: renameDialog
        property int index: -1
        property string oldName
        function ask(i, name) { index = i; oldName = name; nameField.text = name; open() }
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Rename Core")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        onOpened: { nameField.forceActiveFocus(); nameField.selectAll() }
        ColumnLayout {
            anchors.fill: parent
            InputField {
                id: nameField
                placeholderText: qsTr("Name")
                maximumLength: 64
                Layout.fillWidth: true
                onAccepted: renameDialog.accept()
            }
            Label {
                text: qsTr("Leave empty for the default name.")
                wrapMode: Text.WordWrap
                font.pixelSize: 12
                color: Theme.secondary
                Layout.fillWidth: true
            }
        }
        // unchanged: a default name stays the default
        onAccepted: if (nameField.text.trim() !== oldName) Profiles.rename(index, nameField.text)
    }

    ScanPopup {
        id: scan
        hint: qsTr("Point the camera at the Pair Phone code on the computer")
        onScanned: (text) => {
            // a room identity in front of the wrong camera: taken all the same
            if (text.startsWith("ed3k:member?")) {
                Core.openLink(text)
                return
            }
            pairField.text = text
            pairError.visible = !Core.connectPairLink(text)
        }
    }
}
