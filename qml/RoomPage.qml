import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// one ed3k room: posts, reply, send
Page {
    id: page
    property string replyTo: ""
    property string replyNick: ""

    StackView.onRemoved: Rooms.open("")

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Label { text: Rooms.current.title || ""; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                Label {
                    text: qsTr("%n member(s)", "", Rooms.current.memberCount || 0)
                          + (Rooms.current.nick ? "  ·  " + qsTr("you: %1").arg(Rooms.current.nick) : "")
                    font.pixelSize: 11
                    opacity: 0.7
                }
            }
            ToolButton {
                text: "⋮"
                onClicked: roomMenu.open()
                Menu {
                    id: roomMenu
                    MenuItem { text: qsTr("Members"); onTriggered: members.open() }
                    MenuItem { text: qsTr("Change Nick..."); onTriggered: nickDialog.open() }
                    MenuItem { text: qsTr("Leave Room"); onTriggered: leaveDialog.open() }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Label {
            visible: Rooms.current.keyMissing === true || Rooms.current.notAdmitted === true
            text: Rooms.current.notAdmitted ? qsTr("Not admitted yet: ask a moderator for an admit code.")
                                            : qsTr("Waiting for the room key from a member.")
            wrapMode: Text.WordWrap
            padding: 8
            Layout.fillWidth: true
            background: Rectangle { color: "#40ffa500" }
        }

        ListView {
            id: posts
            clip: true
            model: Rooms.posts
            spacing: 6
            Layout.fillWidth: true
            Layout.fillHeight: true
            verticalLayoutDirection: ListView.TopToBottom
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
                            font.bold: true
                            font.pixelSize: 12
                        }
                        Label {
                            visible: (post.row.replyTo || "").length > 0
                            text: "↩ " + (Rooms.posts.byKey(post.row.replyTo).text || qsTr("earlier post"))
                            elide: Text.ElideRight
                            opacity: 0.6
                            font.pixelSize: 12
                            Layout.maximumWidth: post.width * 0.7
                        }
                        Label {
                            text: post.row.text
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: post.row.mine ? palette.highlightedText : palette.text
                            Layout.maximumWidth: post.width * 0.8 - 20
                        }
                        Label {
                            text: Fmt.time(post.row.sent)
                            font.pixelSize: 10
                            opacity: 0.6
                            Layout.alignment: Qt.AlignRight
                        }
                    }
                    TapHandler {
                        onLongPressed: {
                            page.replyTo = post.row.id
                            page.replyNick = post.row.nick || ""
                            input.forceActiveFocus()
                        }
                    }
                }
            }
            EmptyState {
                visible: posts.count === 0
                title: qsTr("No posts in the last day")
                hint: qsTr("Long-press a post to reply.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        RowLayout {
            visible: page.replyTo.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Label { text: qsTr("Reply to %1").arg(page.replyNick); opacity: 0.7; Layout.fillWidth: true }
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
                    Rooms.send(text, page.replyTo)
                    text = ""
                    page.replyTo = ""
                }
            }
            Button {
                text: qsTr("Send")
                highlighted: true
                // joined = mesh join seen; a post goes out (and is kept) before that too
                enabled: input.text.trim().length > 0 && Rooms.current.notAdmitted !== true
                onClicked: input.send()
            }
        }
    }

    Drawer {
        id: members
        edge: Qt.RightEdge
        width: Math.min(page.width * 0.75, 320)
        height: page.height
        ListView {
            anchors.fill: parent
            model: Rooms.members
            header: Label { text: qsTr("Members"); font.bold: true; padding: 12 }
            delegate: ItemDelegate {
                required property var row
                width: ListView.view.width
                text: (row.nick || row.key.substring(0, 10)) + (row.moderator ? " ★" : "")
            }
        }
    }

    Dialog {
        id: nickDialog
        anchors.centerIn: parent
        title: qsTr("Nick in This Room")
        standardButtons: Dialog.Ok | Dialog.Cancel
        TextField { id: nickField; text: Rooms.current.nick || ""; width: 240 }
        onAccepted: Rooms.setNick(Rooms.currentRoom, nickField.text)
    }

    Dialog {
        id: leaveDialog
        anchors.centerIn: parent
        title: qsTr("Leave this room?")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: {
            Rooms.leave(Rooms.currentRoom)
            page.StackView.view.pop()
        }
    }
}
