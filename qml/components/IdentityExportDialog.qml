import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// this phone's member key of a room, for another device: a warning first, then QR code and link
Dialog {
    id: dialog
    property string room: ""
    property string link: ""

    function ask(room, name) {
        dialog.room = room
        dialog.link = ""
        copied.visible = false
        title = qsTr("Export identity: %1").arg(name)
        open()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent ? parent.width - 32 : 400, 420)
    modal: true
    standardButtons: Dialog.Close
    Component.onCompleted: header.textFormat = Text.PlainText   // names a room
    onClosed: link = ""

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("The code and link hold your secret member key of this room: whoever has them posts as you there, "
                       + "for good. Keep them as private as a password.")
        }
        Button {
            visible: dialog.link.length === 0
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Show Code")
            onClicked: dialog.link = Chat.identityLink(dialog.room)
        }
        QrCodeItem {
            visible: dialog.link.length > 0 && valid
            text: dialog.link
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(dialog.availableWidth, 320)
            Layout.preferredHeight: Layout.preferredWidth
        }
        Label {
            visible: dialog.link.length > 0
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.7
            font.pixelSize: 12
            text: qsTr("On the other phone: Chat Only, menu, Import Identity.")
        }
        Button {
            visible: dialog.link.length > 0
            flat: true
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Copy Link")
            onClicked: { Chat.copyIdentity(dialog.room); copied.visible = true }
        }
        Label {
            id: copied
            visible: false
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.7
            font.pixelSize: 12
            text: qsTr("Copied. Other apps can read the clipboard: paste it, then copy something else.")
        }
    }
}
