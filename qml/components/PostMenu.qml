import QtQuick
import QtQuick.Controls

// long press on a post: reply, and edit or delete an own one while its room allows it
// (room.md §2.8; a chat's message: chat.md §2); a moderator deletes members' posts too. source: Rooms, Chat or Friends
Item {
    id: menu
    required property var source
    property bool canReply: true
    property var row: ({})
    // not the items' `visible`: false in a closed menu
    property bool canEdit: false
    property bool canDelete: false
    signal replyRequested(var row)

    /// Nothing but a reply to choose: that at once
    function show(row, item) {
        menu.row = row
        canEdit = canChange(row, source.current.editSecs || 0)
        canDelete = canChange(row, source.current.retractSecs || 0) || mayRetract(row)
        if (!canEdit && !canDelete) {
            if (canReply)
                menu.replyRequested(row)
            return
        }
        const p = item.mapToItem(Overlay.overlay, item.width / 2, item.height / 2)
        popup.popup(Overlay.overlay, p.x, p.y)
    }
    function canChange(row, secs) {
        return row.mine === true && row.changeable !== false && row.retracted !== true && secs > 0 && Date.now() / 1000 - (row.at || row.sent) <= secs
    }

    // a room's moderator at any time, but not another moderator's. Not `moderator`/`owner` of the room:
    // an owner out of the mods can't
    function mayRetract(row) {
        const mods = source.current.mods || []
        const me = source.current.memberKey || ""
        return row.retracted !== true && !!row.author && mods.includes(me) && (row.author === me || !mods.includes(row.author))
    }

    Menu {
        id: popup
        MenuItem {
            visible: menu.canReply
            height: visible ? implicitHeight : 0
            text: qsTr("Reply")
            onTriggered: menu.replyRequested(menu.row)
        }
        MenuItem {
            visible: menu.canEdit
            height: visible ? implicitHeight : 0
            text: qsTr("Edit...")
            onTriggered: editDialog.open()
        }
        MenuItem {
            visible: menu.canDelete
            height: visible ? implicitHeight : 0
            text: qsTr("Delete Message...")
            onTriggered: deleteDialog.open()
        }
    }

    Dialog {
        id: editDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Edit Message")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min((parent ? parent.width : 320) - 32, 420)
        onAboutToShow: editField.text = menu.row.text || ""
        ScrollView {
            width: editDialog.availableWidth
            height: Math.min(editField.implicitHeight, 200)
            TextArea {
                id: editField
                wrapMode: TextEdit.Wrap
                TouchSelection { editor: editField }
            }
        }
        onAccepted: menu.source.edit(menu.row.id, editField.text)
    }

    Dialog {
        id: deleteDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Delete Message")
        standardButtons: Dialog.Yes | Dialog.No
        width: Math.min((parent ? parent.width : 320) - 32, 360)
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("Delete this message for everyone?\n\nOther clients hide it, but anyone who already received it can keep it. Older clients keep showing it.")
        }
        onAccepted: menu.source.retract(menu.row.id)
    }
}
