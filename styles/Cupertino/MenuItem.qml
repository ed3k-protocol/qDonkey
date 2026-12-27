import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl

T.MenuItem {
    id: control
    implicitWidth: 260
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
    horizontalPadding: 18
    verticalPadding: 10
    font.pixelSize: 17
    contentItem: Text {
        // a check mark stands in front of the text
        leftPadding: control.checkable ? 28 : 0
        text: control.text
        font: control.font
        color: Ios.label
        opacity: control.enabled ? 1 : 0.3
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
    indicator: ColorImage {
        visible: control.checkable && control.checked
        x: control.leftPadding - 2
        y: (control.height - height) / 2
        width: 20
        height: 20
        sourceSize: Qt.size(20, 20)
        source: visible ? "image://icons/check" : ""
        color: Ios.label
    }
    background: Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        radius: 18
        color: control.down ? Ios.fill : "transparent"
    }
}
