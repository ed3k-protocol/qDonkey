import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import qDonkey

// one ed3k room: posts with their files (room.md §2.6), reply, send text or a file
Page {
    id: page
    property string replyTo: ""
    property string replyNick: ""

    StackView.onRemoved: Rooms.open("")
    // in another tab, or under a file: not read
    Binding { target: Rooms; property: "reading"; value: page.visible }

    header: PageHeader {
        back: true
        title: Rooms.current.title || ""
        subtitle: (Rooms.current.loading ? qsTr("Loading room data...") : qsTr("%n member(s)", "", Rooms.current.memberCount || 0))
                      + (Rooms.current.nick ? "  ·  " + qsTr("you: %1").arg(Rooms.current.nick) : "")
        onBackClicked: page.StackView.view.pop()
        MoreButton {
            MenuItem { text: qsTr("Find..."); onTriggered: finder.open() }
            MenuItem { text: qsTr("Members"); onTriggered: members.open() }
            MenuItem { text: qsTr("Change Nick..."); onTriggered: nickDialog.ask(Rooms.currentRoom, Rooms.current.title || "", Rooms.current.nick || "") }
            MenuItem {
                text: qsTr("Copy My Member Key")
                enabled: (Rooms.current.memberKey || "").length > 0
                onTriggered: Rooms.copyMemberKey()
            }
            MenuItem {
                text: qsTr("Files and History...")
                enabled: Rooms.current.owner === true
                onTriggered: limitsDialog.open()
            }
            MenuItem { text: qsTr("Leave Room"); onTriggered: leaveDialog.open() }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        FindBar {
            id: finder
            rows: Rooms.posts
            view: posts
            Layout.fillWidth: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
        }

        Label {
            visible: Rooms.current.keyMissing === true || Rooms.current.notAdmitted === true
            text: Rooms.current.notAdmitted ? qsTr("Not admitted yet: ask a moderator for an admit code.")
                                            : qsTr("Waiting for the room key from a member.")
            wrapMode: Text.WordWrap
            padding: 8
            Layout.fillWidth: true
            background: Rectangle { color: "#40ffa500" }
        }

        Label {
            visible: Rooms.current.notAlone === true
            text: qsTr("This private chat has more than two members: someone passed its link on.")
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
            // not away from a message just found
            onCountChanged: if (!finder.active) Qt.callLater(posts.scrollToEnd)
            // the loading line comes and goes below: the last post stays in view
            property bool following: true
            onMovementEnded: following = atYEnd
            onHeightChanged: if (following) Qt.callLater(posts.scrollToEnd)
            function scrollToEnd() { if (!finder.active) positionViewAtEnd() }
            ChatKeyboard { list: posts; field: finder.active ? finder.field : input }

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
                            readonly property var target: Rooms.posts.revision >= 0 ? Rooms.posts.byKey(post.row.replyTo || "") : ({})
                            text: "↩ " + (target.retracted ? qsTr("Message deleted") : Fmt.smiled(target.text || "") || qsTr("earlier post"))
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            opacity: 0.6
                            font.pixelSize: 12
                            Layout.maximumWidth: post.width * 0.7
                        }
                        RoomMediaView {
                            room: Rooms.currentRoom
                            media: post.row.media || ({})
                            maxWidth: post.width * 0.8 - 24
                            onOpenImage: (source, name) => page.StackView.view.push(Qt.resolvedUrl("ImageViewerPage.qml"), { source: source, fileName: name })
                            onOpenVideo: (source, name) => page.StackView.view.push(Qt.resolvedUrl("PlayerPage.qml"), { source: source, fileName: name })
                            onOpenText: (text, name) => page.StackView.view.push(Qt.resolvedUrl("TextViewerPage.qml"), { initialText: text, fileName: name })
                            onOpenOther: (source, name) => page.StackView.view.push(Qt.resolvedUrl("UnsupportedPage.qml"), { source: source, fileName: name })
                            onAskAdd: (root, name) => { addDialog.root = root; addDialog.name = name; addDialog.open() }
                            onAskFetch: (root, name) => { fetchDialog.root = root; fetchDialog.name = name; fetchDialog.open() }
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
                visible: posts.count === 0 && Rooms.current.loading === true
                anchors.centerIn: parent
                width: Math.min(290, page.width - 100) - 48
            }
            ListLoading {
                visible: posts.count === 0 && Rooms.current.loading !== true && !Rooms.posts.loaded
                text: qsTr("Loading messages...")
            }
            EmptyState {
                visible: posts.count === 0 && Rooms.current.loading !== true && Rooms.posts.loaded
                title: qsTr("No posts in the last day")
                hint: qsTr("Long-press a post to reply, or to edit or delete your own.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        RoomLoading {
            large: false
            // posts of the last look, or from before a reconnect: the news is on its way
            visible: posts.count > 0 && (Rooms.current.loading === true || !Rooms.posts.loaded)
            text: Rooms.current.loading === true ? qsTr("Loading room data...") : qsTr("Loading messages...")
            Layout.fillWidth: true
            Layout.margins: 8
        }

        RowLayout {
            visible: page.replyTo.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Label { textFormat: Text.PlainText; text: qsTr("Reply to %1").arg(page.replyNick); opacity: 0.7; Layout.fillWidth: true }
            RoundAction { icon.source: Theme.icon("close"); text: qsTr("Cancel"); size: 36; onClicked: page.replyTo = "" }
        }

        ProgressBar {
            visible: RoomMedia.sending
            value: RoomMedia.sendProgress
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            Layout.bottomMargin: 8 + page.SafeArea.margins.bottom
            spacing: 8
            RoundAction {
                icon.source: Theme.icon("attach")
                text: ToolTip.text
                Layout.alignment: Qt.AlignBottom
                enabled: !RoomMedia.sending && (Rooms.current.mediaMax || 0) > 0 && Rooms.current.notAdmitted !== true
                ToolTip.visible: hovered
                ToolTip.text: (Rooms.current.mediaMax || 0) > 0 ? qsTr("Send a picture, a video or a file")
                                                                : qsTr("This room takes no files")
                onClicked: attachDialog.open()
            }
            MessageField {
                id: input
                Layout.fillWidth: true
                Layout.maximumHeight: 120
                onSubmitted: send()
                function send() {
                    if (text.trim().length === 0)
                        return
                    Rooms.send(text, page.replyTo)
                    text = ""
                    page.replyTo = ""
                }
            }
            RoundAction {
                text: qsTr("Send")
                icon.source: Theme.icon("send")
                filled: true
                Layout.alignment: Qt.AlignBottom
                // joined = mesh join seen; a post goes out (and is kept) before that too
                enabled: input.text.trim().length > 0 && Rooms.current.notAdmitted !== true
                onClicked: input.send()
            }
        }
    }

    PostMenu {
        id: postMenu
        source: Rooms
        onReplyRequested: (row) => {
            page.replyTo = row.id
            page.replyNick = row.nick || ""
            input.forceActiveFocus()
        }
    }
    PrivateChatDialog { id: privateChatDialog; source: Rooms }
    WithoutInfoDialog { source: Rooms; onKept: (text) => { if (input.text.length === 0) input.text = text } }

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
                id: memberItem
                required property var row
                // room.md §2.7: only members that take private messages
                readonly property bool canChat: memberItem.row.invites === true && memberItem.row.key !== Rooms.current.memberKey
                width: ListView.view.width
                text: (memberItem.row.nick || memberItem.row.key.substring(0, 10)) + (memberItem.row.moderator ? " ★" : "")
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

    FileDialog {
        id: attachDialog
        title: qsTr("Send to the Room")
        nameFilters: Rooms.current.files ? [qsTr("Pictures and videos (*.jpg *.jpeg *.png *.gif *.webp *.mp4 *.webm *.mov)"),
                                            qsTr("Files (*.txt *.nzb *.dlc *.torrent)"), qsTr("All files (*)")]
                                         : [qsTr("Pictures and videos (*.jpg *.jpeg *.png *.gif *.webp *.mp4 *.webm *.mov)")]
        onAccepted: {
            RoomMedia.send(Rooms.currentRoom, selectedFile, input.text, page.replyTo,
                           Rooms.current.mediaMax || 0, Rooms.current.files === true)
        }
    }
    Connections {
        target: RoomMedia
        function onSent() { input.text = ""; page.replyTo = "" }
    }

    Dialog {
        id: fetchDialog
        property string root
        property string name
        anchors.centerIn: parent
        title: qsTr("Download this file?")
        standardButtons: Dialog.Yes | Dialog.No
        Label { textFormat: Text.PlainText; text: fetchDialog.name; wrapMode: Text.WrapAnywhere; width: Math.min(290, page.width - 100) }
        onAccepted: RoomMedia.fetch(Rooms.currentRoom, root)
    }

    Dialog {
        id: addDialog
        property string root
        property string name
        anchors.centerIn: parent
        title: qsTr("Add to the core's downloads?")
        standardButtons: Dialog.Yes | Dialog.No
        Label {
            width: Math.min(290, page.width - 100)
            wrapMode: Text.Wrap
            text: qsTr("%1 goes to the core, which adds what it lists.").arg(addDialog.name)
            textFormat: Text.PlainText
        }
        onAccepted: RoomMedia.addToCore(root, name)
    }

    // owner: room.md §2.6 / §4.6 limits, as the desktop's Room Info
    Dialog {
        id: limitsDialog
        anchors.centerIn: parent
        title: qsTr("Files and History")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 360)
        onAboutToShow: {
            mediaMb.value = Math.round((Rooms.current.mediaMax || 0) / 1048576 * 10)
            hours.value = Rooms.current.keepHours || 24
            postsKept.value = Rooms.current.keepPosts || 1000
            filesBox.checked = Rooms.current.files === true
        }
        GridLayout {
            anchors.fill: parent
            columns: 2
            Label { text: qsTr("Largest file (MiB, 0 = none)") ; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            SpinBox {
                id: mediaMb
                from: 0; to: 160; stepSize: 5
                // tenths of a MiB: 6.5 MiB is the usual size
                textFromValue: (v) => (v / 10).toLocaleString(Qt.locale(), 'f', 1)
                valueFromText: (t) => Math.round(Number.fromLocaleString(Qt.locale(), t) * 10)
            }
            Label { text: qsTr("History (hours)"); Layout.fillWidth: true }
            SpinBox { id: hours; from: 24; to: 720; stepSize: 24 }
            Label { text: qsTr("History (posts)"); Layout.fillWidth: true }
            SpinBox { id: postsKept; from: 1000; to: 10000; stepSize: 500 }
            CheckBox {
                id: filesBox
                text: qsTr("Small files too (text, download lists)")
                Layout.columnSpan: 2
            }
        }
        onAccepted: Rooms.setLimits(Rooms.currentRoom, Math.round(mediaMb.value / 10 * 1048576),
                                    hours.value, postsKept.value, filesBox.checked)
    }

    NickDialog { id: nickDialog; onChosen: (room, nick) => Rooms.setNick(room, nick) }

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
