import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// the core's ed3k friends (friend.md), who asks to be one, and who wrote
Item {
    id: view
    signal chatOpened()

    function askAdd(link) {
        linkField.text = link
        textField.clear()
        addDialog.open()
    }

    Binding { target: Friends; property: "active"; value: Core.connected }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: Friends.chats

        header: Column {
            width: list.width
            Repeater {
                model: Friends.requests
                delegate: Pane {
                    id: request
                    required property var row
                    width: list.width
                    background: Rectangle { color: "#40ffa500" }
                    contentItem: ColumnLayout {
                        Label {
                            text: qsTr("%1 asks to become your friend").arg(request.row.title)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text.length > 0
                            text: request.row.text || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            opacity: 0.7
                            Layout.fillWidth: true
                        }
                        RowLayout {
                            Button { text: qsTr("Accept"); onClicked: Friends.answer(request.row.key, true) }
                            Button { text: qsTr("Decline"); flat: true; onClicked: Friends.answer(request.row.key, false) }
                        }
                    }
                }
            }
        }

        delegate: ItemDelegate {
            id: entry
            required property var row
            width: list.width
            contentItem: RowLayout {
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: entry.row.title
                        textFormat: Text.PlainText
                        font.bold: entry.row.unread > 0
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: view.lineOf(entry.row)
                        textFormat: Text.PlainText
                        opacity: 0.7
                        font.pixelSize: 12
                        font.italic: entry.row.lastRetracted === true
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        Layout.fillWidth: true
                    }
                }
                Label {
                    text: Fmt.time(entry.row.lastAt || 0)
                    opacity: 0.6
                    font.pixelSize: 12
                }
                Rectangle {
                    visible: entry.row.unread > 0
                    radius: height / 2
                    color: palette.highlight
                    implicitHeight: 22
                    implicitWidth: Math.max(22, badge.implicitWidth + 10)
                    Label { id: badge; anchors.centerIn: parent; text: entry.row.unread; color: palette.highlightedText }
                }
            }
            onClicked: {
                Friends.open(entry.row.node)
                view.chatOpened()
            }
        }
        ListLoading {
            visible: list.count === 0 && Friends.requests.count === 0 && !Friends.chats.loaded
            text: Friends.starting ? qsTr("The ed3k node is starting...") : qsTr("Loading friends...")
        }
        EmptyState {
            visible: list.count === 0 && Friends.requests.count === 0 && Friends.chats.loaded
            title: Friends.running ? qsTr("No friends yet") : qsTr("The ed3k node is off")
            hint: Friends.running ? qsTr("Add a friend with an ed3k:friend link, or send your own link to somebody.")
                                  : qsTr("Turn it on under Core.")
        }
        ScrollIndicator.vertical: ScrollIndicator {}
    }

    // last message, else how far the friendship is
    function lineOf(row) {
        if (row.lastRetracted)
            return qsTr("Message deleted")
        if (row.lastText)
            return row.lastMine ? qsTr("You: %1").arg(row.lastText) : row.lastText
        if (row.paired)
            return qsTr("Paired phone (qDonkey)")
        if (row.mutual)
            return row.lastSeen > 0 ? qsTr("last seen %1").arg(Fmt.time(row.lastSeen)) : qsTr("Friend")
        return row.asking ? qsTr("Request sent") : ""
    }

    Dialog {
        id: addDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Add Friend")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min((parent ? parent.width : 320) - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            TextField {
                id: linkField
                placeholderText: "ed3k:friend?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            RowLayout {
                Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
                Button { text: qsTr("Scan QR Code"); onClicked: scan.open() }
            }
            TextField {
                id: textField
                placeholderText: qsTr("Request text (optional)")
                maximumLength: 96
                Layout.fillWidth: true
            }
        }
        onAccepted: if (linkField.text.trim().length > 0) Friends.add(linkField.text, textField.text)
    }

    ScanPopup {
        id: scan
        hint: qsTr("Point the camera at the ed3k link's QR code")
        onScanned: (text) => { linkField.text = text; addDialog.open() }
    }
}
