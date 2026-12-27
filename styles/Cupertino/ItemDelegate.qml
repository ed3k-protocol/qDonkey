import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl

T.ItemDelegate {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Math.max(implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding)
    horizontalPadding: 16
    verticalPadding: 11
    spacing: 14
    font.pixelSize: 17
    icon.width: 24
    icon.height: 24
    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        alignment: Qt.AlignLeft
        icon: control.icon
        defaultIconColor: Ios.label
        text: control.text
        font: control.font
        color: Ios.label
    }
    background: Rectangle {
        implicitHeight: 52
        color: control.down || control.highlighted ? Ios.fill : "transparent"
        Rectangle {
            x: control.leftPadding
            y: parent.height - height
            width: parent.width - x
            height: 0.5
            color: Ios.line
        }
    }
}
