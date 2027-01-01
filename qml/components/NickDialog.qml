import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// the user's nick in one room: to join with, or to change
Dialog {
    id: dialog
    property string room: ""      // the room's id, or its link before joining
    property string roomTitle: ""
    signal chosen(string room, string nick)

    function ask(room, roomTitle, nick) {
        dialog.room = room
        dialog.roomTitle = roomTitle
        // set here, not bound: the core's polls would undo what is typed
        nickField.text = nick
        dialog.open()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    title: qsTr("Nick in This Room")
    standardButtons: Dialog.Ok | Dialog.Cancel
    width: Math.min((parent ? parent.width : 360) - 32, 420)
    onOpened: nickField.forceActiveFocus()
    ColumnLayout {
        anchors.fill: parent
        Label {
            visible: text.length > 0
            text: dialog.roomTitle
            textFormat: Text.PlainText
            elide: Text.ElideRight
            opacity: 0.7
            Layout.fillWidth: true
        }
        InputField {
            id: nickField
            placeholderText: qsTr("Your nick in this room")
            maximumLength: 64
            Layout.fillWidth: true
            onTextChanged: allow()
            Component.onCompleted: allow()
            function allow() {
                const ok = dialog.standardButton(Dialog.Ok)
                if (ok)
                    ok.enabled = text.trim().length > 0
            }
            onAccepted: if (text.trim().length > 0) dialog.accept()
        }
    }
    onAccepted: if (nickField.text.trim().length > 0) dialog.chosen(dialog.room, nickField.text.trim())
}
