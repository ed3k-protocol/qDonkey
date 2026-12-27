import QtQuick
import QtQuick.Templates as T

T.DialogButtonBox {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    padding: 14
    topPadding: 4
    spacing: 8
    // the main button on the right; Qt has no order of its own for iOS
    buttonLayout: T.DialogButtonBox.MacLayout
    delegate: Button {
        implicitHeight: 48
        horizontalPadding: 10
        // Qt clears highlighted again
        prominent: T.DialogButtonBox.buttonRole === T.DialogButtonBox.AcceptRole
                     || T.DialogButtonBox.buttonRole === T.DialogButtonBox.YesRole
    }
    contentItem: ListView {
        implicitWidth: contentWidth
        implicitHeight: 48
        model: control.contentModel
        spacing: control.spacing
        orientation: ListView.Horizontal
        interactive: false
    }
}
