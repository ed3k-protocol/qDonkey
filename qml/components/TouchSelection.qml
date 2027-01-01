import QtQuick
import qDonkey

// touch in a TextArea or TextField: a double tap selects the word there, on Android a long press too
// (iOS: magnifier, then the menu's Select). The handles and the Cut/Copy/Paste menu are the phone's
// own, through Qt
Connections {
    id: touch
    required property Item editor
    readonly property bool ios: Qt.platform.os === "ios"
    property real pressedAt: 0
    property point pressedPos
    property bool second: false   // this press is a double tap's second

    // a mouse selects without help
    target: ios || Qt.platform.os === "android" ? editor : null

    function onPressed(event) {
        const now = Date.now()
        second = now - pressedAt <= Application.styleHints.mouseDoubleClickInterval
                 && Math.hypot(event.x - pressedPos.x, event.y - pressedPos.y) < 24
        pressedAt = now
        pressedPos = Qt.point(event.x, event.y)
        // now already: no release comes when iOS takes the tap to close its menu
        if (second && ios)
            doubleTap.restart()
    }
    function onReleased(event) {
        const held = Date.now() - pressedAt
        if (second && held < 300) {
            pressedAt = 0
            doubleTap.restart()
            return
        }
        // Android's long press is shorter than Qt's: let go in between, onPressAndHold was not called
        const start = editor.selectionStart
        const end = editor.selectionEnd
        if (ios || start === end)
            return
        if (held >= 300)
            Qt.callLater(() => editor.select(start, end))
        else
            editor.deselect()   // Qt tells nobody when the tap is at the selection's end: the handles stayed
    }
    // accepted: Qt does not take the finger's release as a tap, which drops the selection Android
    // made on the long press
    function onPressAndHold(event) {
        if (!editor.activeFocus) {
            editor.forceActiveFocus(Qt.MouseFocusReason)
            editor.cursorPosition = editor.positionAt(event.x, event.y)
        } else if (ios) {
            event.accepted = false
        } else if (editor.selectionStart === editor.selectionEnd) {
            selectWord(event.x, event.y)
        }
    }
    function selectWord(x, y) {
        if (editor.length === 0)
            return
        editor.cursorPosition = editor.positionAt(x, y)
        editor.selectWord()
    }

    // after the second tap's release, which sets the cursor, and after iOS opened its menu for a cursor
    readonly property Timer doubleTap: Timer {
        interval: touch.ios ? 120 : 0
        onTriggered: {
            Display.reopenEditMenu()
            touch.selectWord(touch.pressedPos.x, touch.pressedPos.y)
        }
    }
}
