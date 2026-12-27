import QtQuick
import QtQuick.Templates as T

T.ProgressBar {
    id: control
    implicitWidth: 150
    implicitHeight: 5
    contentItem: Item {
        clip: true
        Rectangle {
            width: control.indeterminate ? parent.width * 0.35 : control.visualPosition * parent.width
            height: parent.height
            radius: height / 2
            color: Ios.accent
            NumberAnimation on x {
                running: control.indeterminate && control.visible
                loops: Animation.Infinite
                from: -control.width * 0.35
                to: control.width
                duration: 1100
            }
        }
    }
    background: Rectangle {
        radius: height / 2
        color: Ios.fill
    }
}
