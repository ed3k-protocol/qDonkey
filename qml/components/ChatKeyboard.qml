import QtQuick
import qDonkey

// iOS: a tap on a chat's messages, or scrolling them, puts the keyboard away. Also brings the page back
// when iOS left it shifted off the screen (app reopened with the keyboard up)
TapHandler {
    id: handler
    required property Flickable list
    required property Item field   // the message field

    function hide() {
        field.focus = false
        Display.hideKeyboard()
    }

    parent: list   // not its contentItem: the empty space below a few messages counts too
    enabled: Qt.platform.os === "ios"
    onTapped: hide()

    readonly property Connections drags: Connections {
        target: handler.list
        enabled: handler.enabled
        function onDragStarted() { handler.hide() }
    }
}
