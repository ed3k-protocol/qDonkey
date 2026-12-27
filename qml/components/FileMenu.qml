import QtQuick
import QtQuick.Controls
import qDonkey

// long press on a file of the core (Shared, Uploads): play or view it, hand it or its link on.
// The file itself only once it is whole
Item {
    id: menu
    property var file: ({})            // {id, name, size, complete}
    property string linkFor: ""        // "copy" or "share": what the link asked for is for
    signal openRequested(string id, string name, real size)
    signal contentsRequested(string id, string name)

    // not the items' `visible`: false in a closed menu
    property bool canView: false
    property bool isArchive: false

    /// What opening a file of this name in the app does
    function verb(name) {
        const kind = Opener.kind(name)
        return kind === "video" || kind === "audio" ? qsTr("Play") : kind === "other" ? qsTr("Open") : qsTr("View")
    }
    function show(file, item) {
        menu.file = file
        canView = Opener.kind(file.name) !== "other"
        isArchive = Archive.isArchive(file.name)
        // not popup() alone: that takes the mouse position, a phone has none
        const p = item.mapToItem(Overlay.overlay, item.width / 3, item.height / 2)
        popup.popup(Overlay.overlay, p.x, p.y)
    }
    function askLink(use) {
        linkFor = use
        Opener.fetchLink(file.id, file.name, file.size)
    }

    component Entry: MenuItem { height: visible ? implicitHeight : 0 }

    Menu {
        id: popup
        Entry {
            visible: menu.canView
            text: menu.verb(menu.file.name || "")
            onTriggered: menu.openRequested(menu.file.id, menu.file.name, menu.file.size)
        }
        Entry {
            visible: menu.isArchive
            text: qsTr("Contents")
            onTriggered: menu.contentsRequested(menu.file.id, menu.file.name)
        }
        // iOS has both in its share sheet
        Entry {
            visible: menu.file.complete === true && !Theme.ios
            text: qsTr("Open in Another App")
            enabled: !Opener.busy
            onTriggered: Opener.saveAndOpen(menu.file.id, menu.file.name)
        }
        Entry {
            visible: menu.file.complete === true
            text: qsTr("Share File...")
            enabled: !Opener.busy
            onTriggered: Opener.saveAndShare(menu.file.id, menu.file.name)
        }
        Entry { text: qsTr("Share Link..."); onTriggered: menu.askLink("share") }
        Entry { text: qsTr("Copy Link"); onTriggered: menu.askLink("copy") }
    }

    Connections {
        target: Opener
        enabled: menu.linkFor !== ""
        function onLinkReady(id, link) {
            if (id !== menu.file.id)
                return
            const use = menu.linkFor
            menu.linkFor = ""
            if (use === "copy")
                Opener.copyLink(link)
            else
                Opener.shareText(link)
        }
        function onFailed() { menu.linkFor = "" }
    }
}
