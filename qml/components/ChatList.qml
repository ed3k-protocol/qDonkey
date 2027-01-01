import QtQuick
import QtQuick.Controls

// a chat's messages, oldest on top: stays at the newest unless the user scrolled away
ListView {
    id: view
    required property bool finding   // not away from a message just found
    required property Item field     // the input the keyboard belongs to
    property bool following: true

    clip: true
    spacing: 6
    onCountChanged: if (!finding) { following = true; Qt.callLater(view.scrollToEnd) }
    // the loading line comes and goes below: the last message stays in view
    onHeightChanged: if (following) Qt.callLater(view.scrollToEnd)
    // bubbles get their height after the jump: was up to one of them short of the end
    onContentHeightChanged: if (following && !moving) Qt.callLater(view.settle)
    onMovementEnded: following = atYEnd

    function scrollToEnd() { if (!finding) positionViewAtEnd() }
    function settle() { if (following && !moving && !atYEnd) scrollToEnd() }

    ChatKeyboard { list: view; field: view.field }
}
