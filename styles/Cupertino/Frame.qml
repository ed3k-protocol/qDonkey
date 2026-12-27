import QtQuick
import QtQuick.Templates as T

T.Frame {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    padding: 16
    background: Rectangle {
        radius: 26
        color: Ios.card
    }
}
