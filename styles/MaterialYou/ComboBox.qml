import QtQuick
import QtQuick.Controls.Material as M

// the size and shape of a filter chip
M.ComboBox {
    id: control
    topInset: 0
    bottomInset: 0
    leftPadding: 14
    rightPadding: 34
    font.pixelSize: 14
    font.weight: Font.Medium
    indicator.x: width - indicator.width - 6
    contentItem: Text {
        text: control.displayText
        font: control.font
        color: You.surfaceVariantText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 40
        radius: 8
        color: control.down ? You.surfaceContainerHigh : "transparent"
        border.color: You.outlineVariant
    }
}
