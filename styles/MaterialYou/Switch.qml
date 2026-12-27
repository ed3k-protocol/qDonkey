import QtQuick
import QtQuick.Templates as T

// a settings row: text on the left, switch on the right
T.Switch {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Math.max(implicitContentHeight + topPadding + bottomPadding, 52)
    verticalPadding: 8
    spacing: 16
    font.pixelSize: 16
    indicator: Rectangle {
        implicitWidth: 52
        implicitHeight: 32
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: (control.height - height) / 2
        radius: 16
        opacity: control.enabled ? 1 : 0.38
        color: control.checked ? You.primary : You.surfaceContainerHigh
        border.width: control.checked ? 0 : 2
        border.color: You.outline
        Rectangle {
            property real size: control.pressed ? 28 : control.checked ? 24 : 16
            x: 16 + control.visualPosition * 20 - width / 2
            y: 16 - height / 2
            width: size
            height: size
            radius: size / 2
            color: control.checked ? You.primaryText : You.outline
            Behavior on size { NumberAnimation { duration: 120 } }
            Behavior on x { enabled: !control.down; NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
        }
    }
    contentItem: Text {
        rightPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
        leftPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: You.surfaceText
        opacity: control.enabled ? 1 : 0.38
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
}
