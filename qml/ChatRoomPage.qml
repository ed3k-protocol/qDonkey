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

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label { textFormat: Text.PlainText; text: Chat.current.title || ""; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                Label {
                    // gateway.md: a closed room's posts stay sealed at the gateway; others it reads
                    text: (Chat.current.loading ? qsTr("Loading room data...") : qsTr("%n member(s)", "", Chat.current.memberCount || 0))
                          + "  ·  " + (Chat.current.closed ? qsTr("sealed at the gateway") : qsTr("the gateway can read"))
                    font.pixelSize: 11
                    opacity: 0.7
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            ToolButton {
                text: "⋮"
                onClicked: roomMenu.open()
                Menu {
                    id: roomMenu
                    MenuItem { text: qsTr("Members"); onTriggered: members.open() }
                    MenuItem { text: qsTr("Change Nick..."); onTriggered: nickDialog.open() }
                    MenuItem { text: qsTr("Copy My Member Key"); onTriggered: page.copyKey() }
                    MenuItem { text: qsTr("Export Identity..."); onTriggered: exportDialog.ask(Chat.currentRoom, Chat.current.title || "") }
                    MenuItem { text: qsTr("Paste Admit Code..."); onTriggered: admitDialog.open() }
                    MenuItem { text: qsTr("Leave Room"); onTriggered: leaveDialog.open() }
                }
            }
        }
    }

    function copyKey() {
        Chat.copyMemberKey(Chat.currentRoom)
        hintLabel.text = qsTr("Your member key was copied: send it to a moderator to be admitted")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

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

        RoomLoading {
            large: false
            visible: Chat.current.loading === true && posts.count > 0
            Layout.fillWidth: true
            Layout.margins: 8
        }

        ListView {
            id: posts
            clip: true
            model: Chat.posts
            spacing: 6
            Layout.fillWidth: true
            Layout.fillHeight: true
            onCountChanged: Qt.callLater(() => posts.positionViewAtEnd())

            delegate: Item {
                id: post
                required property var row
                width: posts.width
                height: bubble.height + 4

                Rectangle {
                    id: bubble
                    x: post.row.mine ? post.width - width - 10 : 10
                    width: Math.min(post.width * 0.8, content.implicitWidth + 20)
                    height: content.implicitHeight + 14
                    radius: 10
                    color: post.row.mine ? palette.highlight : palette.alternateBase
                    ColumnLayout {
                        id: content
                        x: 10
                        y: 7
                        width: bubble.width - 20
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
                            text: "↩ " + (target.retracted ? qsTr("Message deleted") : target.text || qsTr("earlier post"))
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.6
                            font.pixelSize: 12
                            Layout.maximumWidth: post.width * 0.7
                        }
                        Label {
                            text: post.row.retracted ? qsTr("Message deleted") : post.row.text
                            font.italic: post.row.retracted === true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: post.row.mine ? palette.highlightedText : palette.text
                            Layout.maximumWidth: post.width * 0.8 - 20
                        }
                        Label {
                            text: (post.row.edited && !post.row.retracted ? qsTr("(edited)") + "  " : "") + Fmt.time(post.row.at || post.row.sent)
                            font.pixelSize: 10
                            opacity: 0.6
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
                width: parent.width - 48
            }
            EmptyState {
                visible: posts.count === 0 && Chat.current.loading !== true
                title: qsTr("No posts yet")
                hint: qsTr("Long-press a post to reply, or to edit or delete your own.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        RowLayout {
            visible: page.replyTo.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Label { textFormat: Text.PlainText; text: qsTr("Reply to %1").arg(page.replyNick); opacity: 0.7; Layout.fillWidth: true }
            ToolButton { text: "✕"; onClicked: page.replyTo = "" }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 6
            TextArea {
                id: input
                placeholderText: qsTr("Message")
                wrapMode: TextEdit.Wrap
                Layout.fillWidth: true
                Layout.maximumHeight: 120
                Keys.onReturnPressed: (event) => {
                    if (event.modifiers & Qt.ShiftModifier)
                        event.accepted = false
                    else
                        send()
                }
                function send() {
                    if (text.trim().length === 0)
                        return
                    Chat.send(text, page.replyTo)
                    text = ""
                    page.replyTo = ""
                }
            }
            Button {
                text: qsTr("Send")
                highlighted: true
                enabled: input.text.trim().length > 0 && Chat.state === Chat.Ready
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
                    anchors.verticalCenter: parent.verticalCenter
                    text: "💬"
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Start Private Chat")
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
        id: nickDialog
        anchors.centerIn: parent
        title: qsTr("Nick in This Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAboutToShow: nickField.text = Chat.current.nick || ""
        TextField { id: nickField; width: 240 }
        onAccepted: Chat.setRoomNick(Chat.currentRoom, nickField.text)
    }

    Dialog {
        id: leaveDialog
        anchors.centerIn: parent
        title: qsTr("Leave this room?")
        standardButtons: Dialog.Yes | Dialog.No
        Label { text: qsTr("The gateway drops the room and this phone forgets its member key."); wrapMode: Text.WordWrap; width: 260 }
        onAccepted: {
            Chat.leave(Chat.currentRoom)
            page.StackView.view.pop()
        }
    }
}
