import QtQuick
import QtQuick.Controls.iOS as I

I.TextArea {
    id: control
    leftPadding: 14
    rightPadding: 14
    topPadding: 10
    bottomPadding: 10
    color: Ios.label
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 44
        radius: 22
        color: Ios.fill
        visible: !control.readOnly
    }
}
