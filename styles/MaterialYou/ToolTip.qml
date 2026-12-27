import QtQuick
import QtQuick.Templates as T

// snackbar colours
T.ToolTip {
    id: control
    x: parent ? (parent.width - implicitWidth) / 2 : 0
    y: -implicitHeight - 6
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    margins: 16
    horizontalPadding: 16
    verticalPadding: 14
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent | T.Popup.CloseOnReleaseOutsideParent
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 75 } }
    contentItem: Text {
        text: control.text
        font.pixelSize: 14
        color: You.dark ? "#303030" : "#f2f2f2"
        wrapMode: Text.Wrap
    }
    background: Rectangle {
        radius: 4
        color: You.dark ? "#e3e3e3" : "#303030"
    }
}
