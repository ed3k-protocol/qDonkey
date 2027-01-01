import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Templates as T
import qDonkey

// where a chat message is typed: grows with its lines; Return sends, Shift+Return breaks the line
T.TextArea {
    id: field
    signal submitted()

    implicitWidth: 160
    implicitHeight: Math.max(Theme.ios ? 40 : 48, contentHeight + topPadding + bottomPadding)
    leftPadding: 16
    rightPadding: 16
    topPadding: Theme.ios ? 9 : 13
    bottomPadding: Theme.ios ? 9 : 13
    font.pixelSize: Theme.ios ? 17 : 16
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    placeholderText: qsTr("Message")
    placeholderTextColor: Theme.secondary
    wrapMode: TextEdit.Wrap
    clip: true

    Keys.onReturnPressed: (event) => {
        if (event.modifiers & Qt.ShiftModifier)
            event.accepted = false
        else
            submitted()
    }
    TouchSelection { editor: field }

    PlaceholderText {
        x: field.leftPadding
        y: field.topPadding
        width: field.width - field.leftPadding - field.rightPadding
        text: field.placeholderText
        font: field.font
        color: field.placeholderTextColor
        visible: field.length === 0 && field.preeditText.length === 0
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: Theme.ios ? 20 : 24
        color: Theme.ios ? "transparent" : Theme.field
        border.width: Theme.ios ? 1 : 0
        border.color: Theme.line
    }
}
