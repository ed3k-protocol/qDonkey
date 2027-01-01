import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Templates as T
import qDonkey

// rounded search box of both phones: glass on the left, clear button on the right
T.TextField {
    id: field
    implicitWidth: 160
    implicitHeight: Theme.ios ? 44 : 48
    leftPadding: Theme.ios ? 40 : 48
    rightPadding: 42
    font.pixelSize: Theme.ios ? 17 : 16
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    placeholderTextColor: Theme.secondary
    verticalAlignment: TextInput.AlignVCenter
    inputMethodHints: Qt.ImhNoPredictiveText

    TouchSelection { editor: field }

    // iOS opens its Paste/Select menu on a tap only if there is a native one here; empty adds nothing to it
    ContextMenu.menu: Qt.platform.os === "ios" ? editMenu : null
    Menu { id: editMenu; popupType: Popup.Native }

    PlaceholderText {
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        height: field.height
        text: field.placeholderText
        font: field.font
        color: field.placeholderTextColor
        verticalAlignment: Text.AlignVCenter
        visible: field.length === 0 && field.preeditText.length === 0
        elide: Text.ElideRight
    }
    IconImage {
        x: Theme.ios ? 13 : 14
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.ios ? 20 : 24
        height: width
        sourceSize: Qt.size(width, width)
        source: Theme.icon("search")
        color: Theme.secondary
    }
    AbstractButton {
        visible: field.length > 0
        anchors.right: parent.right
        width: 42
        height: parent.height
        Accessible.name: qsTr("Clear")
        onClicked: field.clear()
        contentItem: Item {
            IconImage {
                anchors.centerIn: parent
                width: Theme.ios ? 15 : 22
                height: width
                sourceSize: Qt.size(width, width)
                source: Theme.icon("close")
                color: Theme.secondary
            }
        }
    }
    background: Rectangle {
        radius: height / 2
        color: Theme.field
    }
}
