import QtQuick
import qDonkey

// how many messages were not read yet
Rectangle {
    property int count: 0
    visible: count > 0
    radius: height / 2
    color: Theme.accent
    implicitHeight: 22
    implicitWidth: Math.max(22, number.implicitWidth + 12)
    Text {
        id: number
        anchors.centerIn: parent
        text: parent.count
        font.pixelSize: 13
        font.weight: Font.Medium
        color: Theme.accentText
    }
}
