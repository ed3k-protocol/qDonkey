import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// one room held at the room gateway: posts, reply, send text (no media through a gateway)
Page {
    id: page
    property string replyTo: ""
    property string replyNick: ""

    StackView.onRemoved: Chat.open("")
    // in another tab, or under a file: not read
    Binding { target: Chat; property: "reading"; value: page.visible }

    header: PageHeader {
        back: true
        title: Chat.current.title || ""
        // gateway.md: posts of closed and new private rooms stay sealed at the gateway; others it reads
        subtitle: (Chat.current.loading ? qsTr("Loading room data...") : qsTr("%n member(s)", "", Chat.current.memberCount || 0))
                      + "  ·  " + (Chat.current.sealed ? qsTr("sealed at the gateway") : qsTr("the gateway can read"))
        onBackClicked: page.StackView.view.pop()
        MoreButton {
            MenuItem { text: qsTr("Find..."); onTriggered: finder.open() }
            MenuItem { text: qsTr("Members"); onTriggered: members.open() }
            MenuItem { text: qsTr("Change Nick..."); onTriggered: nickDialog.ask(Chat.currentRoom, Chat.current.title || "", Chat.current.nick || "") }
            MenuItem { text: qsTr("Copy My Member Key"); onTriggered: page.copyKey() }
            MenuItem { text: qsTr("Export Identity..."); onTriggered: exportDialog.ask(Chat.currentRoom, Chat.current.title || "") }
            MenuItem { text: qsTr("Paste Admit Code..."); onTriggered: admitDialog.open() }
            MenuItem { text: qsTr("Leave Room"); onTriggered: leaveDialog.open() }
        }
    }

    function copyKey() {
        Chat.copyMemberKey(Chat.currentRoom)
        hintLabel.text = qsTr("Your member key was copied: send it to a moderator to be admitted")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        FindBar {
            id: finder
            rows: Chat.posts
            view: posts
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
        }

        Label {
            visible: Chat.state !== Chat.Ready
            text: Chat.stateText
            textFormat: Text.PlainText
            padding: 6
            opacity: 0.8
            Layout.fillWidth: true
            background: Rectangle { color: "#30808080" }
        }

        ColumnLayout {
            visible: Chat.current.banned === true || Chat.current.notAdmitted === true || Chat.current.keyMissing === true
            spacing: 4
            Layout.fillWidth: true
            Label {
                text: Chat.current.banned ? qsTr("You are banned from this room.")
                    : Chat.current.notAdmitted ? qsTr("Not admitted yet: send your member key to a moderator, then paste the admit code.")
                    : qsTr("Waiting for the room key from a moderator.")
                wrapMode: Text.WordWrap
                padding: 8
                Layout.fillWidth: true
                background: Rectangle { color: "#40ffa500" }
            }
            RowLayout {
                visible: Chat.current.notAdmitted === true && Chat.current.banned !== true
                Layout.leftMargin: 8
                Button { text: qsTr("Copy My Member Key"); onClicked: page.copyKey() }
                Button { text: qsTr("Paste Admit Code..."); onClicked: admitDialog.open() }
            }
            Label { id: hintLabel; textFormat: Text.PlainText; visible: text.length > 0; opacity: 0.7; wrapMode: Text.WordWrap; padding: 8; Layout.fillWidth: true }
        }

        Label {
            visible: Chat.current.notAlone === true
            text: qsTr("This private chat has more than two members: someone passed its link on.")
            wrapMode: Text.WordWrap
            padding: 8
            Layout.fillWidth: true
            background: Rectangle { color: "#40ffa500" }
        }

        ChatList {
            id: posts
            model: Chat.posts
            finding: finder.active
            field: finder.active ? finder.field : input
            Layout.fillWidth: true
            Layout.fillHeight: true

            delegate: Item {
                id: post
                required property var row
                width: posts.width
                height: bubble.height + 4

                Rectangle {
                    id: bubble
                    x: post.row.mine ? post.width - width - 10 : 10
                    width: Math.min(post.width * 0.8, content.implicitWidth + 24)
                    height: content.implicitHeight + 14
                    radius: Theme.bubbleRadius
                    border.width: finder.active && finder.currentKey === post.row.id ? 2 : 0
                    border.color: "#ff9632"
                    color: post.row.mine ? Theme.myBubble : Theme.bubble
                    ColumnLayout {
                        id: content
                        x: 12
                        y: 7
                        width: bubble.width - 24
                        spacing: 2
                        Label {
                            visible: !post.row.mine
                            text: (post.row.nick || post.row.authorId.substring(0, 8)) + (post.row.moderator ? " ★" : "")
                            textFormat: Text.PlainText
                            font.bold: true
                            font.pixelSize: 12
                        }
                        Label {
                            visible: (post.row.replyTo || "").length > 0
                            readonly property var target: Chat.posts.revision >= 0 ? Chat.posts.byKey(post.row.replyTo || "") : ({})
                            text: "↩ " + (target.retracted ? qsTr("Message deleted") : Fmt.smiled(target.text || "") || qsTr("earlier post"))
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.6
                            font.pixelSize: 12
                            Layout.maximumWidth: post.width * 0.7
                        }
                        FoundText {
                            id: found
                            find: finder
                            key: post.row.id
                            plain: post.row.retracted ? "" : post.row.text || ""
                            color: post.row.mine ? Theme.myText : Theme.text
                            Layout.maximumWidth: post.width * 0.8 - 24
                        }
                        Label {
                            visible: text.length > 0 && found.text.length === 0
                            text: post.row.retracted ? qsTr("Message deleted") : Fmt.smiled(post.row.text || "")
                            font.italic: post.row.retracted === true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: post.row.mine ? Theme.myText : Theme.text
                            Layout.maximumWidth: post.width * 0.8 - 24
                        }
                        Label {
                            text: (post.row.edited && !post.row.retracted ? qsTr("(edited)") + "  " : "") + Fmt.time(post.row.at || post.row.sent)
                            font.pixelSize: 11
                            color: post.row.mine ? Theme.myText : Theme.text
                            opacity: 0.65
                            Layout.alignment: Qt.AlignRight
                        }
                    }
                    TapHandler {
                        onLongPressed: postMenu.show(post.row, bubble)
                    }
                }
            }
            RoomLoading {
                visible: posts.count === 0 && Chat.current.loading === true
                anchors.centerIn: parent
                width: Math.min(290, page.width - 100) - 48
            }
            ListLoading {
                visible: posts.count === 0 && Chat.current.loading !== true && Chat.state !== Chat.Ready
                text: Chat.stateText
            }
            EmptyState {
                visible: posts.count === 0 && Chat.current.loading !== true && Chat.state === Chat.Ready
                title: qsTr("No posts yet")
                hint: qsTr("Long-press a post to reply, or to edit or delete your own.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        RoomLoading {
            large: false
            // kept posts stay up; the news is on its way
            visible: posts.count > 0 && (Chat.current.loading === true || Chat.state !== Chat.Ready)
            text: Chat.state !== Chat.Ready ? Chat.stateText : qsTr("Loading room data...")
            Layout.fillWidth: true
            Layout.margins: 8
        }

        SendingLine {
            sending: Chat.sending
            what: Chat.state === Chat.Ready ? qsTr("Sending message...") : qsTr("Waiting for the gateway to send...")
        }

        RowLayout {
            visible: page.replyTo.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Label { textFormat: Text.PlainText; text: qsTr("Reply to %1").arg(page.replyNick); opacity: 0.7; Layout.fillWidth: true }
            RoundAction { icon.source: Theme.icon("close"); text: qsTr("Cancel"); size: 36; onClicked: page.replyTo = "" }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            Layout.bottomMargin: 8 + page.SafeArea.margins.bottom
            spacing: 8
            MessageField {
                id: input
                Layout.fillWidth: true
                Layout.maximumHeight: 120
                onSubmitted: send()
                function send() {
                    // the return key too: refused, the text was gone
                    if (!sendButton.enabled)
                        return
                    Chat.send(text, page.replyTo)
                    text = ""
                    page.replyTo = ""
                }
            }
            RoundAction {
                id: sendButton
                text: qsTr("Send")
                icon.source: Theme.icon("send")
                filled: true
                Layout.alignment: Qt.AlignBottom
                // was: only while connected; it waits for the gateway now
                enabled: input.text.trim().length > 0 && Chat.state !== Chat.Off
                         && Chat.current.notAdmitted !== true && Chat.current.banned !== true
                onClicked: input.send()
            }
        }
    }

    PostMenu {
        id: postMenu
        source: Chat
        onReplyRequested: (row) => {
            page.replyTo = row.id
            page.replyNick = row.nick || ""
            input.forceActiveFocus()
        }
    }
    Connections {
        target: Chat
        function onSendRefused(room, text, replyTo) {
            if (room === Chat.currentRoom && input.text.length === 0)
                input.text = text
        }
    }
    PrivateChatDialog { id: privateChatDialog; source: Chat }
    IdentityExportDialog { id: exportDialog }
    WithoutInfoDialog { source: Chat; onKept: (text) => { if (input.text.length === 0) input.text = text } }

    Drawer {
        id: members
        edge: Qt.RightEdge
        width: Math.min(page.width * 0.75, 320)
        height: page.height
        ListView {
            anchors.fill: parent
            model: Chat.members
            header: Label { text: qsTr("Members"); font.bold: true; padding: 12 }
            delegate: ItemDelegate {
                id: memberItem
                required property var row
                // room.md §2.7: only members that take private messages
                readonly property bool canChat: memberItem.row.invites === true && memberItem.row.key !== Chat.current.memberKey
                width: ListView.view.width
                text: memberItem.row.nick + (memberItem.row.moderator ? " ★" : "")
                // a nick is the member's own words: never markup
                contentItem: Label {
                    text: memberItem.text
                    textFormat: Text.PlainText
                    font: memberItem.font
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                ToolButton {
                    visible: memberItem.canChat
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    icon.source: Theme.icon("chat")
                    Accessible.name: qsTr("Start Private Chat")
                    onClicked: { members.close(); privateChatDialog.ask(memberItem.row) }
                }
            }
        }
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
            InputField {
                id: admitField
                placeholderText: "ed3k-admit:..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                Layout.fillWidth: true
            }
            Button { text: qsTr("Paste"); onClicked: { admitField.clear(); admitField.paste() } }
        }
        onAccepted: Chat.importAdmit(admitField.text)
    }

    NickDialog { id: nickDialog; onChosen: (room, nick) => Chat.setRoomNick(room, nick) }

    Dialog {
        id: leaveDialog
        anchors.centerIn: parent
        title: qsTr("Leave this room?")
        standardButtons: Dialog.Yes | Dialog.No
        Label { text: qsTr("The gateway drops the room and this phone forgets its member key."); wrapMode: Text.WordWrap; width: Math.min(290, page.width - 100) }
        onAccepted: {
            Chat.leave(Chat.currentRoom)
            page.StackView.view.pop()
        }
    }
}
