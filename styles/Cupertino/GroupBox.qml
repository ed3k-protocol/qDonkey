import QtQuick
import QtQuick.Templates as T

// inset grouped section: heading above a rounded card
T.GroupBox {
    id: control
    implicitWidth: Math.max(implicitContentWidth, implicitLabelWidth) + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    horizontalPadding: 16
    spacing: 8
    bottomPadding: 8
    topPadding: 8 + (title.length > 0 ? implicitLabelHeight + spacing : 0)
    label: Text {
        x: control.leftPadding
        width: control.availableWidth
        text: control.title
        textFormat: Text.PlainText
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: Ios.secondary
        elide: Text.ElideRight
    }
    background: Rectangle {
        y: control.topPadding - control.bottomPadding
        width: parent.width
        height: parent.height - y
        radius: 26
        color: Ios.card
    }
}
