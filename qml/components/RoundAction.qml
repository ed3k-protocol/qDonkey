import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import qDonkey

// round button: filled for the main action (send), plain otherwise
AbstractButton {
    id: button
    property bool filled: false
    property int size: Theme.ios ? 40 : 48
    implicitWidth: size
    implicitHeight: size
    opacity: enabled ? 1 : 0.35
    Accessible.name: text
    contentItem: Item {
        IconImage {
            anchors.centerIn: parent
            width: Theme.ios ? 20 : 24
            height: width
            sourceSize: Qt.size(width, width)
            source: button.icon.source
            color: button.filled ? Theme.accentText : Theme.text
        }
    }
    background: Rectangle {
        radius: height / 2
        color: button.filled ? Theme.accent : button.down || Theme.ios ? Theme.field : "transparent"
    }
}
