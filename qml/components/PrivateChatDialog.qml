import QtQuick
import QtQuick.Controls

// asks before a member is invited to a private chat (room.md §2.7); source: Rooms or Chat
Dialog {
    id: dialog
    required property var source
    property var member: ({})

    function ask(row) {
        member = row
        open()
    }

    anchors.centerIn: parent
    modal: true
    title: qsTr("Start Private Chat")
    standardButtons: Dialog.Yes | Dialog.No
    width: Math.min((parent ? parent.width : 320) - 32, 360)
    Label {
        width: Math.min((dialog.parent ? dialog.parent.width : 320) - 32, 360) - 48
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: qsTr("Invite %1 to a private chat? Nobody else in this room can read the invitation.")
                  .arg(dialog.member.nick || (dialog.member.key || "").substring(0, 8))
              // was: "The gateway can read a private chat."; a new one it can't
              + (dialog.source.gatewayChat ? ""
                          : "\n\n" + (dialog.source.current.key === "Anonymous" ? qsTr("Your anonymous key is used, as in that room.")
                          : qsTr("When the other member accepts, both of you learn each other's node and IP address.")))
    }
    onAccepted: source.startPrivateChat(member.key)
}
