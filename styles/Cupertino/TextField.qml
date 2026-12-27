import QtQuick
import QtQuick.Controls.iOS as I

I.TextField {
    leftPadding: 16
    rightPadding: 16
    font.pixelSize: 17
    color: Ios.label
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 44
        radius: height / 2
        color: Ios.fill
    }
}
