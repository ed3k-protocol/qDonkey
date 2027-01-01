import QtQuick
import QtQuick.Layouts
import qDonkey

// below a chat: an own message is on its way. Not for one that is gone in a blink
RoomLoading {
    id: line
    required property bool sending
    /// what it waits for, "" just sending
    property string what: ""

    large: false
    visible: false
    text: what.length > 0 ? what : Core.connected ? qsTr("Sending message...") : qsTr("Waiting for the core to send...")
    Layout.fillWidth: true
    Layout.margins: 8
    onSendingChanged: if (!sending) visible = false

    Timer {
        interval: 300
        running: line.sending && !line.visible
        onTriggered: line.visible = true
    }
}
