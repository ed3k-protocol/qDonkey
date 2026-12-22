import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// ed3k rooms of the core: open, join by link, create; its friends next to them
Page {
    id: page
    signal roomOpened()
    signal chatOpened()

    function askAddFriend(link) {
        bar.currentIndex = 1
        friends.askAdd(link)
    }

    function askJoin(link) {
        bar.currentIndex = 0
        joinDialog.link = link
        joinDialog.open()
    }

    Binding { target: Rooms; property: "active"; value: Core.connected }

    Connections {
        target: Rooms
        function onJoined(room) {
            Rooms.open(room)
            page.roomOpened()
        }
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            TabBar {
                id: bar
                Layout.fillWidth: true
                TabButton { text: qsTr("Rooms"); width: implicitWidth }
                TabButton {
                    text: Friends.totalUnread > 0 ? qsTr("Friends (%1)").arg(Friends.totalUnread) : qsTr("Friends")
                    width: implicitWidth
                }
            }
            ToolButton { visible: bar.currentIndex === 0; text: qsTr("Join"); onClicked: page.askJoin("") }
            ToolButton { visible: bar.currentIndex === 0; text: qsTr("New"); onClicked: createDialog.open() }
            ToolButton { visible: bar.currentIndex === 1; text: qsTr("My Link"); enabled: Friends.running; onClicked: Friends.copyMyLink() }
            ToolButton { visible: bar.currentIndex === 1; text: qsTr("Add"); enabled: Friends.running; onClicked: friends.askAdd("") }
        }
    }

    FriendsView {
        id: friends
        visible: bar.currentIndex === 1
        anchors.fill: parent
        onChatOpened: page.chatOpened()
    }

    ListView {
        id: list
        visible: bar.currentIndex === 0
        anchors.fill: parent
        clip: true
        model: Rooms.rooms
        delegate: ItemDelegate {
            required property var row
            width: list.width
            contentItem: RowLayout {
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: (row.closed ? "🔒 " : row.private ? "🔑 " : "") + row.title
                        textFormat: Text.PlainText
                        font.bold: row.unread > 0
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: (row.about || "") + (row.joined ? "" : "  ·  " + qsTr("no members reached yet"))
                        textFormat: Text.PlainText
                        opacity: 0.7
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                Label {
                    text: qsTr("%n member(s)", "", row.memberCount)
                    opacity: 0.6
                    font.pixelSize: 12
                }
                Rectangle {
                    visible: row.unread > 0
                    radius: height / 2
                    color: palette.highlight
                    implicitHeight: 22
                    implicitWidth: Math.max(22, badge.implicitWidth + 10)
                    Label { id: badge; anchors.centerIn: parent; text: row.unread; color: palette.highlightedText }
                }
            }
            onClicked: {
                Rooms.open(row.room)
                page.roomOpened()
            }
        }
        EmptyState {
            visible: list.count === 0
            title: Rooms.running ? qsTr("No rooms yet") : qsTr("The ed3k node is off")
            hint: Rooms.running ? qsTr("Join a room with its ed3k:room link, or start one.")
                                : qsTr("Turn it on under Core.")
        }
        ScrollIndicator.vertical: ScrollIndicator {}
    }

    Dialog {
        id: joinDialog
        property alias link: linkField.text
        anchors.centerIn: parent
        title: qsTr("Join Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            TextField {
                id: linkField
                placeholderText: "ed3k:room?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
            TextField { id: joinNick; placeholderText: qsTr("Your nick in this room"); Layout.fillWidth: true }
        }
        onAccepted: Rooms.join(linkField.text, joinNick.text)
    }

    Dialog {
        id: createDialog
        anchors.centerIn: parent
        title: qsTr("New Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            TextField { id: titleField; placeholderText: qsTr("Title"); Layout.fillWidth: true }
            TextField { id: aboutField; placeholderText: qsTr("About (optional)"); Layout.fillWidth: true }
            TextField { id: nickField; placeholderText: qsTr("Your nick"); Layout.fillWidth: true }
            ComboBox {
                id: kind
                Layout.fillWidth: true
                model: [qsTr("Public: anyone with the link reads"),
                        qsTr("Private: secret link, sealed posts"),
                        qsTr("Closed: admitted members only")]
            }
            CheckBox { id: moderated; text: qsTr("Moderated") }
        }
        onAccepted: {
            const flags = (kind.currentIndex === 1 ? Rooms.Private : 0)
                        | (kind.currentIndex === 2 ? (Rooms.Private | Rooms.Closed) : 0)
                        | (moderated.checked ? Rooms.Moderated : 0)
            Rooms.createRoom(titleField.text, aboutField.text, flags, nickField.text)
        }
    }

    Label {
        visible: bar.currentIndex === 0 && Rooms.error.length > 0
        text: Rooms.error
        textFormat: Text.PlainText
        color: "tomato"
        wrapMode: Text.WordWrap
        width: parent.width - 24
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        padding: 8
    }
}
