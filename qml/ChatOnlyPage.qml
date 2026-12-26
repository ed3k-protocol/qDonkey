pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// Chat-only mode: ed3k rooms held at a public room gateway (gateway.md), no own core. The
// phone keeps its member keys, signs and seals its posts; the gateway holds the rooms while the
// phone sleeps.
Page {
    id: page
    signal closeRequested()
    signal importRequested()

    function askJoin(link) {
        joinDialog.link = link
        joinDialog.open()
    }
    // a tapped message notification, or a room of the finder joined already
    function showRoom(room) {
        page.visible = true
        stack.pop(null, StackView.Immediate)
        Chat.open(room)
        stack.push(Qt.resolvedUrl("ChatRoomPage.qml"))
    }

    RoomFinderDialog {
        id: finderDialog
        finder: Chat.finder
        onJoinRequested: (link) => page.askJoin(link)
        onOpenRequested: (room) => page.showRoom(room)
    }

    Connections {
        target: Chat
        function onJoined(room) {
            Chat.open(room)
            if (stack.depth === 1)
                stack.push(Qt.resolvedUrl("ChatRoomPage.qml"))
        }
    }

    InviteDialog { source: Chat }
    IdentityExportDialog { id: exportDialog }

    StackView {
        id: stack
        anchors.fill: parent
        initialItem: listPage
    }

    Component {
        id: listPage

        Page {
            header: ToolBar {
                RowLayout {
                    anchors.fill: parent
                    ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.closeRequested() }
                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true
                        Label { text: qsTr("Chat Only"); font.bold: true }
                        Label {
                            visible: Chat.gateway.length > 0
                            text: Chat.stateText
                            textFormat: Text.PlainText
                            font.pixelSize: 11
                            opacity: 0.7
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    ToolButton {
                        visible: Chat.gateway.length > 0
                        text: qsTr("Search")
                        onClicked: finderDialog.open()
                    }
                    ToolButton {
                        visible: Chat.gateway.length > 0
                        text: qsTr("Join")
                        onClicked: page.askJoin("")
                    }
                    ToolButton {
                        visible: Chat.available
                        text: "⋮"
                        onClicked: chatMenu.open()
                        Menu {
                            id: chatMenu
                            MenuItem { text: qsTr("Gateway..."); onTriggered: gatewayDialog.open() }
                            MenuItem {
                                text: qsTr("Paste Admit Code...")
                                enabled: Chat.rooms.count > 0
                                onTriggered: admitDialog.open()
                            }
                            MenuItem { text: qsTr("Import Identity..."); onTriggered: page.importRequested() }
                            MenuItem { text: qsTr("Nick..."); onTriggered: nickDialog.open() }
                            MenuItem {
                                text: qsTr("Allow room members to send me private messages")
                                checkable: true
                                checked: Chat.privateMessages
                                onTriggered: Chat.privateMessages = checked
                            }
                            MenuItem {
                                text: Chat.state === Chat.Off ? qsTr("Connect") : qsTr("Disconnect")
                                enabled: Chat.gateway.length > 0
                                onTriggered: Chat.state === Chat.Off ? Chat.start() : Chat.stop()
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // what happens until the gateway is ready; the puzzle's bar is an estimate
                ColumnLayout {
                    visible: Chat.gateway.length > 0 && Chat.state !== Chat.Off && Chat.state !== Chat.Ready
                    spacing: 6
                    Layout.fillWidth: true
                    Layout.margins: 16
                    RowLayout {
                        spacing: 10
                        BusyIndicator {
                            visible: Chat.state === Chat.Connecting || Chat.state === Chat.Puzzle
                            running: visible
                            Layout.preferredHeight: 28
                            Layout.preferredWidth: 28
                        }
                        Label {
                            text: Chat.stateText
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            Layout.fillWidth: true
                        }
                    }
                    ProgressBar {
                        visible: Chat.state === Chat.Puzzle
                        value: Chat.puzzleProgress
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: text.length > 0
                        text: Chat.puzzleText
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        font.pixelSize: 12
                        opacity: 0.7
                        Layout.fillWidth: true
                    }
                }

                // no packmule in this build, or no gateway yet: what this is and how to start
                ColumnLayout {
                    visible: !Chat.available || Chat.gateway.length === 0
                    spacing: 12
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.margins: 24
                    Label {
                        text: qsTr("Chat in ed3k rooms without a computer at home: the phone keeps its own "
                                   + "keys, signs and seals its posts, and a public ed3k gateway node relays "
                                   + "them and keeps posts while the phone sleeps.")
                        wrapMode: Text.WordWrap
                        opacity: 0.8
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: !Chat.available
                        text: qsTr("This build has no ed3k node.")
                        font.bold: true
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: Chat.available
                        text: qsTr("Room gateway (node ID@address:port):")
                        Layout.fillWidth: true
                    }
                    TextField {
                        id: setupGateway
                        visible: Chat.available
                        text: Chat.defaultGateway
                        placeholderText: "0123…cdef@203.0.113.5:5662"
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        Layout.fillWidth: true
                    }
                    Button {
                        visible: Chat.available
                        flat: true
                        text: qsTr("Restore Default Gateway")
                        enabled: setupGateway.text.trim() !== Chat.defaultGateway
                        onClicked: setupGateway.text = Chat.defaultGateway
                    }
                    TextField {
                        id: setupNick
                        visible: Chat.available
                        placeholderText: qsTr("Your nick")
                        text: Chat.nick
                        Layout.fillWidth: true
                    }
                    Label {
                        id: setupError
                        visible: text.length > 0
                        color: "tomato"
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Button {
                        visible: Chat.available
                        text: qsTr("Connect")
                        highlighted: true
                        enabled: setupGateway.text.trim().length > 0
                        Layout.alignment: Qt.AlignHCenter
                        onClicked: {
                            Chat.nick = setupNick.text
                            setupError.text = Chat.setGateway(setupGateway.text) ? ""
                                : qsTr("Not a gateway address: node ID (32 hex)@address:port")
                        }
                    }
                    Label {
                        visible: Chat.available
                        text: qsTr("A new account solves a puzzle once; that takes a few minutes.")
                        wrapMode: Text.WordWrap
                        opacity: 0.6
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }
                    Item { Layout.fillHeight: true }
                }

                ListView {
                    id: list
                    visible: Chat.available && Chat.gateway.length > 0
                    clip: true
                    model: Chat.rooms
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    delegate: ItemDelegate {
                        id: roomItem
                        required property var row
                        width: list.width
                        contentItem: RowLayout {
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    text: (roomItem.row.closed ? "🔒 " : "") + roomItem.row.title
                                    textFormat: Text.PlainText
                                    font.bold: roomItem.row.unread > 0
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                                Label {
                                    textFormat: Text.PlainText
                                    text: roomItem.row.banned ? qsTr("banned")
                                        : roomItem.row.notAdmitted ? qsTr("not admitted yet")
                                        : roomItem.row.keyMissing ? qsTr("waiting for the room key")
                                        : roomItem.row.loading ? qsTr("Loading room data...")
                                        : (roomItem.row.about || "") + (roomItem.row.joined ? "" : (roomItem.row.about ? "  ·  " : "") + qsTr("not reached yet"))
                                    opacity: 0.7
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }
                            BusyIndicator { visible: roomItem.row.loading === true; running: visible; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                            Label {
                                visible: roomItem.row.loading !== true
                                text: qsTr("%n member(s)", "", roomItem.row.memberCount)
                                opacity: 0.6
                                font.pixelSize: 12
                            }
                            Rectangle {
                                visible: roomItem.row.unread > 0
                                radius: height / 2
                                color: palette.highlight
                                implicitHeight: 22
                                implicitWidth: Math.max(22, badge.implicitWidth + 10)
                                Label { id: badge; anchors.centerIn: parent; text: roomItem.row.unread; color: palette.highlightedText }
                            }
                        }
                        onClicked: {
                            Chat.open(roomItem.row.room)
                            stack.push(Qt.resolvedUrl("ChatRoomPage.qml"))
                        }
                        onPressAndHold: { rowMenu.row = roomItem.row; rowMenu.popup() }
                    }
                    // was: no menu here, only in the room
                    Menu {
                        id: rowMenu
                        property var row: ({})
                        MenuItem { text: qsTr("Export Identity..."); onTriggered: exportDialog.ask(rowMenu.row.room, rowMenu.row.title) }
                    }
                    footer: RoomSuggestions {
                        width: list.width
                        finder: Chat.finder
                        onJoinRequested: (link) => page.askJoin(link)
                        onSearchRequested: finderDialog.open()
                    }
                    ScrollIndicator.vertical: ScrollIndicator {}
                }
            }
        }
    }

    Dialog {
        id: joinDialog
        property string link: ""
        anchors.centerIn: parent
        title: qsTr("Join Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        onAboutToShow: { linkField.text = link; joinNick.text = Chat.nick; joinAdmit.clear() }
        ColumnLayout {
            anchors.fill: parent
            TextField {
                id: linkField
                placeholderText: "ed3k:room?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
            Label {
                text: qsTr("A closed room also needs an admit code from a moderator: join first, then send your "
                           + "member key (room menu).")
                wrapMode: Text.WordWrap
                opacity: 0.6
                font.pixelSize: 12
                Layout.fillWidth: true
            }
            TextField { id: joinNick; placeholderText: qsTr("Your nick in this room"); Layout.fillWidth: true }
            TextField {
                id: joinAdmit
                placeholderText: qsTr("Admit code (closed room, optional)")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                Layout.fillWidth: true
            }
        }
        onAccepted: Chat.join(linkField.text, joinNick.text, joinAdmit.text)
    }

    Dialog {
        id: admitDialog
        anchors.centerIn: parent
        title: qsTr("Admit Code")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        onAboutToShow: admitField.clear()
        ColumnLayout {
            anchors.fill: parent
            Label {
                text: qsTr("Paste the admit code a moderator gave you:")
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
            TextField {
                id: admitField
                placeholderText: "ed3k-admit:..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                Layout.fillWidth: true
            }
            Button { text: qsTr("Paste"); onClicked: { admitField.clear(); admitField.paste() } }
        }
        onAccepted: Chat.importAdmit(admitField.text)
    }

    Dialog {
        id: gatewayDialog
        anchors.centerIn: parent
        title: qsTr("Room Gateway")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        onAboutToShow: { gatewayField.text = Chat.gateway; gatewayError.text = "" }
        ColumnLayout {
            anchors.fill: parent
            TextField {
                id: gatewayField
                placeholderText: qsTr("node ID@address:port")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                Layout.fillWidth: true
            }
            Button {
                flat: true
                text: qsTr("Restore Default Gateway")
                enabled: gatewayField.text.trim() !== Chat.defaultGateway
                onClicked: gatewayField.text = Chat.defaultGateway
            }
            Label {
                text: qsTr("Another gateway takes the rooms over; a new account there solves the puzzle again.")
                wrapMode: Text.WordWrap
                opacity: 0.6
                font.pixelSize: 12
                Layout.fillWidth: true
            }
            Label { id: gatewayError; visible: text.length > 0; color: "tomato"; Layout.fillWidth: true }
        }
        onAccepted: {
            if (!Chat.setGateway(gatewayField.text)) {
                gatewayError.text = qsTr("Not a gateway address")
                open()
            }
        }
    }

    Dialog {
        id: nickDialog
        anchors.centerIn: parent
        title: qsTr("Nick for New Rooms")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAboutToShow: nickField.text = Chat.nick
        TextField { id: nickField; width: 240 }
        onAccepted: Chat.nick = nickField.text
    }
}
