import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// centred hint for an empty list
ColumnLayout {
    property alias title: titleLabel.text
    property alias hint: hintLabel.text
    anchors.centerIn: parent
    width: parent ? parent.width - 48 : 300
    spacing: 6
    Label {
        id: titleLabel
        textFormat: Text.PlainText
        font.pixelSize: 18
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
    Label {
        id: hintLabel
        textFormat: Text.PlainText
        opacity: 0.7
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
        visible: text.length > 0
    }
}
