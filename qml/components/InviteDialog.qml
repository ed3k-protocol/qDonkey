import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// a room member invites us to a private chat (room.md §2.7); source: Rooms or Chat
Dialog {
    id: dialog
    required property var source
    // the open invite, {} none: {id, nick, title, anon, sealed}
    readonly property var invite: source.invite
    property string shownId: ""

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    closePolicy: Popup.NoAutoClose
    title: qsTr("Private Chat")
    width: Math.min((parent ? parent.width : 320) - 32, 360)

    onInviteChanged: {
        if (invite.id) {
            shownId = invite.id
            open()
        } else {
            close()
        }
    }
    Component.onCompleted: if (invite.id) { shownId = invite.id; open() }

    // a Layout, not width: availableWidth: that binding loops on implicitHeight
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("%1 of the room \"%2\" invites you to a private chat.").arg(dialog.invite.nick || "").arg(dialog.invite.title || "")
                  // sealed: the gateway can't read it; an older app's invite isn't
                  + (dialog.source.gatewayChat ? (dialog.invite.sealed ? "" : "\n\n" + qsTr("The gateway can read a private chat."))
                              : "\n\n" + (dialog.invite.anon ? qsTr("Your anonymous key is used, as in that room.")
                              : qsTr("The other member then learns your node and IP address. Declining sends nothing.")))
        }
    }
    footer: DialogButtonBox {
        Button { text: qsTr("Accept"); onClicked: dialog.source.acceptInvite(dialog.shownId) }
        Button { text: qsTr("Decline"); onClicked: dialog.source.declineInvite(dialog.shownId) }
        Button { text: qsTr("Later"); flat: true; onClicked: dialog.source.laterInvite(dialog.shownId) }
    }
}
