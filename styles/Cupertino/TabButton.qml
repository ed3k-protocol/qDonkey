import QtQuick
import QtQuick.Templates as T

T.TabButton {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: 32
    horizontalPadding: 12
    verticalPadding: 0
    font.pixelSize: 14
    font.weight: checked ? Font.DemiBold : Font.Medium
    contentItem: Text {
        text: control.text
        font: control.font
        color: Ios.label
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
