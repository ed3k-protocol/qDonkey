import QtQuick
import QtQuick.Controls

// a room with a secret whose room info isn't here yet (room.md §2.1): post anyway? source: Rooms or Chat
Dialog {
    id: dialog
    required property var source
    property string room
    property string text
    property string replyTo
    /// not sent after all: the text back to the input
    signal kept(string text)

    anchors.centerIn: parent
    modal: true
    title: qsTr("Post Anyway?")
    standardButtons: Dialog.Yes | Dialog.No
    width: Math.min((parent ? parent.width : 320) - 32, 360)
    Label {
        width: Math.min((dialog.parent ? dialog.parent.width : 320) - 32, 360) - 48
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: qsTr("The settings of this room have not arrived yet. It may be a closed room, and someone removed from it could then read your message.")
    }
    onAccepted: if (source.currentRoom === room) source.send(text, replyTo, true)
    onRejected: kept(text)
    Connections {
        target: dialog.source
        function onAskWithoutInfo(room, text, replyTo) {
            dialog.room = room
            dialog.text = text
            dialog.replyTo = replyTo
            dialog.open()
        }
    }
}
