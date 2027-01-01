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

    // a tapped message notification
    function showChat(kind, id) {
        bar.currentIndex = kind === "room" ? 0 : 1
        if (kind === "room") {
            Rooms.open(id)
            page.roomOpened()
        } else if (kind === "friend") {
            Friends.open(id)
            page.chatOpened()
        }
    }

    Binding { target: Rooms; property: "active"; value: Core.connected }

    Connections {
        target: Rooms
        function onJoined(room) {
            Rooms.open(room)
            page.roomOpened()
        }
    }

    header: PageHeader {
        title: qsTr("Chat")
        ToolButton { visible: bar.currentIndex === 0; icon.source: Theme.icon("search"); Accessible.name: qsTr("Search"); enabled: Rooms.running; onClicked: finderDialog.open() }
        ToolButton { visible: bar.currentIndex === 0; icon.source: Theme.icon("join"); Accessible.name: qsTr("Join"); onClicked: page.askJoin("") }
        ToolButton { visible: bar.currentIndex === 0; icon.source: Theme.icon("add"); Accessible.name: qsTr("New"); onClicked: createDialog.open() }
        ToolButton { visible: bar.currentIndex === 1; icon.source: Theme.icon("link"); text: qsTr("My Link"); enabled: Friends.running; onClicked: Friends.copyMyLink() }
        ToolButton { visible: bar.currentIndex === 1; icon.source: Theme.icon("addfriend"); Accessible.name: qsTr("Add"); enabled: Friends.running; onClicked: friends.askAdd("") }
        below: TabBar {
            id: bar
            Layout.fillWidth: true
            Layout.leftMargin: Theme.ios ? 16 : 0
            Layout.rightMargin: Theme.ios ? 16 : 0
            Layout.bottomMargin: Theme.ios ? 8 : 0
            TabButton { text: qsTr("Rooms") }
            TabButton { text: Friends.totalUnread > 0 ? qsTr("Friends (%1)").arg(Friends.totalUnread) : qsTr("Friends") }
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
        bottomMargin: Theme.barSpace
        delegate: ItemDelegate {
            id: roomItem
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
                        text: row.loading ? qsTr("Loading room data...")
                                          : (row.about || "") + (row.joined ? "" : "  ·  " + qsTr("no members reached yet"))
                        textFormat: Text.PlainText
                        opacity: 0.7
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                BusyIndicator { visible: row.loading === true; running: visible; Layout.preferredWidth: 24; Layout.preferredHeight: 24 }
                Label {
                    visible: row.loading !== true
                    text: qsTr("%n member(s)", "", row.memberCount)
                    opacity: 0.6
                    font.pixelSize: 12
                }
                UnreadBadge { count: row.unread }
            }
            onClicked: {
                Rooms.open(row.room)
                page.roomOpened()
            }
            onPressAndHold: { rowMenu.row = row; rowMenu.popup(roomItem, 24, roomItem.height / 2) }
        }
        Menu {
            id: rowMenu
            property var row: ({})
            MenuItem { text: qsTr("Change Nick..."); onTriggered: nickDialog.ask(rowMenu.row.room, rowMenu.row.title, rowMenu.row.nick || "") }
        }
        footer: ColumnLayout {
            width: list.width
            spacing: 0
            // the rooms of the last look, until the core answers
            RoomLoading {
                large: false
                visible: list.count > 0 && !Rooms.rooms.loaded
                text: Rooms.starting ? qsTr("The ed3k node is starting...") : qsTr("Loading rooms...")
                Layout.fillWidth: true
                Layout.margins: 16
            }
            RoomSuggestions {
                visible: Rooms.running
                finder: Rooms.finder
                onJoinRequested: (link) => page.askJoin(link)
                onJoinAsRequested: (link, title) => joinAsDialog.ask(link, title, "")
                onSearchRequested: finderDialog.open()
                Layout.fillWidth: true
            }
        }
        ListLoading {
            visible: list.count === 0 && !Rooms.rooms.loaded
            text: Rooms.starting ? qsTr("The ed3k node is starting...") : qsTr("Loading rooms...")
        }
        EmptyState {
            visible: list.count === 0 && !Rooms.running && Rooms.rooms.loaded
            title: Rooms.running ? qsTr("No rooms yet") : qsTr("The ed3k node is off")
            hint: Rooms.running ? qsTr("Join a room with its ed3k:room link, or start one.")
                                : qsTr("Turn it on under Core.")
        }
        ScrollIndicator.vertical: ScrollIndicator {}
    }

    RoomFinderDialog {
        id: finderDialog
        finder: Rooms.finder
        onJoinRequested: (link) => page.askJoin(link)
        onJoinAsRequested: (link, title) => joinAsDialog.ask(link, title, "")
        onOpenRequested: (room) => page.showChat("room", room)
    }

    NickDialog {
        id: joinAsDialog
        title: qsTr("Join Room")
        onChosen: (link, nick) => Rooms.join(link, nick)
    }
    NickDialog { id: nickDialog; onChosen: (room, nick) => Rooms.setNick(room, nick) }

    Dialog {
        id: joinDialog
        property alias link: linkField.text
        anchors.centerIn: parent
        title: qsTr("Join Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            InputField {
                id: linkField
                placeholderText: "ed3k:room?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
            InputField { id: joinNick; placeholderText: qsTr("Your nick in this room"); Layout.fillWidth: true }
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
            InputField { id: titleField; placeholderText: qsTr("Title"); Layout.fillWidth: true }
            InputField { id: aboutField; placeholderText: qsTr("About (optional)"); Layout.fillWidth: true }
            InputField { id: nickField; placeholderText: qsTr("Your nick"); Layout.fillWidth: true }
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
        color: Theme.error
        wrapMode: Text.WordWrap
        width: parent.width - 24
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.barSpace
        anchors.horizontalCenter: parent.horizontalCenter
        padding: 8
    }
}
