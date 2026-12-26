import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

ApplicationWindow {
    id: window
    width: 420
    height: 820
    visible: true
    title: "qDonkey"
    // back in front the pages stay up while the core link comes back
    readonly property bool inSession: Core.connected || Core.resuming
    // a video left alone: no bars of the app nor of the phone
    readonly property bool immersive: {
        const stack = tabs.children[tabs.currentIndex]
        return inSession && !!stack && !!stack.currentItem && stack.currentItem.immersive === true
    }
    property int normalVisibility: Window.AutomaticVisibility
    color: immersive ? "black" : palette.window
    onImmersiveChanged: {
        if (immersive) {
            normalVisibility = visibility
            showFullScreen()
        } else {
            visibility = normalVisibility
        }
    }
    // a tapped message notification whose core is not there yet
    property var pendingChat: null

    // a page asks the window to open a file: player, viewer or hand-off
    function openFile(id, name, size) {
        if (!id || id.length === 0) {
            toast.show(qsTr("This file cannot be opened from here"))
            return
        }
        const kind = Opener.kind(name)
        const stack = tabs.currentStack()
        if (kind === "video" || kind === "audio")
            stack.push(Qt.resolvedUrl("PlayerPage.qml"), { source: Streams.urlFor(id, name), fileId: id, fileName: name, audioOnly: kind === "audio" })
        else if (kind === "image")
            stack.push(Qt.resolvedUrl("ImageViewerPage.qml"), { fileId: id, fileName: name })
        else if (kind === "text")
            stack.push(Qt.resolvedUrl("TextViewerPage.qml"), { fileId: id, fileName: name })
        else
            stack.push(Qt.resolvedUrl("UnsupportedPage.qml"), { fileId: id, fileName: name, fileSize: size || 0 })
    }

    // what an archive holds
    function showContents(id, name) {
        tabs.currentStack().push(Qt.resolvedUrl("ArchivePage.qml"), { fileId: id, fileName: name })
    }

    // ed3k link from another app: a room joins, a file downloads
    function handleLink(link) {
        if (link.startsWith("ed3k:member?")) {
            identities.offer(link)
        } else if (link.startsWith("ed3k:room")) {
            bar.currentIndex = 2
            roomsPage.askJoin(link)
        } else if (link.startsWith("ed3k:friend")) {
            bar.currentIndex = 2
            roomsPage.askAddFriend(link)
        } else {
            Transfers.addLink(link)
            bar.currentIndex = 0
        }
    }

    // a tapped message notification (ChatNotices): its chat
    function openChat(kind, id) {
        if (kind === "gwroom") {
            chatOnly.showRoom(id)
            return
        }
        if (!Core.connected) {
            pendingChat = { kind: kind, id: id }
            return
        }
        bar.currentIndex = 2
        roomsStack.pop(null, StackView.Immediate)   // closes what was open
        roomsPage.showChat(kind, id)
    }

    Connections {
        target: Core
        function onExternalLink(link) { window.handleLink(link) }
        function onChatRequested(kind, id) { window.openChat(kind, id) }
        function onSessionStarted() {
            const chat = window.pendingChat
            window.pendingChat = null
            if (chat)
                Qt.callLater(() => window.openChat(chat.kind, chat.id))   // the lists were asked for first
        }
    }
    Connections {
        target: Opener
        function onFailed(text) { toast.show(text) }
    }
    Connections {
        target: Search
        function onDownloadStarted(name) { toast.show(qsTr("Downloading %1").arg(name)) }
    }
    // in front: a toast (C++ posts a system notification while the app is in the background)
    Connections {
        target: Transfers
        function onDownloadFinished(name) {
            if (Settings.notifyFinished)
                toast.show(qsTr("Download finished: %1").arg(name))
        }
        function onDiskFull(name) { toast.show(qsTr("Out of disk space: %1").arg(name)) }
    }
    Connections {
        target: RoomMedia
        function onFailed(text) { toast.show(text) }
        function onAdded(text) { toast.show(text) }
    }
    Connections {
        target: Rooms
        function onPostElsewhere(roomTitle, nick, text) {
            // one-pass fill: chained .arg would eat "%2"/"%3" typed in nick or title
            const vals = [nick, roomTitle, text]
            if (tabs.currentIndex !== 2)
                toast.show(qsTr("%1 in %2: %3").replace(/%([1-3])/g, (m, n) => vals[n - 1]))
        }
        function onNotice(text) { toast.show(text) }
    }

    Connections {
        target: Friends
        function onMessageElsewhere(who, text) {
            const vals = [who, text]
            toast.show(qsTr("%1: %2").replace(/%([12])/g, (m, n) => vals[n - 1]))
        }
        function onNotice(text) { toast.show(text) }
    }

    header: ToolBar {
        visible: window.inSession && !window.immersive
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            Label {
                text: Core.host
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.bold: true
                Layout.fillWidth: true
            }
            BusyIndicator {
                visible: Core.resuming
                running: visible
                Layout.preferredHeight: 24
                Layout.preferredWidth: 24
            }
            Label {
                visible: Core.resuming
                text: qsTr("Reconnecting...")
                font.pixelSize: 12
                opacity: 0.7
            }
            // the link runs over the ed3k tunnel: may be slower than a direct one
            Label {
                visible: Core.viaTunnel
                text: qsTr("via ed3k")
                font.pixelSize: 12
                opacity: 0.7
                ToolTip.visible: tunnelHover.hovered
                ToolTip.text: qsTr("Connected over the ed3k tunnel (no direct link to the core)")
                HoverHandler { id: tunnelHover }
            }
            SpeedBadge { down: Status.downRate; up: Status.upRate }
        }
    }

    // not connected (or refused): the connect page covers everything
    ConnectPage {
        id: connectPage
        anchors.fill: parent
        z: 2
        visible: !window.inSession && !chatOnly.visible
        onChatOnlyRequested: chatOnly.visible = true
    }
    ChatOnlyPage {
        id: chatOnly
        anchors.fill: parent
        z: 3
        // chat-only mode used last (started in main) and no core: straight to the rooms
        visible: Chat.state !== Chat.Off && !window.inSession
        onCloseRequested: visible = false
        onImportRequested: identities.ask()
    }
    IdentityImportDialog { id: identities }
    InviteDialog { source: Rooms }

    // a pair link (scanned, pasted or opened by the OS) names another identity for a saved core
    Dialog {
        id: pairDialog
        function ask() {
            if (Core.pairQuestion === "") {
                close()
                return
            }
            title = qsTr("Replace the saved core %1?").arg(Core.pairQuestion)
            open()
        }
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Yes | Dialog.No
        Component.onCompleted: {
            header.textFormat = Text.PlainText   // names a core
            ask()
        }
        onAccepted: Core.confirmPairLink(true)
        onRejected: Core.confirmPairLink(false)
        // a Layout, not width: availableWidth: that binding loops on implicitHeight
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The pair link has another certificate or node ID than this core. Continue only if you created "
                           + "the link yourself, for example after reinstalling eMule Qt.")
            }
        }
    }
    Connections {
        target: Core
        function onPairQuestionChanged() { pairDialog.ask() }
        function onIdentitiesOffered(codes) { identities.offer(codes) }
    }
    Connections {
        target: Chat
        function onNotice(text) { toast.show(text) }
        function onArrived(room, title, nick, text) {
            const vals = [nick, title, text]
            if (room !== Chat.currentRoom)
                toast.show(qsTr("%1 in %2: %3").replace(/%([1-3])/g, (m, n) => vals[n - 1]))
        }
    }

    StackLayout {
        id: tabs
        anchors.fill: parent
        currentIndex: bar.currentIndex

        function currentStack() { return children[currentIndex] }

        StackView {
            initialItem: TransfersPage {
                onOpenRequested: (id, name, size) => window.openFile(id, name, size)
                onContentsRequested: (id, name) => window.showContents(id, name)
            }
        }
        StackView {
            initialItem: SearchPage {}
        }
        StackView {
            id: roomsStack
            initialItem: RoomsPage {
                id: roomsPage
                onRoomOpened: roomsStack.push(Qt.resolvedUrl("RoomPage.qml"))
                onChatOpened: roomsStack.push(Qt.resolvedUrl("FriendChatPage.qml"))
            }
        }
        StackView {
            initialItem: SharedPage {
                onOpenRequested: (id, name, size) => window.openFile(id, name, size)
                onContentsRequested: (id, name) => window.showContents(id, name)
            }
        }
        StackView {
            initialItem: CorePage {}
        }
    }

    footer: TabBar {
        id: bar
        visible: window.inSession && !window.immersive
        TabButton { text: qsTr("Transfers") }
        TabButton { text: qsTr("Search") }
        TabButton {
            readonly property int unread: Rooms.totalUnread + Friends.totalUnread
            text: unread > 0 ? qsTr("Chat (%1)").arg(unread) : qsTr("Chat")
        }
        TabButton { text: qsTr("Shared") }
        TabButton { text: qsTr("Core") }
    }

    // Android back: pop the tab's stack first
    onClosing: (close) => {
        const stack = tabs.currentStack()
        if (stack && stack.depth > 1) {
            close.accepted = false
            stack.pop()
        }
    }

    // a busy hand-off (download to cache before opening)
    Popup {
        anchors.centerIn: parent
        modal: true
        visible: Opener.busy
        closePolicy: Popup.NoAutoClose
        ColumnLayout {
            Label { text: qsTr("Fetching file...") }
            ProgressBar { value: Opener.progress; Layout.preferredWidth: 220 }
            Button { text: qsTr("Cancel"); onClicked: Opener.cancel() }
        }
    }

    ToolTip {
        id: toast
        function show(text) { toast.text = text; toast.open() }
        timeout: 3000
        // nicks, titles, file names: never markup (every style's contentItem is a Text)
        Component.onCompleted: contentItem.textFormat = Text.PlainText
        x: (window.width - width) / 2
        y: window.height - height - 96
    }
}
