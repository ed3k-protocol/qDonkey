import QtQuick
import QtQuick.Templates as T
import QtQuick.Effects

// a settings row: text on the left, switch on the right
T.Switch {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: Math.max(implicitContentHeight + topPadding + bottomPadding, implicitIndicatorHeight + 16)
    verticalPadding: 8
    spacing: 12
    font.pixelSize: 17

    indicator: Rectangle {
        implicitWidth: 63
        implicitHeight: 28
        x: control.mirrored ? control.leftPadding : control.width - width - control.rightPadding
        y: (control.height - height) / 2
        radius: height / 2
        opacity: control.enabled ? 1 : 0.4
        color: control.checked ? Ios.green : Ios.dark ? "#39393d" : "#d9d9dd"
        Behavior on color { ColorAnimation { duration: 180 } }
        RectangularShadow {
            anchors.fill: handle
            radius: handle.radius
            blur: 6
            offset.y: 1
            color: "#33000000"
        }
        Rectangle {
            id: handle
            x: 2 + control.visualPosition * (parent.width - width - 4)
            y: 2
            width: 38
            height: 24
            radius: 12
            color: "#ffffff"
            scale: control.pressed ? 1.15 : 1
            Behavior on x { enabled: !control.down; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 120 } }
        }
    }
    contentItem: Text {
        rightPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
        leftPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        font: control.font
        color: Ios.label
        opacity: control.enabled ? 1 : 0.4
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
}
