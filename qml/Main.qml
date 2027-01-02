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
    // lists run on under the home indicator; what must stay clear of it uses SafeArea
    // was: keyboard alone; Qt keeps the footer's room in this padding too, so Android's bar covered the pages' end
    bottomPadding: footerHeight + keyboard
    readonly property real footerHeight: footer && footer.visible ? footer.height : 0
    // Android's keyboard lies over an edge-to-edge window (its rectangle is in real pixels); iOS moves the window itself
    readonly property real keyboard: Qt.platform.os === "android" && Qt.inputMethod.visible
        ? Math.max(0, Qt.inputMethod.keyboardRectangle.height / Screen.devicePixelRatio - footerHeight) : 0
    // back in front the pages stay up while the core link comes back
    readonly property bool inSession: Core.connected || Core.resuming
    // a video left alone: no bars of the app nor of the phone
    readonly property bool immersive: {
        const stack = tabs.children[tabs.currentIndex]
        return inSession && !!stack && !!stack.currentItem && stack.currentItem.immersive === true
    }
    /// a tab shows its first page: a page on top of it hides the app's bars, as both systems do
    readonly property bool atRoot: {
        const stack = tabs.children[tabs.currentIndex]
        return !stack || stack.depth <= 1
    }
    property int normalVisibility: Window.AutomaticVisibility
    color: immersive ? "black" : !inSession || (bar.currentIndex === 4 && atRoot) ? Theme.grouped : Theme.page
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
    property string lastCore: ""
    // the chat open when the app ended, until its core is there: {core, kind, id}
    property var savedChat: ({})
    property bool viewRestored: false
    // the room on screen in chat-only mode or at the last core: open again once this core lists it
    property string carriedRoom: ""

    // the system ends the app in the background: the next start shows the same tab and chat
    Component.onCompleted: {
        savedChat = Settings.lastChat()
        bar.currentIndex = Math.max(0, Math.min(Settings.lastTab(), bar.tabs.length - 1))
        viewRestored = true
    }
    function saveView() {
        if (!viewRestored)
            return
        let chat = savedChat
        if (roomsStack.depth > 1) {
            const id = Rooms.currentRoom || Friends.currentNode || ""
            chat = id === "" ? {} : { core: lastCore, kind: Rooms.currentRoom ? "room" : "friend", id: id }
        }
        Settings.saveView(bar.currentIndex, chat)
    }

    // a page asks the window to open a file: player, viewer or hand-off
    function openFile(id, name, size, identified) {
        if (!id || id.length === 0) {
            toast.show(qsTr("This file cannot be opened from here"))
            return
        }
        // a torrent, Usenet or hoster job: which file, the core knows
        if (id.includes("|") && !identified) {
            Opener.identify(id)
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

    // link from another app: a room joins, a file downloads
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
        function onExternalFile(file) {
            Transfers.addFile(file)
            bar.currentIndex = 0
        }
        function onChatRequested(kind, id) { window.openChat(kind, id) }
        function onSessionStarted() {
            // another core: a page over a list shows something of the last one
            const core = Core.host + ":" + Core.port
            if (window.lastCore !== "" && window.lastCore !== core) {
                // was: a room closed too; it is the same at every core that lists it
                window.carriedRoom = roomsStack.depth > 1 ? Rooms.currentRoom : ""
                for (const stack of tabs.children)
                    if (stack instanceof StackView && stack.depth > 1)
                        stack.pop(stack === roomsStack && window.carriedRoom !== "" ? stack.get(1) : null, StackView.Immediate)
            }
            window.lastCore = core
            if (chatOnly.roomOnScreen !== "") {
                window.carriedRoom = chatOnly.roomOnScreen
                window.savedChat = {}   // the newer one
            }
            chatOnly.roomOnScreen = ""
            const chat = window.pendingChat
            window.pendingChat = null
            const saved = window.savedChat
            window.savedChat = {}
            if (!chat && saved.id && saved.core === core)
                Qt.callLater(() => { if (roomsStack.depth === 1) roomsPage.showChat(saved.kind, saved.id) })   // under its tab
            if (chat) {
                window.carriedRoom = ""
                Qt.callLater(() => window.openChat(chat.kind, chat.id))   // the lists were asked for first
            }
        }
    }
    Connections {
        target: Rooms.rooms
        function onLoadedChanged() {
            if (!Rooms.rooms.loaded || window.carriedRoom === "")
                return
            const room = window.carriedRoom
            window.carriedRoom = ""
            const listed = Rooms.rooms.indexOf(room) >= 0
            const open = roomsStack.depth > 1 && Rooms.currentRoom === room
            if (listed === open)
                return
            if (listed || open)
                roomsStack.pop(null, StackView.Immediate)
            if (listed) {
                bar.currentIndex = 2
                roomsPage.showChat("room", room)
            }
        }
    }
    Connections {
        target: Opener
        function onFailed(text) { toast.show(text) }
        function onNotice(text) { toast.show(text) }
        function onIdentified(id, name, size) { window.openFile(id, name, size, true) }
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
        function onNotice(text) { toast.show(text) }
        function onOtherLink(link) { window.handleLink(link) }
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
            const vals = [nick, roomTitle, Fmt.smiled(text)]
            if (tabs.currentIndex !== 2)
                toast.show(qsTr("%1 in %2: %3").replace(/%([1-3])/g, (m, n) => vals[n - 1]))
        }
        function onNotice(text) { toast.show(text) }
    }

    Connections {
        target: Friends
        function onMessageElsewhere(who, text) {
            const vals = [who, Fmt.smiled(text)]
            toast.show(qsTr("%1: %2").replace(/%([12])/g, (m, n) => vals[n - 1]))
        }
        function onNotice(text) { toast.show(text) }
    }

    // the core's line over a tab's first page; elsewhere only while the link is away
    header: ToolBar {
        visible: window.inSession && !window.immersive && (window.atRoot || Core.resuming)
        background: Rectangle { color: window.color }
        contentItem: RowLayout {
            spacing: 8
            Rectangle {
                implicitWidth: 8
                implicitHeight: 8
                radius: 4
                color: Core.resuming ? "#ff9500" : "#34c759"
                Layout.leftMargin: 16
            }
            Label {
                text: (Profiles.profiles[Profiles.lastIndex] || {}).name || Core.host
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: 13
                color: Theme.secondary
                Layout.fillWidth: true
                Layout.topMargin: 6
                Layout.bottomMargin: 6
            }
            Label {
                visible: Core.resuming
                text: qsTr("Reconnecting...")
                font.pixelSize: 13
                color: Theme.secondary
            }
            // the link runs over the ed3k tunnel: may be slower than a direct one
            Label {
                visible: Core.viaTunnel
                text: qsTr("via ed3k")
                font.pixelSize: 13
                color: Theme.secondary
                ToolTip.visible: tunnelHover.hovered
                ToolTip.text: qsTr("Connected over the ed3k tunnel (no direct link to the core)")
                HoverHandler { id: tunnelHover }
            }
            SpeedBadge { down: Status.downRate; up: Status.upRate; Layout.rightMargin: 16 }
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
        // the room shown there when a core took over
        property string roomOnScreen: ""
        onVisibleChanged: roomOnScreen = visible ? "" : Chat.currentRoom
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
            const vals = [nick, title, Fmt.smiled(text)]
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
            onDepthChanged: window.saveView()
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

    // Android: a bar under the pages; iOS: one floating over them
    footer: Loader {
        active: !Theme.ios
        visible: active && bar.shown
        Component.onCompleted: if (active) setSource("NavigationBar.qml", { tabs: Qt.binding(() => bar.tabs), currentIndex: Qt.binding(() => bar.currentIndex) })
        onLoaded: bar.attach(item)
    }
    Loader {
        id: floating
        active: Theme.ios
        visible: active && bar.shown
        z: 1
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: 21 + parent.SafeArea.margins.left
        anchors.rightMargin: 21 + parent.SafeArea.margins.right
        // sinks a little into the home indicator's strip, as the system's does
        anchors.bottomMargin: Math.max(14, parent.SafeArea.margins.bottom - 12)
        Component.onCompleted: if (active) setSource("FloatingBar.qml", { tabs: Qt.binding(() => bar.tabs), currentIndex: Qt.binding(() => bar.currentIndex), searchIndex: 1, behind: tabs })
        onLoaded: bar.attach(item)
    }
    Binding { target: Theme; property: "barSpace"; value: Theme.ios ? floating.height + floating.anchors.bottomMargin + 8 : 0 }

    QtObject {
        id: bar
        property int currentIndex: 0
        onCurrentIndexChanged: window.saveView()
        readonly property bool shown: window.inSession && !window.immersive && window.atRoot
        readonly property var tabs: [
            { icon: "transfers", text: qsTr("Transfers"), badge: 0 },
            { icon: "search", text: qsTr("Search"), badge: 0 },
            { icon: "chat", text: qsTr("Chat"), badge: Rooms.totalUnread + Friends.totalUnread },
            { icon: "shared", text: qsTr("Shared"), badge: 0 },
            { icon: "core", text: qsTr("Core"), badge: 0 }
        ]
        function attach(item) { item.chosen.connect(index => bar.currentIndex = index) }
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
        y: window.height - height - Math.max(96, Theme.barSpace + 12)
    }
}
