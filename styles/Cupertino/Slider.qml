import QtQuick
import QtQuick.Templates as T
import QtQuick.Effects

T.Slider {
    id: control
    implicitWidth: 150
    implicitHeight: 44
    opacity: enabled ? 1 : 0.4
    handle: Item {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: (control.height - height) / 2
        implicitWidth: 38
        implicitHeight: 24
        scale: control.pressed ? 1.2 : 1
        Behavior on scale { NumberAnimation { duration: 120 } }
        RectangularShadow { anchors.fill: parent; radius: 12; blur: 8; offset.y: 1; color: "#40000000" }
        Rectangle { anchors.fill: parent; radius: 12; color: "#ffffff" }
    }
    background: Rectangle {
        x: control.leftPadding
        y: (control.height - height) / 2
        width: control.availableWidth
        height: 6
        radius: 3
        color: Ios.fill
        Rectangle {
            width: control.handle.x + control.handle.width / 2 - control.leftPadding
            height: parent.height
            radius: 3
            color: Ios.accent
        }
    }
}
