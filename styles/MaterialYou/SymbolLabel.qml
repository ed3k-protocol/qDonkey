import QtQuick
import QtQuick.Controls.impl

// symbol and text of a tool button; the symbol keeps its size, however large its image is
Item {
    id: label
    required property var button
    property color color
    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight
    Row {
        id: row
        anchors.centerIn: parent
        spacing: label.button.spacing
        IconImage {
            visible: label.button.icon.source.toString().length > 0
            anchors.verticalCenter: parent.verticalCenter
            width: label.button.icon.width
            height: label.button.icon.height
            sourceSize: Qt.size(width, height)
            source: label.button.icon.source
            color: label.color
        }
        Text {
            visible: text.length > 0
            anchors.verticalCenter: parent.verticalCenter
            text: label.button.text
            font: label.button.font
            color: label.color
        }
    }
}
