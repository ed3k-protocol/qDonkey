import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// one-to-one ed3k chat (chat.md) through the core
Page {
    id: page

    StackView.onRemoved: Friends.open("")

    header: PageHeader {
        back: true
        title: Friends.current.title || ""
        subtitle: Friends.current.isFriend !== true ? qsTr("not a friend")
                      : Friends.current.paired ? qsTr("Paired phone (qDonkey)")
                      : Friends.current.lastSeen > 0 ? qsTr("last seen %1").arg(Fmt.time(Friends.current.lastSeen))
                      : Friends.current.asking ? qsTr("Request sent") : qsTr("Friend")
        onBackClicked: page.StackView.view.pop()
        MoreButton {
            MenuItem { text: qsTr("Find..."); onTriggered: finder.open() }
            MenuItem {
                text: qsTr("Clear Chat...")
                enabled: messages.count > 0
                onTriggered: clearDialog.open()
            }
            MenuItem {
                text: qsTr("Remove Friend...")
                enabled: Friends.current.isFriend === true
                onTriggered: removeDialog.open()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        FindBar {
            id: finder
            rows: Friends.messages
            view: messages
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
        }

        ListView {
            id: messages
            clip: true
            model: Friends.messages
            spacing: 6
            Layout.fillWidth: true
            Layout.fillHeight: true
            // not away from a message just found
            onCountChanged: if (!finder.active) Qt.callLater(messages.scrollToEnd)
            function scrollToEnd() { if (!finder.active) positionViewAtEnd() }
            ChatKeyboard { list: messages; field: finder.active ? finder.field : input }

            delegate: Item {
                id: message
                required property var row
                readonly property bool failed: row.mine === true && row.state === 2
                width: messages.width
                height: bubble.height + 4

                Rectangle {
                    id: bubble
                    x: message.row.mine ? message.width - width - 10 : 10
                    width: Math.min(message.width * 0.8, content.implicitWidth + 24)
                    height: content.implicitHeight + 14
                    radius: Theme.bubbleRadius
                    border.width: finder.active && finder.currentKey === message.row.id ? 2 : 0
                    border.color: "#ff9632"
                    color: message.row.mine ? Theme.myBubble : Theme.bubble
                    opacity: message.row.state === 1 ? 1 : 0.7
                    ColumnLayout {
                        id: content
                        x: 12
                        y: 7
                        width: bubble.width - 24
                        spacing: 2
                        FoundText {
                            id: found
                            find: finder
                            key: message.row.id
                            plain: message.row.retracted ? "" : message.row.text || ""
                            color: message.row.mine ? Theme.myText : Theme.text
                            Layout.maximumWidth: message.width * 0.8 - 24
                        }
                        Label {
                            visible: text.length > 0 && found.text.length === 0
                            text: message.row.retracted ? qsTr("Message deleted") : Fmt.smiled(message.row.text || "")
                            font.italic: message.row.retracted === true
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: message.row.mine ? Theme.myText : Theme.text
                            Layout.maximumWidth: message.width * 0.8 - 24
                        }
                        Label {
                            visible: message.failed
                            text: message.failed ? Friends.failureText(message.row) + "\n" + qsTr("Tap to write it again") : ""
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                            color: message.row.mine ? Theme.myText : Theme.text
                            Layout.maximumWidth: message.width * 0.8 - 24
                        }
                        Label {
                            text: (message.row.edited && !message.row.retracted ? qsTr("(edited)") + "  " : "")
                                  + Fmt.time(message.row.sent)
                                  + (message.row.mine ? (message.row.state === 1 ? "  ✓" : message.failed ? "  ⚠" : "  …") : "")
                            font.pixelSize: 11
                            color: message.row.mine ? Theme.myText : Theme.text
                            opacity: 0.65
                            Layout.alignment: Qt.AlignRight
                        }
                    }
                    TapHandler {
                        onTapped: if (message.failed && input.text.length === 0) input.text = message.row.text
                        onLongPressed: messageMenu.show(message.row, bubble)
                    }
                }
            }
            ListLoading {
                visible: messages.count === 0 && !Friends.messages.loaded
                text: qsTr("Loading messages...")
            }
            EmptyState {
                visible: messages.count === 0 && Friends.messages.loaded
                title: qsTr("No messages yet")
                hint: qsTr("Long-press your own message to edit or delete it. The core keeps the chat until it is restarted.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        Label {
            visible: text.length > 0
            text: Friends.progress
            opacity: 0.7
            leftPadding: 10
            Layout.fillWidth: true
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
                    if (text.trim().length === 0 || !Friends.running)
                        return
                    Friends.send(text)
                    text = ""
                }
            }
            RoundAction {
                text: qsTr("Send")
                icon.source: Theme.icon("send")
                filled: true
                Layout.alignment: Qt.AlignBottom
                enabled: input.text.trim().length > 0 && Friends.running
                onClicked: input.send()
            }
        }
    }

    Connections {
        target: Friends
        function onSendRefused(node, text) {
            if (node === Friends.currentNode && input.text.length === 0)
                input.text = text
        }
    }

    PostMenu { id: messageMenu; source: Friends; canReply: false }

    Dialog {
        id: clearDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Clear this chat?")
        standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(page.width - 32, 360)
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("The core forgets the messages of this chat. The other side keeps theirs.")
        }
        onAccepted: Friends.clearChat(Friends.currentNode)
    }

    Dialog {
        id: removeDialog
        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove this friend?")
        standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(page.width - 32, 360)
        contentItem: Label {
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: Friends.current.title || ""
        }
        onAccepted: {
            Friends.remove(Friends.current.key)
            page.StackView.view.pop()
        }
    }
}
